// Fluid (Lock Screen > Fluid): smoke that swirls under your finger, behind the
// lock screen's clock. The Live Area had its own too, till the sixth test
// build: it was taken out, so the lock screen's is the only one.
//
// After Fluid Widget (Smoke Widget) for iOS by Ryu, which wrapped
// PavelDoGreat's WebGL Fluid Simulation (MIT) for XenHTML, and SmokeBoard by
// Kilmnar. The same steps as Pavel's, written for Engram: a finger pushes the
// flow and drops colour in, the flow is given back its small swirls
// (vorticity), carries itself and the colour along, and is kept from squeezing
// (a pressure solve). Pavel's runs on the GPU; Engram can't run shaders in
// SceShell, so this runs on the CPU on a small grid, and one texture the
// grid's size is stretched over the screen (the GPU's bilinear filter smooths
// it). It exists only while the lock screen shows: made when it comes up,
// its memory given back half a second after it goes. It rests while a game or
// app runs (music.cpp keeps watch), so their cores and memory are left alone,
// unless While a Game Runs is on.
//
// Touch: Engram only peeks at the front panel (sceTouchPeek takes nothing),
// and the plane has its touch events off, so the lock screen's swipe and its
// buttons work as ever.
//
// Layering: Paf depth-tests what it draws (the README's Shadows notes), so the
// plane's draw object's depth mode is set to 0 (off).

#include <limits> // paf/std/vector uses it without including it

#define private public
#define protected public
#include <paf.h>
#undef private
#undef protected

#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>

#include "engram.h"

using namespace paf;

extern "C" void *sce_paf_malloc(size_t size);
extern "C" void sce_paf_free(void *ptr);
extern "C" void *paf_new(unsigned size) asm("_Znwj");
extern "C" void *paf_surface_ctor(void *self, graph::SurfacePool *pool, int width, int height, int mode, int order,
                                  int num_page, int num_level, bool unk)
	asm("_ZN3paf5graph7SurfaceC1EPNS0_11SurfacePoolEii9ImageMode10ImageOrderiib");
extern "C" int paf_surface_copy(void *self, int page, const void *src, int order, int line_bytes, int level)
	asm("_ZN3paf5graph7Surface4CopyEiPKv10ImageOrderii");
extern "C" int paf_surface_add_ref(void *self) asm("_ZN3paf5graph7Surface6AddRefEv");
extern "C" int paf_surface_release(graph::Surface *self) asm("_ZN3paf5graph7Surface7ReleaseEv");
extern "C" graph::SurfacePool *paf_default_surface_pool(void) asm("_ZN3paf5gutil21GetDefaultSurfacePoolEv");
extern "C" graph::SurfacePool *paf_surface_pool_get(int index) asm("_ZN3paf5graph11SurfacePool7GetPoolEi");
struct SurfaceRef {
	graph::Surface *ptr;
};
extern "C" int paf_plane_set_texture(ui::Widget *self, const SurfaceRef *surf, int obj, unsigned index)
	asm("_ZN3paf2ui5Plane10SetTextureERKNS_13intrusive_ptrINS_5graph7SurfaceEEEij");

float fsin(float x);
float fcos(float x);

#define SURFACE_ALLOC 0x400 // more than a Surface needs (as music.cpp)
#define SCREEN_W 960.0f
#define SCREEN_H 544.0f

static bool looks_like_object(const void *ptr) {
	uintptr_t value = (uintptr_t)ptr;
	return value >= 0x80000000 && value < 0xF0000000 && (value & 3) == 0;
}

static inline float fl_sqrt(float x) {
	float r;
	asm("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
	return r;
}
static inline float fl_abs(float x) {
	return x < 0 ? -x : x;
}
static inline float fl_clamp(float x, float lo, float hi) {
	return x < lo ? lo : x > hi ? hi : x;
}
// e^x for x <= 0, close enough for a splat's falloff.
static float fl_exp_neg(float x) {
	if (x < -16.0f)
		return 0.0f;
	float y = x * 1.44269504f; // to base 2
	int i = (int)y;
	if ((float)i > y)
		i--;
	float f = y - (float)i;
	union {
		float f;
		uint32_t u;
	} v;
	v.f = 1.0f + f * (0.6931472f + f * (0.2402265f + f * 0.0555041f));
	v.u += (uint32_t)i << 23;
	return v.f;
}

static bool cur_place_is_lock(void);

// ---- the simulation ----
//
// Two grids, as Pavel's has: the flow (velocity, pressure) on a small one,
// and the colour (dye) on one as fine or finer, carried along by the flow read
// in between its cells. The fine colour is what the eye sees, and costs far
// less than a fine flow would: no pressure solve on it. The HD sizes (Lock
// Screen > Fluid) keep the flow at 64 x 36 and the colour at up to 320 x 180.
//
// The colour is kept in two sets that take turns: each step reads one and
// writes the other, so the colour pass can be shared out by rows between
// threads on up to three cores, with no copies. A cell is 32 bits, 10 bits
// each of red, green and blue in fixed point (DYE_ONE is 1.0, 1023 is 4, where
// the tone curve tops out). Until the eighth test build each was 16 bits on
// its own, 6 bytes a cell: HD 384 x 216 needed 1.4 MB and never fitted beside
// what SceShell must keep. Each step rounds up or down at random, by how near
// it is, so faint colour still fades as it did at 16 bits, not in steps.

static const int GRID_W[FLUID_LOCK_GRID_COUNT] = {48, 64, 96, 128, 64, 64, 64, 64};
static const int GRID_H[FLUID_LOCK_GRID_COUNT] = {27, 36, 54, 72, 36, 36, 36, 36};
static const int DYE_W[FLUID_LOCK_GRID_COUNT] = {48, 64, 96, 128, 160, 192, 256, 320};
static const int DYE_H[FLUID_LOCK_GRID_COUNT] = {27, 36, 54, 72, 90, 108, 144, 180};
static const int JACOBI[FLUID_LOCK_GRID_COUNT] = {20, 20, 16, 12, 20, 20, 20, 20}; // pressure passes
static const float FADE_PER_S[FLUID_FADE_COUNT] = {0.9f, 0.4f, 0.18f}; // Short, Medium, Long
#define DYE_ONE 256.0f     // 1.0 of colour; 1023 is 4
#define DYE_MAX 1023
#define SPLIT_CELLS 4000   // colour grids this big are shared between cores
#define CHUNK_ROWS 4       // the rows a thread takes at a time
// What SceShell must still have after Engram takes its share: of Paf's heap,
// and of memory blocks. The seventh test build took every block SceShell
// could spare (420 KB) and 981 KB of Paf's heap for HD 384 x 216; when the
// home screen came back it had lost its wave and its bubbles' glass, and
// Engram's own helper threads couldn't be made (0x80024302). 64 x 36 (144 KB
// of blocks, none of the heap) left them alone.
#define HEAP_RESERVE (1024 * 1024)
#define BLOCK_RESERVE (256 * 1024)

static int W, H, S, grid_now = -1; // the flow grid: W x H inside a border of one cell
static int DW, DH, DS;             // the colour grid, the same way
static void *mem;                  // the first piece: there's a simulation
static float *u, *v, *u0, *v0, *pr, *dv;
static float *uc, *vc; // the flow the colour moves with: a copy, so the next flow step can run beside it
#define MAX_DYE_W 320
#define MAX_FLOW_W 128
// In the flow's piece of memory, not static: Engram's static memory must end
// before 0x24000 into its data segment. The sixth test build's 3 KB of
// tables here took it past that, and SceShell crashed on the first write
// beyond it (fl_frame, on the first frame) on every boot.
static int16_t *col_i0; // each colour column's place in the flow grid: its cell
static float *col_s;    // and how far into it
static uint32_t *recip; // (255 << 16) / a, as the Cortex-A9 has no divide instruction
#define TABLE_BYTES ((MAX_DYE_W + 2) * (4 + 2) + 256 * 4)
static uint32_t *dye[2];    // [set]: red in bits 0-9, green 10-19, blue 20-29
static int dye_cur;         // the set holding the colour now
static uint32_t dither_seed = 0x2545F491u; // each step's rounding
static uint8_t *px;         // the texture's pixels, DW x DH RGBA: in the colour set a step has just read
static uint8_t tone[DYE_MAX + 1]; // colour amount (0 to 4) to 0..255: 1 - e^-2.2x
static graph::Surface *tex;
static int tex_w, tex_h;

#define IX(i, j) ((i) + (W + 2) * (j))
#define DX(i, j) ((i) + (DW + 2) * (j))

static void bnd(int mode, float *x) {
	for (int i = 1; i <= W; i++) {
		x[IX(i, 0)] = mode == 2 ? -x[IX(i, 1)] : x[IX(i, 1)];
		x[IX(i, H + 1)] = mode == 2 ? -x[IX(i, H)] : x[IX(i, H)];
	}
	for (int j = 1; j <= H; j++) {
		x[IX(0, j)] = mode == 1 ? -x[IX(1, j)] : x[IX(1, j)];
		x[IX(W + 1, j)] = mode == 1 ? -x[IX(W, j)] : x[IX(W, j)];
	}
	x[IX(0, 0)] = 0.5f * (x[IX(1, 0)] + x[IX(0, 1)]);
	x[IX(0, H + 1)] = 0.5f * (x[IX(1, H + 1)] + x[IX(0, H)]);
	x[IX(W + 1, 0)] = 0.5f * (x[IX(W, 0)] + x[IX(W + 1, 1)]);
	x[IX(W + 1, H + 1)] = 0.5f * (x[IX(W, H + 1)] + x[IX(W + 1, H)]);
}

// Each cell takes what the flow brought from upstream (semi-Lagrangian).
static void advect(int mode, float *d, const float *d0, const float *uu, const float *vv, float dt) {
	const float xmax = W + 0.5f, ymax = H + 0.5f;
	for (int j = 1; j <= H; j++)
		for (int i = 1; i <= W; i++) {
			float x = fl_clamp(i - dt * uu[IX(i, j)], 0.5f, xmax);
			float y = fl_clamp(j - dt * vv[IX(i, j)], 0.5f, ymax);
			int i0 = (int)x, j0 = (int)y;
			float s1 = x - i0, t1 = y - j0, s0 = 1.0f - s1, t0 = 1.0f - t1;
			d[IX(i, j)] = s0 * (t0 * d0[IX(i0, j0)] + t1 * d0[IX(i0, j0 + 1)]) +
			              s1 * (t0 * d0[IX(i0 + 1, j0)] + t1 * d0[IX(i0 + 1, j0 + 1)]);
		}
	bnd(mode, d);
}

static void project(int passes) {
	for (int j = 1; j <= H; j++)
		for (int i = 1; i <= W; i++) {
			dv[IX(i, j)] = -0.5f * (u[IX(i + 1, j)] - u[IX(i - 1, j)] + v[IX(i, j + 1)] - v[IX(i, j - 1)]);
			pr[IX(i, j)] *= 0.8f; // last frame's pressure, as a head start
		}
	bnd(0, dv);
	bnd(0, pr);
	for (int k = 0; k < passes; k++) {
		for (int j = 1; j <= H; j++)
			for (int i = 1; i <= W; i++)
				pr[IX(i, j)] = (dv[IX(i, j)] + pr[IX(i - 1, j)] + pr[IX(i + 1, j)] + pr[IX(i, j - 1)] + pr[IX(i, j + 1)]) *
				               0.25f;
		bnd(0, pr);
	}
	for (int j = 1; j <= H; j++)
		for (int i = 1; i <= W; i++) {
			u[IX(i, j)] -= 0.5f * (pr[IX(i + 1, j)] - pr[IX(i - 1, j)]);
			v[IX(i, j)] -= 0.5f * (pr[IX(i, j + 1)] - pr[IX(i, j - 1)]);
		}
	bnd(1, u);
	bnd(2, v);
}

// Vorticity confinement: puts back the small swirls a coarse grid smears out.
static void vorticity(float eps, float dt) {
	float *curl = dv; // free until project()
	for (int j = 1; j <= H; j++)
		for (int i = 1; i <= W; i++)
			curl[IX(i, j)] = 0.5f * (v[IX(i + 1, j)] - v[IX(i - 1, j)] - u[IX(i, j + 1)] + u[IX(i, j - 1)]);
	bnd(0, curl);
	for (int j = 2; j < H; j++)
		for (int i = 2; i < W; i++) {
			float nx = 0.5f * (fl_abs(curl[IX(i + 1, j)]) - fl_abs(curl[IX(i - 1, j)]));
			float ny = 0.5f * (fl_abs(curl[IX(i, j + 1)]) - fl_abs(curl[IX(i, j - 1)]));
			float len = fl_sqrt(nx * nx + ny * ny) + 1e-5f;
			float w = curl[IX(i, j)] * eps * dt / len;
			u[IX(i, j)] += ny * w;
			v[IX(i, j)] -= nx * w;
		}
}

// A dab of push and colour at flow-grid position (x, y), radius in cells of
// the 64 x 36 grid. The colour goes into the colour grid, the same size on screen.
static void splat(float x, float y, float fx, float fy, const float *col, float radius) {
	float rad = radius * H / 36.0f, k = 1.0f / (rad * rad);
	int i0 = (int)(x - 3 * rad), i1 = (int)(x + 3 * rad) + 1, j0 = (int)(y - 3 * rad), j1 = (int)(y + 3 * rad) + 1;
	if (i0 < 1)
		i0 = 1;
	if (j0 < 1)
		j0 = 1;
	if (i1 > W)
		i1 = W;
	if (j1 > H)
		j1 = H;
	for (int j = j0; j <= j1; j++)
		for (int i = i0; i <= i1; i++) {
			float dx = i - x, dy = j - y, e = fl_exp_neg(-(dx * dx + dy * dy) * k);
			if (e < 0.01f)
				continue;
			u[IX(i, j)] += fx * e;
			v[IX(i, j)] += fy * e;
		}

	float sx = (float)DW / W, sy = (float)DH / H;
	float dxc = (x - 0.5f) * sx + 0.5f, dyc = (y - 0.5f) * sy + 0.5f, drad = rad * sx;
	float dk = 1.0f / (drad * drad);
	int a0 = (int)(dxc - 3 * drad), a1 = (int)(dxc + 3 * drad) + 1, b0 = (int)(dyc - 3 * drad), b1 = (int)(dyc + 3 * drad) + 1;
	if (a0 < 1)
		a0 = 1;
	if (b0 < 1)
		b0 = 1;
	if (a1 > DW)
		a1 = DW;
	if (b1 > DH)
		b1 = DH;
	float add[3] = {col[0] * DYE_ONE, col[1] * DYE_ONE, col[2] * DYE_ONE};
	uint32_t *d = dye[dye_cur];
	for (int j = b0; j <= b1; j++)
		for (int i = a0; i <= a1; i++) {
			float dx = i - dxc, dy = j - dyc, e = fl_exp_neg(-(dx * dx + dy * dy) * dk);
			if (e < 0.01f)
				continue;
			int c = DX(i, j);
			uint32_t was = d[c], now = 0;
			for (int ch = 0; ch < 3; ch++) {
				int nv = (int)((was >> (10 * ch)) & DYE_MAX) + (int)(add[ch] * e + 0.5f);
				now |= (uint32_t)(nv > DYE_MAX ? DYE_MAX : nv) << (10 * ch);
			}
			d[c] = now;
		}
}

// The flow's step: swirls put back, carried along itself, kept from squeezing.
static void step_flow(float dt, int passes) {
	vorticity(25.0f, dt);
	sceClibMemcpy(u0, u, S * sizeof(float));
	sceClibMemcpy(v0, v, S * sizeof(float));
	advect(1, u, u0, u0, v0, dt);
	advect(2, v, v0, u0, v0, dt);
	project(passes);
	float vfade = 1.0f / (1.0f + dt * 0.25f);
	for (int n = 0; n < S; n++) {
		u[n] *= vfade;
		v[n] *= vfade;
	}
}

// The colour's step for rows j0 to j1: carried along by the flow, faded, and
// drawn into the texture's pixels. The colour grid has no border of its own:
// positions are kept inside it, and a border cell read is weighted by 0.
//
// Made cheaper after the fifth test build, where HD 384 x 216 took 28 to 38
// ms a step on three cores (about 250 cycles a cell): the flow is blended
// between its two rows once per colour row, and each column's place in it
// comes from a table, so each cell takes two lerps for the flow; and the three
// divisions per pixel (a library call each on this CPU) are a table of
// reciprocals.
static void colour_rows(int j0, int j1, float dt, float fade) {
	const float sy = (float)H / DH;                          // colour row to flow grid
	const float kx = dt * DW / W, ky = dt * DH / H;          // flow cells a second to colour cells
	const float xmax = (float)DW, ymax = (float)DH;
	const int frow = W + 2, drow = DW + 2;
	const uint32_t *sd = dye[dye_cur];
	uint32_t *dd = dye[dye_cur ^ 1];
	const float fk = fade * 1024.0f; // the sums come out in 1024ths, for the rounding
	float ur[MAX_FLOW_W + 2], vr[MAX_FLOW_W + 2];
	for (int j = j0; j <= j1; j++) {
		// Each row's own random numbers (xorshift), new each step.
		uint32_t rn = (uint32_t)j * 0x9E3779B9u ^ dither_seed;
		rn |= 1;
		float fy = (j - 0.5f) * sy + 0.5f;
		int fj = (int)fy;
		float t = fy - fj;
		const float *ua = uc + fj * frow, *va = vc + fj * frow;
		for (int k = 0; k < frow; k++) {
			ur[k] = ua[k] + t * (ua[k + frow] - ua[k]);
			vr[k] = va[k] + t * (va[k + frow] - va[k]);
		}
		int c = j * drow + 1;
		for (int i = 1; i <= DW; i++, c++) {
			int fi = col_i0[i];
			float s = col_s[i];
			float uu = ur[fi] + s * (ur[fi + 1] - ur[fi]);
			float vv = vr[fi] + s * (vr[fi + 1] - vr[fi]);
			float x = fl_clamp(i - kx * uu, 1.0f, xmax);
			float y = fl_clamp(j - ky * vv, 1.0f, ymax);
			int i0 = (int)x, jj = (int)y;
			float s1 = x - i0, t1 = y - jj;
			float w11 = s1 * t1 * fk, w10 = s1 * fk - w11, w01 = t1 * fk - w11, w00 = fk - w10 - w01 - w11;
			int c00 = jj * drow + i0, c01 = c00 + drow;
			uint32_t p00 = sd[c00], p10 = sd[c00 + 1], p01 = sd[c01], p11 = sd[c01 + 1];
			int ir = (int)(w00 * (p00 & DYE_MAX) + w10 * (p10 & DYE_MAX) + w01 * (p01 & DYE_MAX) + w11 * (p11 & DYE_MAX));
			int ig = (int)(w00 * ((p00 >> 10) & DYE_MAX) + w10 * ((p10 >> 10) & DYE_MAX) +
			               w01 * ((p01 >> 10) & DYE_MAX) + w11 * ((p11 >> 10) & DYE_MAX));
			int ib = (int)(w00 * (p00 >> 20) + w10 * (p10 >> 20) + w01 * (p01 >> 20) + w11 * (p11 >> 20));
			rn ^= rn << 13;
			rn ^= rn >> 17;
			rn ^= rn << 5;
			// Up or down at random by the 1024ths left over: on average exact,
			// so a faint colour fades away as it should, not in steps.
			ir = (ir + (int)(rn & 1023)) >> 10;
			ig = (ig + (int)((rn >> 10) & 1023)) >> 10;
			ib = (ib + (int)((rn >> 20) & 1023)) >> 10;
			ir -= ir >> 10; // a sum a hair over 1023 stays in its 10 bits
			ig -= ig >> 10;
			ib -= ib >> 10;
			dd[c] = (uint32_t)ir | (uint32_t)ig << 10 | (uint32_t)ib << 20;
		}
	}
}

// The picture for rows j0 to j1, from the colour the step has just made, into
// px: the other colour set, which nothing needs till the next step starts,
// and that only once the picture is in the texture. Until the eighth test
// build the picture had memory of its own (324 KB at HD 384 x 216), and HD
// 384 x 216 didn't fit once Music had been opened.
static void picture_rows(int j0, int j1) {
	const uint32_t *sd = dye[dye_cur];
	const int drow = DW + 2;
	for (int j = j0; j <= j1; j++) {
		uint8_t *o = px + (DH - j) * DW * 4; // row 0 is the top; the grids' y is up
		const uint32_t *d = sd + j * drow + 1;
		for (int i = 0; i < DW; i++, o += 4) {
			uint32_t pc = d[i];
			int lr = tone[pc & DYE_MAX], lg = tone[(pc >> 10) & DYE_MAX], lb = tone[pc >> 20];
			// Alpha the brightest channel, colour divided by it, so it lies
			// over the picture as light, not darkened.
			int a = lr > lg ? lr : lg;
			if (lb > a)
				a = lb;
			if (a < 2) {
				*(uint32_t *)o = 0;
				continue;
			}
			uint32_t m = recip[a];
			*(uint32_t *)o = ((uint32_t)lr * m >> 16) | ((uint32_t)lg * m >> 16) << 8 | ((uint32_t)lb * m >> 16) << 16 |
			                 (uint32_t)a << 24;
		}
	}
}

// The colour's step on up to three cores. Its rows are taken CHUNK_ROWS at a
// time by whichever thread is free: the simulation's on core 1, a helper on
// core 2, and on the lock screen a second helper on core 0, SceShell's UI
// core, where at its low priority it only gets the time the UI leaves. A
// helper the UI keeps busy just takes fewer rows.
#define HELPERS 2
static const int HELPER_CPU[HELPERS] = {SCE_KERNEL_CPU_MASK_USER_2, SCE_KERNEL_CPU_MASK_USER_0};
static SceUID helper_thread[HELPERS] = {-1, -1}, helper_go[HELPERS] = {-1, -1};
static volatile int next_row, last_row;
// The pass: bit 0 set while it's open to join, and 2 for each helper in it.
// A helper woken late (core 0's, held up by the UI) finds it closed and goes
// back to sleep, so the simulation never waits for one that never started.
static volatile int pass_state;
static volatile float pass_dt, pass_fade;
static volatile int pass_picture; // the pass is the picture's, not the colour's step
static volatile uint32_t rows_by[HELPERS + 1]; // since the last timing line: core 1's, core 2's, core 0's
static bool core0_on;                          // the lock screen's: core 0 helps too

static void take_rows(int who) {
	for (;;) {
		int j0 = __sync_fetch_and_add(&next_row, CHUNK_ROWS);
		if (j0 > last_row)
			break;
		int j1 = j0 + CHUNK_ROWS - 1;
		if (j1 > last_row)
			j1 = last_row;
		if (pass_picture)
			picture_rows(j0, j1);
		else
			colour_rows(j0, j1, pass_dt, pass_fade);
		rows_by[who] += j1 - j0 + 1;
	}
}

static int helper_entry(SceSize args, void *argp) {
	int h = args >= sizeof(int) ? *(int *)argp : 0;
	for (;;) {
		if (sceKernelWaitSema(helper_go[h], 1, NULL) < 0) {
			sceKernelDelayThread(100 * 1000);
			continue;
		}
		int st = pass_state;
		while ((st & 1) && !__sync_bool_compare_and_swap(&pass_state, st, st + 2))
			st = pass_state;
		if (!(st & 1))
			continue; // closed: too late for it
		__sync_synchronize();
		take_rows(h + 1);
		__sync_synchronize();
		__sync_fetch_and_sub(&pass_state, 2);
	}
	return 0;
}

// The colour's step starts on the helpers, with a copy of the flow as it is
// now, and core 1 steps the flow beside it, then joins in (colour_finish).
// The colour moves with the flow of a step before: nothing to see, and the
// flow's 5 ms no longer leaves the other cores waiting.
static bool pass_shared;

static void pass_open(bool picture) {
	pass_picture = picture;
	last_row = DH;
	next_row = 1;
	pass_shared = DW * DH >= SPLIT_CELLS;
	__sync_synchronize();
	if (pass_shared) {
		__sync_fetch_and_or(&pass_state, 1); // open
		for (int h = 0; h < HELPERS; h++)
			if (helper_thread[h] >= 0 && (h == 0 || core0_on))
				sceKernelSignalSema(helper_go[h], 1);
	}
}

static void pass_finish(void) {
	take_rows(0);
	if (pass_shared) {
		__sync_fetch_and_and(&pass_state, ~1); // closed: only those in it are waited for
		while (pass_state >> 1) // each is on its last few rows
			;
	}
	__sync_synchronize();
}

static void colour_begin(float dt, float fade) {
	sceClibMemcpy(uc, u, S * sizeof(float));
	sceClibMemcpy(vc, v, S * sizeof(float));
	pass_dt = dt;
	pass_fade = fade;
	pass_open(false);
}

// The colour's step finished, then its picture, shared out the same way.
static void colour_finish(void) {
	pass_finish();
	dye_cur ^= 1;
	dither_seed = dither_seed * 1664525u + 1013904223u;
	px = (uint8_t *)dye[dye_cur ^ 1];
	pass_open(true);
	pass_finish();
}

// The memory comes in pieces, each a block of Engram's own if one can be had
// with BLOCK_RESERVE of blocks still to be had after it, else from Paf's heap,
// as long as Paf's heap still has HEAP_RESERVE after, in 64 KB pieces: SceShell's next block of
// memory or Paf allocation mustn't fail for want of it. The second test build
// couldn't have one 392 KB block, and had 389 KB of Paf's heap.
#define MAX_PIECES 8
static void *piece_ptr[MAX_PIECES];
static SceUID piece_block[MAX_PIECES];
static uint32_t piece_size[MAX_PIECES];
static int piece_n;
static uint32_t block_bytes, heap_bytes;

// On the lock screen, Paf's heap first (heap_first), blocks only if it can't
// spare the memory: a block Fluid had there was freed as the lock screen went
// into a gap SceShell had filled around meanwhile, so SceShell's free memory
// stayed in two pieces, 112 and 80 KB, where it had been one of 208 KB
// (2026-12-10, free region map; three boots of the last six).
static bool heap_first;

static void *alloc_piece(uint32_t bytes, bool heap_ok) {
	if (piece_n >= MAX_PIECES)
		return NULL;
	if (heap_ok && heap_first) {
		void *m = sce_paf_malloc(bytes);
		if (m) {
			heap_bytes += bytes;
			piece_ptr[piece_n] = m;
			piece_block[piece_n] = -1;
			piece_size[piece_n] = bytes;
			piece_n++;
			sceClibMemset(m, 0, bytes);
			return m;
		}
	}
	uint32_t rounded = (bytes + 0xFFF) & ~0xFFFu;
	SceUID b = sceKernelAllocMemBlock("EngramFluid", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, rounded, NULL);
	void *base = NULL;
	if (b >= 0) { // only if SceShell could still have BLOCK_RESERVE after it
		SceUID probe = sceKernelAllocMemBlock("EngramFluidProbe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, BLOCK_RESERVE, NULL);
		if (probe >= 0)
			sceKernelFreeMemBlock(probe);
		else {
			sceKernelFreeMemBlock(b);
			b = -1;
		}
	}
	if (b >= 0 && sceKernelGetMemBlockBase(b, &base) >= 0 && base) {
		block_bytes += rounded;
	} else {
		if (b >= 0)
			sceKernelFreeMemBlock(b);
		b = -1;
		base = heap_ok ? sce_paf_malloc(bytes) : NULL;
		if (!base)
			return NULL;
		heap_bytes += bytes;
	}
	piece_ptr[piece_n] = base;
	piece_block[piece_n] = b;
	piece_size[piece_n] = bytes;
	piece_n++;
	sceClibMemset(base, 0, bytes);
	return base;
}

static void free_grid(void) {
	for (int k = 0; k < piece_n; k++) {
		if (piece_block[k] >= 0)
			sceKernelFreeMemBlock(piece_block[k]);
		else
			sce_paf_free(piece_ptr[k]);
	}
	piece_n = 0;
	block_bytes = heap_bytes = 0;
	mem = NULL;
	grid_now = -1;
}

// The biggest memory block SceShell could have now, to 16 KB: to the log, to
// see how much there is to spare. (Paf's heap has its own below.)
static unsigned spare_block_kb(void) {
	unsigned lo = 0, hi = 4096; // KB
	while (hi - lo > 16) {
		unsigned mid = (lo + hi) / 2;
		SceUID b = sceKernelAllocMemBlock("EngramFluidProbe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, mid * 1024, NULL);
		bool got = b >= 0;
		if (b >= 0)
			sceKernelFreeMemBlock(b);
		if (got)
			lo = mid;
		else
			hi = mid;
	}
	return lo;
}

// The biggest piece of Paf's heap SceShell could have now, to 16 KB. Paf's
// allocator gives NULL when it can't (the eighth test build's 1 MB reserve
// check got NULL with nothing wrong after), and each try is given back at once.
static unsigned heap_piece_kb(void) {
	unsigned lo = 0, hi = 16384; // KB
	while (hi - lo > 16) {
		unsigned mid = (lo + hi) / 2;
		void *m = sce_paf_malloc(mid * 1024);
		if (m) {
			sce_paf_free(m);
			lo = mid;
		} else
			hi = mid;
	}
	return lo;
}

// SceShell's reserve of Paf's heap is counted in 64 KB pieces, not as one
// piece: after Music was quit in the eighth test build, with its Live Area
// and Settings' loaded, the heap had no 1 MB piece left at all, and Fluid
// gave up even at 48 x 27 (70 KB). The 1 MB still has to be there.
#define RESERVE_CHUNK (64 * 1024)
#define SURVEY_CHUNKS 32 // the survey counts up to 2 MB

// Whether Paf's heap could still give SceShell `bytes` in 64 KB pieces. Each
// is given back at once.
static bool heap_has(uint32_t bytes) {
	void *got[SURVEY_CHUNKS];
	int n = 0;
	bool ok = true;
	for (uint32_t have = 0; have < bytes; have += RESERVE_CHUNK) {
		void *m = n < SURVEY_CHUNKS ? sce_paf_malloc(RESERVE_CHUNK) : NULL;
		if (!m) {
			ok = false;
			break;
		}
		got[n++] = m;
	}
	while (n)
		sce_paf_free(got[--n]);
	return ok;
}

// How much of Paf's heap there is in 64 KB pieces, up to 2 MB.
static unsigned heap_pieces_kb(void) {
	void *got[SURVEY_CHUNKS];
	int n = 0;
	while (n < SURVEY_CHUNKS && (got[n] = sce_paf_malloc(RESERVE_CHUNK)) != NULL)
		n++;
	unsigned kb = (unsigned)n * (RESERVE_CHUNK / 1024);
	while (n)
		sce_paf_free(got[--n]);
	return kb;
}

// What SceShell has spare, to the log, to see how much the Live Area takes
// and how much is left to work with. SceShell's UI thread only.
// To see whether a small biggest block is memory used up or memory in
// pieces, a map of the free regions: docs/shell-memory-map.md in the
// workspace (taken out 2026-12-10, once it had found Fluid's block).
void memory_survey(const char *when) {
	unsigned block = spare_block_kb(), piece = heap_piece_kb(), pieces = heap_pieces_kb();
	log_line("memory %s: biggest block %u KB; Paf's heap: biggest piece %u KB, %s%u KB in 64 KB pieces\n", when,
	         block, piece, pieces >= SURVEY_CHUNKS * (RESERVE_CHUNK / 1024) ? "at least " : "", pieces);
}

static bool alloc_sim(int grid) {
	free_grid();
	memory_survey("before Fluid's");
	W = GRID_W[grid];
	H = GRID_H[grid];
	S = (W + 2) * (H + 2);
	DW = DYE_W[grid];
	DH = DYE_H[grid];
	DS = (DW + 2) * (DH + 2);
	bool heap_ok = cur_place_is_lock();
	float *f = NULL;
	bool ok = false;
	// Paf's heap first, then as before (blocks first) if that leaves it short.
	for (int pass = heap_ok ? 0 : 1; pass < 2 && !ok; pass++) {
		free_grid();
		heap_first = pass == 0;
		f = (float *)alloc_piece(8u * S * 4 + TABLE_BYTES, heap_ok);
		ok = f != NULL;
		for (int set = 0; set < 2; set++)
			ok = ok && (dye[set] = (uint32_t *)alloc_piece((uint32_t)DS * 4, heap_ok)) != NULL;
		if (ok && heap_bytes && !heap_has(HEAP_RESERVE)) {
			log_line("fluid: colour %dx%d would leave Paf's heap under %u KB in 64 KB pieces%s\n", DW, DH,
			         (unsigned)(HEAP_RESERVE / 1024), pass == 0 ? " with all of it there: blocks first" : "");
			ok = false;
		}
	}
	heap_first = false;
	if (!ok) {
		log_line("fluid: no memory for flow %dx%d, colour %dx%d (had %u KB of blocks, %u KB of Paf's heap)\n", W, H,
		         DW, DH, (unsigned)(block_bytes / 1024), (unsigned)(heap_bytes / 1024));
		free_grid();
		return false;
	}
	mem = f;
	u = f;
	v = u + S;
	u0 = v + S;
	v0 = u0 + S;
	pr = v0 + S;
	dv = pr + S;
	uc = dv + S;
	vc = uc + S;
	col_s = vc + S;
	recip = (uint32_t *)(col_s + MAX_DYE_W + 2);
	col_i0 = (int16_t *)(recip + 256);
	for (int a = 1; a < 256; a++)
		recip[a] = (255u * 65536u + (uint32_t)a / 2) / (uint32_t)a;
	for (int i = 1; i <= DW; i++) {
		float fx = (i - 0.5f) * W / DW + 0.5f;
		col_i0[i] = (int16_t)(int)fx;
		col_s[i] = fx - (int)fx;
	}
	dye_cur = 0;
	px = (uint8_t *)dye[1];
	grid_now = grid;
	core0_on = cur_place_is_lock() && grid >= FLUID_GRID_HD160;
	if (!tone[DYE_MAX])
		for (int k = 0; k <= DYE_MAX; k++)
			tone[k] = (uint8_t)(255.0f * (1.0f - fl_exp_neg(-2.2f * (k / DYE_ONE))) + 0.5f);
	log_line("fluid: flow %dx%d, colour %dx%d: %u KB of blocks, %u KB of Paf's heap, %d pieces%s\n", W, H, DW, DH,
	         (unsigned)(block_bytes / 1024), (unsigned)(heap_bytes / 1024), piece_n,
	         core0_on ? "; cores 0, 1 and 2" : "");
	memory_survey("after Fluid's");
	return true;
}

// The texture, from the first of Paf's texture pools that has room. The
// fourth test build's HD 320 x 180 and 384 x 216 textures (230 and 330 KB)
// didn't fit in the default pool (copy 0x80AF2200, the error the music
// player's covers get when it's full), so nothing showed. Each pool's name
// and size go to the log the first time, to see which there are.
static graph::Surface *surface_in(graph::SurfacePool *pool, int w, int h, int *ret) {
	void *m = paf_new(SURFACE_ALLOC);
	if (!looks_like_object(m))
		return NULL;
	sceClibMemset(m, 0, SURFACE_ALLOC);
	paf_surface_ctor(m, pool, w, h, ImageMode_RGBA8888, ImageOrder_Linear, 1, 1, false);
	paf_surface_add_ref(m); // Engram's, given back with paf_surface_release
	*ret = paf_surface_copy(m, 0, px, ImageOrder_Linear, w * 4, 0);
	if (*ret < 0) {
		paf_surface_release((graph::Surface *)m);
		return NULL;
	}
	return (graph::Surface *)m;
}

static void pool_name(graph::SurfacePool *pool, char *nm) { // nm: 32 bytes
	const char *name = (const char *)((const uint32_t *)pool)[4];
	int k = 0;
	if (looks_like_object(name))
		for (; k < 31 && name[k] >= 32 && name[k] < 127; k++)
			nm[k] = name[k];
	nm[k] = 0;
}

static void describe_pool(int index, graph::SurfacePool *pool, char *out, int cap) {
	// Read by offset, not through the header's class: vtable, allocator,
	// address, size, name.
	const uint32_t *w = (const uint32_t *)pool;
	const char *name = (const char *)w[4];
	char nm[32];
	nm[0] = 0;
	if (looks_like_object(name)) {
		int k = 0;
		for (; k < 31 && name[k] >= 32 && name[k] < 127; k++)
			nm[k] = name[k];
		nm[k] = 0;
	}
	sceClibSnprintf(out, cap, "pool %d %p \"%s\" at 0x%08X, %u KB", index, pool, nm, (unsigned)w[2],
	                (unsigned)(w[3] / 1024));
}

static bool pools_logged;

static graph::Surface *make_surface(int w, int h) {
	graph::SurfacePool *seen[24];
	int n = 0;
	graph::SurfacePool *def = paf_default_surface_pool();
	if (looks_like_object(def))
		seen[n++] = def;
	for (int i = 0; i < 16 && n < 24; i++) {
		graph::SurfacePool *pool = paf_surface_pool_get(i);
		bool dup = false;
		for (int k = 0; k < n; k++)
			dup = dup || seen[k] == pool;
		if (looks_like_object(pool) && !dup)
			seen[n++] = pool;
	}
	char what[96];
	if (!pools_logged) {
		pools_logged = true;
		for (int k = 0; k < n; k++) {
			describe_pool(k, seen[k], what, sizeof(what));
			log_line("fluid: %s%s\n", what, seen[k] == def ? " (the default)" : "");
		}
	}
	// Which to try, by name: the default, else the text cache, which the fifth
	// and sixth test builds' big textures went to with nothing seen wrong. No
	// other: the sixth build's 320 x 180 went to What's New's pool, and the
	// Live Area's wave was gone after (one of two suspects, with the Live
	// Area's plane); the keyboard's may be wanted at any time (Engram's kernel
	// plugin serves the keyboard its own resources).
	int rank[24];
	for (int k = 0; k < n; k++) {
		char nm[32];
		pool_name(seen[k], nm);
		rank[k] = seen[k] == def                                 ? 0
		          : !sceClibStrcmp(nm, "ScePafTextSurfaceCache") ? 1
		                                                         : 99;
	}
	for (int r = 0; r < 2; r++)
	for (int k = 0; k < n; k++) {
		if (rank[k] != r)
			continue;
		int ret = 0;
		graph::Surface *t = surface_in(seen[k], w, h, &ret);
		if (t) {
			describe_pool(k, seen[k], what, sizeof(what));
			log_line("fluid: texture %dx%d made in %s\n", w, h, what);
			return t;
		}
		log_line("fluid: texture %dx%d: no room in pool %d (0x%08X)\n", w, h, k, (unsigned)ret);
	}
	return NULL;
}

// ---- colour ----

static float hue = 0.3f;
static uint32_t seed = 0x9E3779B9u;
static float rnd(void) { // 0 to 1
	seed = seed * 1664525u + 1013904223u;
	return (float)(seed >> 8) / 16777216.0f;
}

static void hsv(float h, float s, float val, float *out) {
	h -= (float)(int)h;
	float k[3] = {5.0f, 3.0f, 1.0f};
	for (int c = 0; c < 3; c++) {
		float t = k[c] + h * 6.0f;
		t -= 6.0f * (float)(int)(t / 6.0f);
		float m = t < 4.0f - t ? t : 4.0f - t;
		m = m < 1.0f ? m : 1.0f;
		m = m > 0.0f ? m : 0.0f;
		out[c] = val - val * s * m;
	}
}

// A colour from the palette at hue h (0 to 1 across it).
static void palette(int colors, float h, float *out) {
	h -= (float)(int)h;
	float tri = h < 0.5f ? h * 2.0f : 2.0f - h * 2.0f; // there and back, for the narrow palettes
	switch (colors) {
	case FLUID_OCEAN:
		hsv(0.48f + 0.2f * tri, 0.85f, 1.0f, out);
		break;
	case FLUID_EMBER:
		hsv(0.98f + 0.13f * tri, 0.95f, 1.0f, out);
		break;
	case FLUID_SMOKE:
		out[0] = out[1] = 0.78f + 0.1f * tri;
		out[2] = 0.86f + 0.06f * tri;
		break;
	default:
		hsv(h, 1.0f, 1.0f, out);
	}
}

// ---- the places ----

// Lock Screen > Fluid's settings.
struct Look {
	int on, grid, colors, shift, puffs, fade, fps60;
	int music; // enum FluidMusic
};

static Look look_of(const Config *cfg, int place) {
	Look l;
	(void)place;
	l.on = cfg->fluid_lock;
	l.grid = cfg->fluid_lock_grid;
	l.colors = cfg->fluid_lock_colors;
	l.shift = cfg->fluid_lock_shift;
	l.puffs = cfg->fluid_lock_puffs;
	l.fade = cfg->fluid_lock_fade;
	l.fps60 = cfg->fluid_lock_fps;
	l.music = cfg->fluid_lock_music;
	if (l.grid < 0 || l.grid >= FLUID_LOCK_GRID_COUNT)
		l.grid = FLUID_GRID_64;
	if (l.fade < 0 || l.fade >= FLUID_FADE_COUNT)
		l.fade = 1;
	return l;
}

static ui::Widget *plane_of[FLUID_PLACES];
static graph::Surface *plane_tex[FLUID_PLACES]; // the texture set on it
static bool want[FLUID_PLACES];
static uint32_t seen_at[FLUID_PLACES], fl_frame;
static int cur_place = -1; // whose simulation exists, or -1
static bool cur_place_is_lock(void) {
	return cur_place == FLUID_LOCK;
}
static bool started;       // its first puffs are in
static const int fl_depth = 0; // the plane's depth mode: off
static int depth_logs;
static void forget_failed(void);

// The draw style's bits (blend, depth, lighting, cull, scissor), as one word.
static uint32_t style_bits(graph::DrawObj *o) {
	uint32_t bits = 0;
	sceClibMemcpy(&bits, &o->m_draw_style, sizeof(bits));
	return bits;
}

static void fluid_log_style(const char *what, void *widget_ptr) {
	ui::Widget *w = (ui::Widget *)widget_ptr;
	if (!looks_like_object(w))
		return;
	for (int k = 0; k < 2; k++) {
		graph::DrawObj *o = w->GetDrawObj(k);
		if (!looks_like_object(o))
			continue;
		graph::DrawStyle st = o->m_draw_style;
		log_line("fluid: %s %p draw object %d: style 0x%08X (blend %u, depth %u, lighting %u, cull %u, scissor %u), "
		         "z %d\n",
		         what, w, k, (unsigned)style_bits(o), st.blend, st.depth, st.lighting, st.face_cull, st.scissor,
		         (int)o->m_pos.extract_z());
	}
}

static void free_sim(void) {
	if (mem)
		log_line("fluid: lock screen's %dx%d freed\n", W, H);
	free_grid();
	if (tex)
		paf_surface_release(tex); // a plane keeps its own reference till it's given another
	tex = NULL;
	tex_w = tex_h = 0;
	for (int p = 0; p < FLUID_PLACES; p++)
		plane_tex[p] = NULL; // a new texture could have the old one's address
	started = false;
	forget_failed();
}

void fluid_show(int place, void *plane_ptr, bool on) {
	if (place < 0 || place >= FLUID_PLACES)
		return;
	want[place] = on;
	seen_at[place] = fl_frame;
	ui::Widget *plane = (ui::Widget *)plane_ptr;
	if (!looks_like_object(plane))
		return;
	if (plane != plane_of[place]) {
		plane_of[place] = plane;
		plane_tex[place] = NULL;
		// Hit tests pass it by: no touch, point or gesture events.
		plane->DisableEvent(ui::EV_POINT | ui::EV_TOUCH | ui::EV_GESTURE_SINGLE | ui::EV_GESTURE_MULTI);
		plane->SetSize(math::v4(SCREEN_W, SCREEN_H, 0.0f, 0.0f));
		plane->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
	}
	// Its draw object may only exist once it's been drawn: checked each time.
	graph::DrawObj *o = plane->GetDrawObj(0);
	if (looks_like_object(o) && fl_depth >= 0 && o->m_draw_style.depth != (uint32_t)fl_depth) {
		if (depth_logs < 6) {
			depth_logs++;
			fluid_log_style("lock plane", plane);
		}
		o->m_draw_style.depth = fl_depth;
		if (depth_logs < 6)
			log_line("fluid: depth mode set to %d\n", fl_depth);
	}
	bool show = on && place == cur_place && tex && mem;
	if (show && plane_tex[place] != tex) {
		SurfaceRef ref = {tex};
		paf_plane_set_texture(plane, &ref, 0, 0);
		plane_tex[place] = tex;
	}
	plane->SetColor(math::v4(1.0f, 1.0f, 1.0f, show ? 1.0f : 0.0f));
}

// ---- each frame ----
//
// The simulation runs on a thread of its own, on the other two cores at a low
// priority: the first test build stepped it on SceShell's UI thread, which
// took 4 ms a frame at 48 x 27, 8 ms at 64 x 36, 17 ms at 96 x 54 and 28 ms at
// 128 x 72, and the lock screen and its music player slowed with it. Each
// frame the UI thread hands the thread one step (job_state 1), and the next frame
// copies the picture it drew into the texture (job_state 2), then hands it the next.
// The grid is only made, swapped or freed while no step is running.

struct Job {
	float dt;
	Look look;
	bool fresh;  // a new simulation: a few puffs to start with
	bool resume; // the first step after a gap: the finger's stroke starts again
	float beat;  // React to Music: the music's level, 0 to 1, or -1 with none
};
static Job job_in;
static volatile int job_state; // 0 nothing, 1 a step asked for, 2 its picture is ready
static volatile uint32_t job_us;
static SceUID job_sema = -1, job_thread = -1;
static bool thread_failed;

static bool touching;
static float last_x, last_y, stroke_hue;
static uint64_t last_t, step_at, log_at, spent_us, worst_us;
static float puff_in = 1.0f;
static float beat_gap; // React to Music: time since the last burst
static bool beat_armed = true; // the level's gone low since it
static unsigned steps_since_log;
static int off_frames, retry_in, failed_grid = -1;
static bool asked_last_frame;

static void forget_failed(void) { // the other place, or later: try its grid again
	failed_grid = -1;
	retry_in = 0;
}

static void run_step(const Job *jb) {
	const Look &look = jb->look;
	uint64_t now = sceKernelGetProcessTimeWide();
	if (jb->resume)
		touching = false;
	if (jb->fresh) {
		for (int k = 0; k < 4; k++) { // a few puffs to start with
			float col[3];
			hue += 0.17f + 0.1f * rnd();
			palette(look.colors, hue, col);
			for (int c = 0; c < 3; c++)
				col[c] *= 1.3f;
			float a = rnd() * 6.2831853f;
			splat(1 + rnd() * W, 1 + rnd() * H, fcos(a) * 30.0f * H / 36, fsin(a) * 30.0f * H / 36, col, 3.4f);
		}
	}

	// The finger: pushes the flow along its path and leaves colour. Changing
	// Colors moves the hue along as it goes, so a stroke's old part keeps its
	// colour and new colour comes in behind the finger; off, a stroke is one
	// colour.
	SceTouchData touch;
	sceClibMemset(&touch, 0, sizeof(touch));
	bool down = sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) >= 0 && touch.reportNum > 0;
	if (down) {
		float x = touch.report[0].x / 2.0f / SCREEN_W * W + 0.5f;
		float y = (1.0f - touch.report[0].y / 2.0f / SCREEN_H) * H + 0.5f;
		if (!touching) {
			hue += 0.17f + 0.12f * rnd();
			stroke_hue = hue;
			last_x = x;
			last_y = y;
			last_t = now;
			touching = true;
		} else {
			float ddx = x - last_x, ddy = y - last_y;
			float secs = (float)(now - last_t) / 1000000.0f;
			if (secs < 0.008f)
				secs = 0.008f;
			float dist = fl_sqrt(ddx * ddx + ddy * ddy);
			if (dist > 0.05f) {
				float fx = ddx / secs, fy = ddy / secs;
				int steps = (int)(dist / 1.5f) + 1;
				if (steps > 16)
					steps = 16;
				for (int s = 1; s <= steps; s++) {
					float t = (float)s / steps, col[3];
					if (look.shift)
						stroke_hue += dist / steps * 0.012f * 36.0f / H; // about a full turn across the screen
					palette(look.colors, stroke_hue, col);
					for (int c = 0; c < 3; c++)
						col[c] *= 1.2f / steps;
					splat(last_x + ddx * t, last_y + ddy * t, fx * 0.35f / steps, fy * 0.35f / steps, col, 2.6f);
				}
				last_x = x;
				last_y = y;
				last_t = now;
			}
		}
		puff_in = 2.0f;
	} else {
		if (touching)
			hue = stroke_hue;
		touching = false;
	}

	// React to Music: a burst of colour on each hit, as the level rises
	// through the middle of the song's range, bigger and faster the higher
	// it goes. Armed again once it's dropped back.
	beat_gap += jb->dt;
	if (jb->beat >= 0.0f) {
		if (jb->beat < 0.3f)
			beat_armed = true;
		else if (beat_armed && jb->beat >= 0.55f && beat_gap >= 0.12f) {
			beat_armed = false;
			beat_gap = 0.0f;
			float col[3], a = rnd() * 6.2831853f, sp = (30.0f + 50.0f * jb->beat) * H / 36;
			hue += 0.09f + 0.08f * rnd();
			palette(look.colors, hue, col);
			for (int c = 0; c < 3; c++)
				col[c] *= 0.9f + 0.7f * jb->beat;
			splat(W * (0.15f + 0.7f * rnd()), H * (0.15f + 0.7f * rnd()), fcos(a) * sp, fsin(a) * sp, col,
			      2.4f + 2.4f * jb->beat);
		}
	}

	// Idle Puffs: now and then a puff of colour somewhere, while no finger's
	// down and no music's driving it.
	if (look.puffs && !down && jb->beat < 0.0f) {
		puff_in -= jb->dt;
		if (puff_in <= 0.0f) {
			float col[3], a = rnd() * 6.2831853f, sp = (20.0f + 25.0f * rnd()) * H / 36;
			hue += 0.13f + 0.1f * rnd();
			palette(look.colors, hue, col);
			for (int c = 0; c < 3; c++)
				col[c] *= 1.3f;
			splat(1 + rnd() * W, 1 + rnd() * H, fcos(a) * sp, fsin(a) * sp, col, 3.4f);
			puff_in = 1.4f + 1.8f * rnd();
		}
	}

	colour_begin(jb->dt, 1.0f / (1.0f + jb->dt * FADE_PER_S[look.fade]));
	step_flow(jb->dt, JACOBI[grid_now]);
	colour_finish();
	job_us = (uint32_t)(sceKernelGetProcessTimeWide() - now);
}

static int fluid_thread(SceSize args, void *argp) {
	(void)args;
	(void)argp;
	for (;;) {
		if (sceKernelWaitSema(job_sema, 1, NULL) < 0) {
			sceKernelDelayThread(100 * 1000);
			continue;
		}
		if (job_state != 1)
			continue;
		__sync_synchronize();
		run_step(&job_in);
		__sync_synchronize();
		job_state = 2;
	}
	return 0;
}

static void start_helpers(void);

static bool start_thread(void) {
	if (job_thread >= 0) {
		start_helpers(); // any that couldn't be made before
		return true;
	}
	if (thread_failed)
		return false;
	job_sema = sceKernelCreateSema("EngramFluid", 0, 0, 1, NULL);
	// Below SceShell's own threads, on the two cores its UI thread isn't on.
	// The simulation on core 1, and a helper for the colour's bottom half on core 2.
	job_thread = job_sema >= 0 ? sceKernelCreateThread("EngramFluid", fluid_thread, 0xBE, 0x4000, 0,
	                                                     SCE_KERNEL_CPU_MASK_USER_1, NULL)
	                           : -1;
	int ret = job_thread >= 0 ? sceKernelStartThread(job_thread, 0, NULL) : -1;
	log_line("fluid: thread 0x%08X (sema 0x%08X): start 0x%08X\n", (unsigned)job_thread, (unsigned)job_sema,
	         (unsigned)ret);
	if (ret < 0) {
		thread_failed = true; // steps on the UI thread instead
		job_thread = -1;
		return false;
	}
	start_helpers();
	return true;
}

static void start_helpers(void) {
	static int tries;
	for (int h = 0; h < HELPERS; h++) {
		if (helper_thread[h] >= 0 || tries >= 2 * HELPERS)
			continue;
		tries++;
		if (helper_go[h] < 0)
			helper_go[h] = sceKernelCreateSema("EngramFluidGo", 0, 0, 1, NULL);
		// Core 0's is below everything SceShell runs there: it gets what the UI leaves.
		SceUID t = helper_go[h] >= 0
		               ? sceKernelCreateThread(h ? "EngramFluid0" : "EngramFluid2", helper_entry, h ? 0xBF : 0xBE, 0x4000,
		                                       0, HELPER_CPU[h], NULL)
		               : -1;
		int arg = h;
		int hret = t >= 0 ? sceKernelStartThread(t, sizeof(arg), &arg) : -1;
		log_line("fluid: helper thread %d (core %d) 0x%08X: start 0x%08X\n", h, h ? 0 : 2, (unsigned)t,
		         (unsigned)hret);
		if (hret >= 0)
			helper_thread[h] = t; // else its rows go to the others
		else if (t >= 0)
			sceKernelDeleteThread(t);
	}
}

static void log_timing(int place, uint64_t now) {
	if (!log_at)
		log_at = now;
	if (now - log_at < 15 * 1000000ull)
		return;
	uint32_t r1 = rows_by[0], r2 = rows_by[1], r0 = rows_by[2], all = r0 + r1 + r2;
	rows_by[0] = rows_by[1] = rows_by[2] = 0;
	log_line("fluid: %s %dx%d, %u steps in 15 s, %u us a step (worst %u us)%s; colour rows: core 1 %u%%, core 2 %u%%, "
	         "core 0 %u%%\n",
	         "lock screen", DW, DH, steps_since_log,
	         (unsigned)(steps_since_log ? spent_us / steps_since_log : 0), (unsigned)worst_us,
	         job_thread < 0 ? ", on the UI thread" : "", (unsigned)(all ? r1 * 100 / all : 0),
	         (unsigned)(all ? r2 * 100 / all : 0), (unsigned)(all ? r0 * 100 / all : 0));
	log_at = now;
	spent_us = worst_us = 0;
	steps_since_log = 0;
}

// At boot the Live Area loads behind the lock screen, and Fluid takes no
// memory till it has: till the first loading animation SceShell started has
// stopped, or 30 s in. What SceShell has spare goes to the log along the way.
static bool live_area_loaded;
static uint64_t first_at;
static int surveys_timed;  // 30, 60 and 120 s in
static uint32_t survey_at; // a frame 5 s after the lock screen went
static int surveys_after;

static void boot_watch(uint64_t now) {
	if (!first_at) {
		first_at = now;
		memory_survey("at the first frame");
	}
	if (!live_area_loaded) {
		bool spun = loading_first_stopped();
		if (spun || now - first_at > 30ull * 1000000) {
			live_area_loaded = true;
			log_line("fluid: the Live Area has loaded (%s) at frame %u\n",
			         spun ? "its loading animation stopped" : "30 s in", (unsigned)fl_frame);
			memory_survey("once the Live Area loaded");
		}
	}
	static const unsigned TIMED_S[3] = {30, 60, 120};
	if (surveys_timed < 3 && now - first_at > TIMED_S[surveys_timed] * 1000000ull) {
		char when[32];
		sceClibSnprintf(when, sizeof(when), "%u s after boot", TIMED_S[surveys_timed]);
		surveys_timed++;
		memory_survey(when);
	}
	if (survey_at && fl_frame == survey_at) {
		survey_at = 0;
		memory_survey("5 s after the lock screen went");
	}
}

void fluid_frame(const Config *cfg) {
	uint32_t prev = fl_frame++;
	boot_watch(sceKernelGetProcessTimeWide());
	// Which place's smoke is on screen: the lock screen covers the home
	// screen, so while it's up the home screen's doesn't run, even with the
	// lock screen's off.
	int place = -1;
	if (seen_at[FLUID_LOCK] == prev && fl_frame > 1)
		place = want[FLUID_LOCK] ? FLUID_LOCK : -1;
	// The screen's off (music held on or not): let go, as when it's out of
	// sight, and made again as the screen comes back.
	if (engram_dark)
		place = -1;
	uint64_t now = sceKernelGetProcessTimeWide();
	bool busy = job_state == 1;

	if (place < 0) {
		asked_last_frame = false;
		// Out of sight (unlocked, a game or app running, turned off): its
		// memory goes back at once, as the home screen's wave and bubbles are
		// made again as it shows (the seventh test build gave it back half a
		// second after, and they were gone). A step running is waited for.
		if (cur_place >= 0 && ++off_frames > 0 && !busy) {
			job_state = 0;
			free_sim();
			cur_place = -1;
			if (surveys_after < 6) {
				surveys_after++;
				survey_at = fl_frame + 300;
			}
		}
		return;
	}
	off_frames = 0;
	if (place != cur_place) { // the other place: its own simulation, from fresh
		if (busy)
			return;
		job_state = 0;
		free_sim();
		cur_place = place;
	}
	Look look = look_of(cfg, place);
	if (!live_area_loaded) { // the lock screen shows as it would without smoke till then
		static bool told;
		if (!told) {
			told = true;
			log_line("fluid: the lock screen's up before the Live Area has loaded: waiting for it\n");
		}
		return;
	}
	if (retry_in > 0) { // no memory a moment ago
		retry_in--;
		return;
	}
	// A grid there was no memory for: the next one down that fits.
	int g = failed_grid >= 0 && look.grid >= failed_grid ? failed_grid - 1 : look.grid;
	if (g < 0)
		g = 0;
	if (g != grid_now) {
		if (busy)
			return;
		job_state = 0;
		// The threads first: their stacks need memory too, and the seventh
		// test build's helpers couldn't be made after HD 384 x 216's memory
		// was taken (0x80024302), so it ran on one core.
		start_thread();
		while (!alloc_sim(g)) {
			failed_grid = g;
			if (g == FLUID_GRID_48) {
				retry_in = 300;
				return;
			}
			g--;
		}
		started = false;
	}

	// 30 fps: a step every other frame. Each new picture makes SceShell draw
	// the screen again, so at 60 its UI thread drew the home screen 60 times a
	// second instead of the 30 it idles at (the second test build's log).
	if (!look.fps60 && (fl_frame & 1)) {
		asked_last_frame = true;
		log_timing(place, now);
		return;
	}

	// The last step's picture, into the texture.
	if (job_state == 2) {
		__sync_synchronize();
		if (!tex || tex_w != DW || tex_h != DH) {
			graph::Surface *t = make_surface(DW, DH);
			if (t) {
				if (tex)
					paf_surface_release(tex); // the planes keep theirs until they're given the new one
				tex = t;
				tex_w = DW;
				tex_h = DH;
			} else {
				// No pool has room: the next size down, as when there's no memory.
				log_line("fluid: no texture for colour %dx%d: the next size down\n", DW, DH);
				failed_grid = grid_now;
				job_state = 0;
				return;
			}
		} else {
			paf_surface_copy(tex, 0, px, ImageOrder_Linear, DW * 4, 0);
		}
		spent_us += job_us;
		if (job_us > worst_us)
			worst_us = job_us;
		steps_since_log++;
		job_state = 0;
	}

	// The next step.
	if (job_state == 0) {
		float dt = step_at && asked_last_frame ? (float)(now - step_at) / 1000000.0f : 1.0f / 30.0f;
		step_at = now;
		job_in.dt = fl_clamp(dt, 1.0f / 120.0f, 1.0f / 20.0f);
		job_in.look = look;
		job_in.beat = look.music > FLUID_MUSIC_OFF ? fluid_music_level(look.music - 1) : -1.0f;
		job_in.fresh = !started;
		job_in.resume = !asked_last_frame;
		started = true;
		if (start_thread()) {
			__sync_synchronize();
			job_state = 1;
			sceKernelSignalSema(job_sema, 1);
		} else {
			run_step(&job_in); // no thread: here, as the first test build did
			job_state = 2;
		}
	}
	asked_last_frame = true;
	log_timing(place, now);
}
