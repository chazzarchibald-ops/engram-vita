// ---- Keyboard & Keypad: the on-screen keyboard's keys, in a font ----
//
// The keyboard's keys aren't text: each is a picture in
// vs0:vsh/shell/ime_plugin.rco (581 of them: letters, digits, punctuation,
// the Chinese and Japanese layouts' keys), so no font reaches them (key
// probes, 2026-12-03). Here Engram, in Settings, makes a copy of that file
// with the English keyboard's and the number pad's keys drawn again in the
// Keyboard & Keypad font, as ur0:data/engram/keys/ime_plugin.rco, and
// engram_kernel.skprx opens it in the system's place for every process. A
// copy with the keys tinted red showed on the home screen's keyboard, the
// passcode keypad and VitaShell's (the apps' keyboards are SceShell's too):
// 2026-12-03.
//
// Each key keeps its picture's size and place. The pictures are drawn centred
// on their keys, with the baseline 27 px below the centre (H, x, a, g, y, the
// comma, #, ;: measured from the system's file), so a letter is put on that
// baseline; the floating marks (- _ * + ') are centred on where the system's
// were. One scale for all of them: the system's H's height, made smaller if
// a letter wouldn't fit its picture.

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stdint.h>
#include <stddef.h>

#include "engram.h"

// ---- One block of memory for the job, handed out in order ----

static uint8_t *arena;
static uint32_t arena_size, arena_used;

static void *arena_alloc(size_t size) {
	uint32_t at = (arena_used + 15) & ~15u;
	if (at + 16 + size > arena_size)
		return NULL;
	*(uint32_t *)(arena + at) = (uint32_t)size;
	arena_used = at + 16 + (uint32_t)size;
	return arena + at + 16;
}

static void *arena_realloc(void *p, size_t size) {
	if (!p)
		return arena_alloc(size);
	uint32_t old = *(uint32_t *)((uint8_t *)p - 16);
	if (size <= old)
		return p;
	void *q = arena_alloc(size);
	if (q)
		sceClibMemcpy(q, p, old);
	return q;
}

// ---- stb_truetype and stb_image's zlib, with no C library ----

static int kf_floor(float x) {
	int i = (int)x;
	return x < (float)i ? i - 1 : i;
}
static int kf_ceil(float x) {
	int i = (int)x;
	return x > (float)i ? i + 1 : i;
}
static float kf_sqrt(float x) {
	float r;
	__asm__("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
	return r;
}
static float kf_fabs(float x) {
	return x < 0 ? -x : x;
}
// Only the signed distance fields use these: never called here.
static float kf_unused2(float x, float y) {
	(void)y;
	return x;
}
static float kf_unused1(float x) {
	return x;
}
static size_t kf_strlen(const char *s) {
	size_t n = 0;
	while (s[n])
		n++;
	return n;
}

#define STBTT_ifloor(x) kf_floor(x)
#define STBTT_iceil(x) kf_ceil(x)
#define STBTT_sqrt(x) kf_sqrt(x)
#define STBTT_pow(x, y) kf_unused2(x, y)
#define STBTT_fmod(x, y) kf_unused2(x, y)
#define STBTT_cos(x) kf_unused1(x)
#define STBTT_acos(x) kf_unused1(x)
#define STBTT_fabs(x) kf_fabs(x)
#define STBTT_malloc(x, u) ((void)(u), arena_alloc(x))
#define STBTT_free(x, u) ((void)(u), (void)(x))
#define STBTT_assert(x) ((void)0)
#define STBTT_strlen(x) kf_strlen(x)
#define STBTT_memcpy sceClibMemcpy
#define STBTT_memset sceClibMemset
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "third_party/stb_truetype.h"
#pragma GCC diagnostic pop

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_ASSERT(x) ((void)0)
#define STBI_MALLOC(sz) arena_alloc(sz)
#define STBI_REALLOC(p, sz) arena_realloc((p), (sz))
#define STBI_FREE(p) ((void)(p))
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "third_party/stb_image.h"
#pragma GCC diagnostic pop

// ---- engram_kernel.skprx ----

extern "C" int engram_kernel_keys(int request); // paf_stubs.S, weak
#define UNRESOLVED_STUB 0x00010008
#define KEYS_MAKING 1
#define KEYS_DONE 2
#define KEYS_HOOKED 1

static bool kernel_keys_there(void) {
	return tai_lists_kernel_plugin() && *(const volatile uint32_t *)(uintptr_t)&engram_kernel_keys != UNRESOLVED_STUB;
}

// ---- The keys: the picture's id in ime_plugin.rco, and its character ----

struct KeyPic {
	uint32_t id;
	uint16_t ch;
	uint8_t floating; // centred where the system's was, not on the baseline
};

static const KeyPic KEY_PICS[] = {
	{0x17919868, '!'}, {0x8343710E, '#'}, {0x93B664DE, '*', 1}, {0x1AD97F93, '+', 1}, {0xA291BE75, ','},
	{0x1FF0F254, '\'', 1}, {0xC7FB7964, '-', 1}, {0x24ABC962, '.'}, {0x9175E85E, '/'}, {0x2BEC6256, '0'},
	{0x9F349C1A, '1'}, {0xC7FE4D54, '2'}, {0xF43EA615, '3'}, {0xD56C716A, '4'}, {0xA6CAECC6, '5'},
	{0x4C875163, '6'}, {0x968627A0, '7'}, {0x505FE64E, '8'}, {0x3ACE341C, '9'}, {0x6DCEA84A, ':'},
	{0x9A95BF73, ';'}, {0x658D7722, '?'}, {0x3CD89040, '@'}, {0xF09CE89E, 'A'}, {0xEF750DE8, 'B'},
	{0x37CF39A1, 'C'}, {0x61B5A0C9, 'D'}, {0xCED973AA, 'E'}, {0xE72120D7, 'F'}, {0x051884FA, 'G'},
	{0xE92CF016, 'H'}, {0xA635C932, 'I'}, {0xA1C8D6C3, 'J'}, {0x92F4B7DC, 'K'}, {0x93A5C616, 'L'},
	{0x9498C7C4, 'M'}, {0x20BD6AFB, 'N'}, {0xE01DE890, 'O'}, {0x7498BBC5, 'P'}, {0x228BB518, 'Q'},
	{0x4AAABEC9, 'R'}, {0x3F83B1A7, 'S'}, {0x6F7942CC, 'T'}, {0xE9CBFB03, 'U'}, {0xD4707D56, 'V'},
	{0x967AE393, 'W'}, {0x2CD2D8E8, 'X'}, {0x91F4016F, 'Y'}, {0x64FA46AC, 'Z'}, {0xC475D11C, '_', 1},
	{0x3549372D, 'a'}, {0x0DA6E31E, 'b'}, {0x49AEADB0, 'c'}, {0xFCF148AE, 'd'}, {0x428DD9F3, 'e'},
	{0xBCB351A7, 'f'}, {0x6E1FF504, 'g'}, {0x85108D0A, 'h'}, {0xE54B7A43, 'i'}, {0x69A764C3, 'j'},
	{0x153192A7, 'k'}, {0xC7F3A938, 'l'}, {0xED81C4C0, 'm'}, {0x49FAD3FB, 'n'}, {0x55E0973D, 'o'},
	{0xCDAD2A49, 'p'}, {0x98A9127B, 'q'}, {0x1D0448B7, 'r'}, {0x1C71BA84, 's'}, {0x265672DA, 't'},
	{0x5560BC0E, 'u'}, {0xB8B71D44, 'v'}, {0x34AE2301, 'w'}, {0xA5310870, 'x'}, {0x26FA9831, 'y'},
	{0x6327AB35, 'z'},
};
#define KEY_PIC_COUNT (int)(sizeof(KEY_PICS) / sizeof(KEY_PICS[0]))
#define BASELINE_BELOW_CENTRE 27

static const KeyPic *key_pic(uint32_t id) {
	for (int i = 0; i < KEY_PIC_COUNT; i++)
		if (KEY_PICS[i].id == id)
			return &KEY_PICS[i];
	return NULL;
}

// ---- ime_plugin.rco ----

#define SYSTEM_RCO "vs0:vsh/shell/ime_plugin.rco"
#define KEYS_DIR DATA_DIR "/keys"
#define KEYS_RCO KEYS_DIR "/ime_plugin.rco"
#define KEYS_TMP KEYS_DIR "/ime_plugin.tmp"
#define RCO_MAX (2 * 1024 * 1024)
#define OUT_EXTRA (768 * 1024)  // the drawn keys uncompressed: about 400 KB on 3.65
#define WORK_EXTRA (512 * 1024) // the list of files, and one key's work at a time
#define KEY_FONT_MAX (8 * 1024 * 1024)
#define FILES_MAX 1024
#define ATTR_INT 1
#define ATTR_STRING 3
#define ATTR_FILE 8
#define ATTR_IDHASH 11

static uint32_t rd32(const uint8_t *p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd16(const uint8_t *p) {
	return (uint16_t)(p[0] | (p[1] << 8));
}
static void wr32(uint8_t *p, uint32_t v) {
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}
static void wr16(uint8_t *p, uint16_t v) {
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

struct Rco {
	const uint8_t *d;
	uint32_t size;
	uint32_t tree, tree_size, idhash, idhash_size, strs, strs_size, files, files_size;
};

struct FileRef {
	uint32_t src_at;  // the src attribute's place in the file: its offset and size at +8, +12
	uint32_t orig_at; // origsize's, or 0
	uint32_t id;      // the element's id hash, or 0
	uint32_t off, size;
	bool texture, compressed;
};

static FileRef *refs;
static int ref_count;

static const char *rco_str(const Rco *r, uint32_t off) {
	return off < r->strs_size ? (const char *)r->d + r->strs + off : "";
}

static void rco_walk(const Rco *r, uint32_t off, int depth) {
	int guard = 0;
	while (off != 0xFFFFFFFFu && depth < 16 && guard++ < 4096) {
		if (off + 28 > r->tree_size)
			return;
		const uint8_t *e = r->d + r->tree + off;
		uint32_t name = rd32(e), attrs = rd32(e + 4), next = rd32(e + 16), child = rd32(e + 20);
		if (attrs > 64 || off + 28 + attrs * 16 > r->tree_size)
			return;
		FileRef f;
		sceClibMemset(&f, 0, sizeof(f));
		bool has_src = false;
		for (uint32_t i = 0; i < attrs; i++) {
			const uint8_t *a = e + 28 + i * 16;
			const char *an = rco_str(r, rd32(a));
			uint32_t kind = rd32(a + 4), v1 = rd32(a + 8), v2 = rd32(a + 12);
			if (str_eq(an, "src") && kind == ATTR_FILE) {
				has_src = true;
				f.src_at = (uint32_t)(a - r->d);
				f.off = v1;
				f.size = v2;
			} else if (str_eq(an, "origsize") && kind == ATTR_INT) {
				f.orig_at = (uint32_t)(a - r->d);
			} else if (str_eq(an, "id") && kind == ATTR_IDHASH && v1 + 8 <= r->idhash_size) {
				f.id = rd32(r->d + r->idhash + v1 + 4);
			} else if (str_eq(an, "compress") && kind == ATTR_STRING) {
				f.compressed = str_eq(rco_str(r, v1), "on");
			}
		}
		f.texture = str_eq(rco_str(r, name), "texture");
		if (has_src && ref_count < FILES_MAX)
			refs[ref_count++] = f;
		if (child != 0xFFFFFFFFu)
			rco_walk(r, child, depth + 1);
		off = next;
	}
}

// ---- GIM, the pictures' format ----

struct Gim {
	uint8_t *d;
	uint32_t size;
	uint32_t img;   // the image block
	uint32_t pal;   // the palette block, or 0
	int fmt, w, h, pitch;
	uint32_t pixels, palette; // where they start
};

static uint32_t gim_find(const uint8_t *d, uint32_t pos, uint32_t end, int want, int depth) {
	int guard = 0;
	while (pos + 16 <= end && depth < 4 && guard++ < 32) {
		int id = rd16(d + pos);
		uint32_t size = rd32(d + pos + 4), data = rd32(d + pos + 12);
		if (size < 16 || pos + size > end)
			return 0;
		if (id == want)
			return pos;
		if (id == 2 || id == 3) {
			uint32_t r = gim_find(d, pos + data, pos + size, want, depth + 1);
			if (r)
				return r;
		}
		pos += size;
	}
	return 0;
}

static bool gim_parse(Gim *g) {
	if (g->size < 0x40 || g->d[0] != 'M' || g->d[1] != 'I' || g->d[2] != 'G')
		return false;
	g->img = gim_find(g->d, 0x10, g->size, 4, 0);
	g->pal = gim_find(g->d, 0x10, g->size, 5, 0);
	if (!g->img)
		return false;
	const uint8_t *h = g->d + g->img + rd32(g->d + g->img + 12);
	g->fmt = rd16(h + 4);
	g->w = rd16(h + 8);
	g->h = rd16(h + 10);
	int order = rd16(h + 6);
	g->pixels = g->img + 16 + rd32(h + 0x1C);
	if (order != 0 || g->w <= 0 || g->h <= 0 || g->w > 512 || g->h > 512)
		return false;
	if (g->fmt == 5) {
		if (!g->pal)
			return false;
		const uint8_t *ph = g->d + g->pal + rd32(g->d + g->pal + 12);
		if (rd16(ph + 4) != 3 || rd16(ph + 8) * rd16(ph + 10) < 256)
			return false; // a palette of 256 RGBA colours
		g->palette = g->pal + 16 + rd32(ph + 0x1C);
		g->pitch = (g->w + 15) & ~15;
	} else if (g->fmt == 3) {
		g->pitch = (g->w * 4 + 15) & ~15;
	} else {
		return false;
	}
	if (g->pixels + (uint32_t)g->pitch * g->h > g->size)
		return false;
	return true;
}

static void gim_px(const Gim *g, int x, int y, uint8_t rgba[4]) {
	const uint8_t *p = g->fmt == 5 ? g->d + g->palette + g->d[g->pixels + y * g->pitch + x] * 4
	                               : g->d + g->pixels + y * g->pitch + x * 4;
	rgba[0] = p[0];
	rgba[1] = p[1];
	rgba[2] = p[2];
	rgba[3] = p[3];
}

// The system's letter: its dark pixels' box, and the colours of its letter
// and of the light edge under it.
struct Ink {
	int x0, y0, x1, y1; // x1, y1 inclusive; x0 > x1 for none
	int dark[3], light[3];
};

static void gim_ink(const Gim *g, Ink *ink) {
	ink->x0 = ink->y0 = 9999;
	ink->x1 = ink->y1 = -1;
	uint32_t dn = 0, ln = 0, ds[3] = {0, 0, 0}, ls[3] = {0, 0, 0};
	for (int y = 0; y < g->h; y++)
		for (int x = 0; x < g->w; x++) {
			uint8_t c[4];
			gim_px(g, x, y, c);
			if (c[3] < 96)
				continue;
			int lum = (c[0] + c[1] + c[2]) / 3;
			if (lum <= 100) {
				if (x < ink->x0) ink->x0 = x;
				if (y < ink->y0) ink->y0 = y;
				if (x > ink->x1) ink->x1 = x;
				if (y > ink->y1) ink->y1 = y;
				if (c[3] >= 200) {
					for (int k = 0; k < 3; k++)
						ds[k] += c[k];
					dn++;
				}
			} else {
				for (int k = 0; k < 3; k++)
					ls[k] += c[k];
				ln++;
			}
		}
	for (int k = 0; k < 3; k++) {
		ink->dark[k] = dn ? (int)(ds[k] / dn) : 40;
		ink->light[k] = ln ? (int)(ls[k] / ln) : 150;
	}
}

// ---- Drawing a key ----

struct Font {
	stbtt_fontinfo info;
	float scale; // the one for every key
};

// Where the glyph goes at scale s: its box from the font, and the picture
// it's drawn in. The system's pictures are cropped to the system's letters
// (M is 56x58, W 68x58), so another font's letter often isn't inside one;
// the keyboard draws each picture at its own size, centred on the key (the
// 108x108 '#' and ';' sit like the cropped ones), so a key's new picture is
// the system's grown evenly round its centre till the glyph is inside it.
struct Place {
	int glyph, x0, y0, x1, y1;
	int w, h;      // the new picture
	int left, top; // the glyph's top left in it
	float s;
};

#define KEY_PIC_MAX 160 // the widest or tallest picture drawn: about 64 px on the screen

static int imax(int a, int b) {
	return a > b ? a : b;
}

static void place_glyph(const Font *f, const KeyPic *k, const Gim *g, const Ink *ink, float s, Place *p) {
	p->s = s;
	stbtt_GetGlyphBitmapBox(&f->info, p->glyph, s, s, &p->x0, &p->y0, &p->x1, &p->y1);
	int gw = p->x1 - p->x0, gh = p->y1 - p->y0;
	int lx, ty; // its top left from the picture's centre
	if (k->floating && ink->x0 <= ink->x1) {
		lx = (ink->x0 + ink->x1 + 1) / 2 - g->w / 2 - gw / 2;
		ty = (ink->y0 + ink->y1 + 1) / 2 - g->h / 2 - gh / 2;
	} else {
		lx = -gw / 2;
		ty = BASELINE_BELOW_CENTRE + p->y0;
	}
	// A pixel to spare round it, and a row under it for the light edge.
	int hw = imax((g->w + 1) / 2, imax(-lx, lx + gw) + 1);
	int hh = imax((g->h + 1) / 2, imax(-ty, ty + gh + 1) + 1);
	p->w = hw * 2;
	p->h = hh * 2;
	p->left = hw + lx;
	p->top = hh + ty;
}

static bool fits(const Place *p) {
	return p->x1 > p->x0 && p->y1 > p->y0 && p->w <= KEY_PIC_MAX && p->h <= KEY_PIC_MAX;
}

// The largest scale up to s at which it fits; 0 if none does.
static float fitting_scale(const Font *f, const KeyPic *k, const Gim *g, const Ink *ink, float s, Place *p) {
	for (int i = 0; i < 40; i++) {
		place_glyph(f, k, g, ink, s, p);
		if (fits(p))
			return s;
		s *= 0.97f;
	}
	return 0.0f;
}

// A picture like the system's g (its format, and palette when it has one), w x h and clear.
// The system's are all laid out the one way: the file's header, block 2
// holding block 3, holding the image (block 4) and its palette (block 5).
static bool gim_new(const Gim *g, int w, int h, Gim *n) {
	const uint32_t IMG = 0x30, HDR = 0x40, PIX = 0x40;
	if (g->img != IMG || rd32(g->d + IMG + 12) != 16 || rd32(g->d + IMG + 16 + 0x1C) != PIX)
		return false;
	uint32_t img_block = rd32(g->d + IMG + 4);
	uint32_t pal_block = g->fmt == 5 ? rd32(g->d + g->pal + 4) : 0;
	if (g->fmt == 5 && (g->pal != IMG + img_block || g->pal + pal_block > g->size))
		return false;
	int pitch = g->fmt == 5 ? (w + 15) & ~15 : (w * 4 + 15) & ~15;
	uint32_t data = (uint32_t)pitch * h;
	uint32_t block = 16 + PIX + data;
	uint32_t total = IMG + block + pal_block;
	uint8_t *d = (uint8_t *)arena_alloc(total);
	if (!d)
		return false;
	sceClibMemcpy(d, g->d, HDR + PIX); // the headers, the image's too
	wr32(d + 0x10 + 4, total - 0x10); // block 2's size
	wr32(d + 0x20 + 4, total - 0x20); // block 3's
	wr32(d + IMG + 4, block);         // the image's, and where the next block is
	wr32(d + IMG + 8, block);
	wr16(d + HDR + 8, (uint16_t)w);
	wr16(d + HDR + 10, (uint16_t)h);
	wr32(d + HDR + 0x20, PIX + data); // where the pixels end
	sceClibMemset(d + HDR + PIX, 0, data);
	if (pal_block)
		sceClibMemcpy(d + IMG + block, g->d + g->pal, pal_block);
	sceClibMemset(n, 0, sizeof(*n));
	n->d = d;
	n->size = total;
	return gim_parse(n) && n->w == w && n->h == h && n->pitch == pitch;
}

// The palette of a drawn key: 0 clear, 1-127 the letter's colour, more
// opaque each step, 128-255 the light edge's.
static void key_palette(uint8_t *pal, const Ink *ink) {
	sceClibMemset(pal, 0, 256 * 4);
	for (int i = 1; i < 128; i++) {
		uint8_t *e = pal + i * 4;
		e[0] = (uint8_t)ink->dark[0];
		e[1] = (uint8_t)ink->dark[1];
		e[2] = (uint8_t)ink->dark[2];
		e[3] = (uint8_t)(i * 255 / 127);
	}
	for (int i = 128; i < 256; i++) {
		uint8_t *e = pal + i * 4;
		e[0] = (uint8_t)ink->light[0];
		e[1] = (uint8_t)ink->light[1];
		e[2] = (uint8_t)ink->light[2];
		e[3] = (uint8_t)((i - 127) * 255 / 128);
	}
}

// Draws the key on a new picture n, from the system's sys.
static bool draw_key(const Font *f, const KeyPic *k, const Gim *sys, const Ink *ink, Gim *n, int *logs) {
	Place p;
	p.glyph = stbtt_FindGlyphIndex(&f->info, k->ch);
	if (!p.glyph)
		return false; // the font hasn't it: the system's stays
	float s = fitting_scale(f, k, sys, ink, f->scale, &p);
	int gw = p.x1 - p.x0, gh = p.y1 - p.y0;
	if (s <= 0.0f || !gim_new(sys, p.w, p.h, n))
		return false;
	Gim *g = n;
	uint8_t *cover = (uint8_t *)arena_alloc((size_t)gw * gh);
	if (!cover)
		return false;
	stbtt_MakeGlyphBitmap(&f->info, cover, gw, gh, gw, s, s, p.glyph);
	if (g->fmt == 5)
		key_palette(g->d + g->palette, ink);
	for (int y = 0; y < g->h; y++)
		for (int x = 0; x < g->w; x++) {
			int gx = x - p.left, gy = y - p.top;
			int a = gx >= 0 && gx < gw && gy >= 0 && gy < gh ? cover[gy * gw + gx] : 0;
			int l = gx >= 0 && gx < gw && gy - 1 >= 0 && gy - 1 < gh ? cover[(gy - 1) * gw + gx] : 0;
			l = l * 3 / 4; // the light edge, a pixel lower, under the letter
			if (g->fmt == 5) {
				uint8_t v = 0;
				if (a >= 4)
					v = (uint8_t)(1 + a * 126 / 255);
				else if (l >= 4)
					v = (uint8_t)(128 + l * 127 / 255);
				g->d[g->pixels + y * g->pitch + x] = v;
			} else {
				uint8_t *o = g->d + g->pixels + y * g->pitch + x * 4;
				// the letter over its light edge
				int oa = a + l * (255 - a) / 255;
				for (int c = 0; c < 3; c++)
					o[c] = (uint8_t)(oa ? (ink->dark[c] * a + ink->light[c] * l * (255 - a) / 255) / oa : 0);
				o[3] = (uint8_t)oa;
			}
		}
	if (*logs < 6) {
		(*logs)++;
		log_line("keys: '%c' in %dx%d (the system's %dx%d): glyph %dx%d at (%d,%d), scale %d%% of the shared one\n",
		         k->ch, g->w, g->h, sys->w, sys->h, gw, gh, p.left, p.top, (int)(s * 100.0f / f->scale));
	}
	return true;
}

// ---- zlib, stored ----

static uint32_t zlib_stored_size(uint32_t n) {
	return 2 + n + (n / 65535 + 1) * 5 + 4;
}

static uint32_t zlib_stored(uint8_t *out, const uint8_t *in, uint32_t n) {
	uint8_t *d = out;
	*d++ = 0x78;
	*d++ = 0x01;
	uint32_t done = 0, a = 1, b = 0;
	do {
		uint32_t len = n - done > 65535 ? 65535 : n - done;
		*d++ = done + len == n;
		wr16(d, (uint16_t)len);
		wr16(d + 2, (uint16_t)~len);
		d += 4;
		sceClibMemcpy(d, in + done, len);
		for (uint32_t i = 0; i < len; i++) {
			a = (a + in[done + i]) % 65521;
			b = (b + a) % 65521;
		}
		d += len;
		done += len;
	} while (done < n);
	uint32_t adler = (b << 16) | a;
	d[0] = (uint8_t)(adler >> 24);
	d[1] = (uint8_t)(adler >> 16);
	d[2] = (uint8_t)(adler >> 8);
	d[3] = (uint8_t)adler;
	return (uint32_t)(d + 4 - out);
}

// ---- zlib, packed ----
// Deflate with the fixed codes and one kind of match: a run of the byte
// before (distance 1). A key's picture is mostly clear rows, so this does
// nearly as well as zlib's own for it.

struct Bits {
	uint8_t *d;
	uint32_t at, cap, buf;
	int n;
	bool over;
};

static void bits_put(Bits *b, uint32_t v, int count) { // least significant bit first
	b->buf |= v << b->n;
	b->n += count;
	while (b->n >= 8) {
		if (b->at < b->cap)
			b->d[b->at++] = (uint8_t)b->buf;
		else
			b->over = true;
		b->buf >>= 8;
		b->n -= 8;
	}
}

static void bits_code(Bits *b, uint32_t code, int len) { // a Huffman code, most significant bit first
	for (int i = len - 1; i >= 0; i--)
		bits_put(b, (code >> i) & 1, 1);
}

static void bits_symbol(Bits *b, int sym) { // a literal or length, by the fixed codes
	if (sym < 144)
		bits_code(b, 0x30 + sym, 8);
	else if (sym < 256)
		bits_code(b, 0x190 + (sym - 144), 9);
	else if (sym < 280)
		bits_code(b, sym - 256, 7);
	else
		bits_code(b, 0xC0 + (sym - 280), 8);
}

static const uint16_t LEN_BASE[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t LEN_EXTRA[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};

// Packs n bytes into out (room for zlib_stored_size(n)); stored if packing doesn't help.
static uint32_t zlib_pack(uint8_t *out, const uint8_t *in, uint32_t n) {
	uint32_t room = zlib_stored_size(n);
	Bits b = {out, 0, room - 4, 0, 0, false};
	bits_put(&b, 0x78, 8);
	bits_put(&b, 0x01, 8);
	bits_put(&b, 1, 1); // the last block
	bits_put(&b, 1, 2); // fixed codes
	uint32_t i = 0;
	while (i < n && !b.over) {
		uint32_t run = 0;
		if (i > 0)
			while (run < 258 && i + run < n && in[i + run] == in[i - 1])
				run++;
		if (run >= 3) {
			int c = 28;
			while (LEN_BASE[c] > run)
				c--;
			bits_symbol(&b, 257 + c);
			if (LEN_EXTRA[c])
				bits_put(&b, run - LEN_BASE[c], LEN_EXTRA[c]);
			bits_code(&b, 0, 5); // distance 1
			i += run;
		} else {
			bits_symbol(&b, in[i]);
			i++;
		}
	}
	bits_symbol(&b, 256);
	if (b.n)
		bits_put(&b, 0, 8 - b.n);
	if (b.over)
		return zlib_stored(out, in, n);
	uint32_t a = 1, s2 = 0;
	for (uint32_t j = 0; j < n; j++) {
		a = (a + in[j]) % 65521;
		s2 = (s2 + a) % 65521;
	}
	uint32_t adler = (s2 << 16) | a;
	out[b.at] = (uint8_t)(adler >> 24);
	out[b.at + 1] = (uint8_t)(adler >> 16);
	out[b.at + 2] = (uint8_t)(adler >> 8);
	out[b.at + 3] = (uint8_t)adler;
	return b.at + 4;
}

// ---- Files ----

static int read_file(const char *path, uint8_t **out, uint32_t max, uint32_t *size) {
	SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
	if (fd < 0)
		return fd;
	SceOff end = sceIoLseek(fd, 0, SCE_SEEK_END);
	sceIoLseek(fd, 0, SCE_SEEK_SET);
	if (end <= 0 || end > max) {
		sceIoClose(fd);
		return -2;
	}
	uint8_t *d = (uint8_t *)arena_alloc((size_t)end);
	if (!d) {
		sceIoClose(fd);
		return -3;
	}
	uint32_t got = 0;
	while (got < (uint32_t)end) {
		int n = sceIoRead(fd, d + got, (uint32_t)end - got);
		if (n <= 0)
			break;
		got += n;
	}
	sceIoClose(fd);
	if (got != (uint32_t)end)
		return -4;
	*out = d;
	*size = got;
	return 0;
}

static int file_size(const char *path) {
	SceIoStat st;
	return sceIoGetstat(path, &st) < 0 ? -1 : (int)st.st_size;
}

// ---- The job ----

extern "C" void *sce_paf_malloc(size_t size);
extern "C" void sce_paf_free(void *ptr);

static void kernel_done(void) {
	if (kernel_keys_there())
		engram_kernel_keys(KEYS_DONE);
}

static int remove_keys(void) {
	int ret = sceIoRemove(KEYS_RCO);
	kernel_done();
	log_line("keys: the system's keys (removed %s: 0x%08X)\n", KEYS_RCO, (unsigned)ret);
	return 0;
}

static int make_keys(const char *font_file) {
	char font_path[128];
	sceClibSnprintf(font_path, sizeof(font_path), FONT_DIR "/%s", font_file);
	int font_bytes = file_size(font_path), rco_bytes = 0;
	if (font_bytes <= 0 || font_bytes > KEY_FONT_MAX)
		return -10;
	rco_bytes = file_size(SYSTEM_RCO);
	if (rco_bytes <= 0 || rco_bytes > RCO_MAX)
		return -13;
	// The system's file, the font, the new file (the system's and room for
	// the drawn keys, stored uncompressed), and a little for each key's work,
	// given back after each. 9 MB asked for at once wasn't there in Settings
	// (0x80024302, 2026-12-03).
	uint32_t out_cap = (uint32_t)rco_bytes + OUT_EXTRA;
	uint32_t need = (uint32_t)font_bytes + (uint32_t)rco_bytes + out_cap + WORK_EXTRA;
	SceKernelFreeMemorySizeInfo mem;
	sceClibMemset(&mem, 0, sizeof(mem));
	mem.size = sizeof(mem);
	sceKernelGetFreeMemorySize(&mem);
	static const struct { uint32_t type, round; const char *name; } kinds[] = {
		{SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0xFFF, "main"},
		{SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, 0xFFFFF, "contiguous"},
		{SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 0x3FFFF, "video"},
	};
	SceUID block = -1;
	for (unsigned k = 0; k < sizeof(kinds) / sizeof(kinds[0]) && block < 0; k++) {
		uint32_t size = (need + kinds[k].round) & ~kinds[k].round;
		block = sceKernelAllocMemBlock("EngramKeys", kinds[k].type, size, NULL);
		log_line("keys: %u KB of %s memory (free: main %u KB, contiguous %u KB, video %u KB): 0x%08X\n",
		         (unsigned)(size / 1024), kinds[k].name, (unsigned)(mem.size_user / 1024),
		         (unsigned)(mem.size_phycont / 1024), (unsigned)(mem.size_cdram / 1024), (unsigned)block);
		if (block >= 0)
			need = size;
	}
	// SceShell has no memory left for new blocks (all three refused, 2026-12-03);
	// its own heap, which the music covers use, is the next place to ask.
	void *base = NULL;
	if (block >= 0) {
		sceKernelGetMemBlockBase(block, &base);
	} else {
		base = sce_paf_malloc(need);
		log_line("keys: %u KB of SceShell's heap: %s\n", (unsigned)(need / 1024), base ? "yes" : "no");
		if (!base)
			return -11;
	}
	arena = (uint8_t *)base;
	arena_size = need;
	arena_used = 0;
	int result = -12;
	int logs = 0, drawn = 0, kept = 0;

	do {
		Rco r;
		sceClibMemset(&r, 0, sizeof(r));
		uint8_t *rco = NULL;
		uint32_t rco_size = 0;
		bool kernel = kernel_keys_there();
		int hooked = kernel ? engram_kernel_keys(KEYS_MAKING) : -1;
		int rc = read_file(SYSTEM_RCO, &rco, RCO_MAX, &rco_size);
		if (rc < 0) {
			log_line("keys: couldn't read " SYSTEM_RCO ": %d\n", rc);
			result = -13;
			break;
		}
		rco_bytes = (int)rco_size;
		log_line("keys: kernel plugin %s (0x%08X), " SYSTEM_RCO " %u bytes\n",
		         kernel ? "there" : "missing: the keys won't show until engram_kernel.skprx is installed",
		         (unsigned)hooked, (unsigned)rco_size);
		r.d = rco;
		r.size = rco_size;
		if (rco_size < 0x50 || rco[0] != 'R' || rco[1] != 'C' || rco[2] != 'O' || rco[3] != 'F') {
			result = -14;
			break;
		}
		r.tree = rd32(rco + 8);
		r.tree_size = rd32(rco + 12);
		r.idhash = rd32(rco + 8 + 2 * 8);
		r.idhash_size = rd32(rco + 12 + 2 * 8);
		r.strs = rd32(rco + 8 + 3 * 8);
		r.strs_size = rd32(rco + 12 + 3 * 8);
		r.files = rd32(rco + 8 + 8 * 8);
		r.files_size = rd32(rco + 12 + 8 * 8);
		if (r.tree + r.tree_size > rco_size || r.strs + r.strs_size > rco_size || r.idhash + r.idhash_size > rco_size ||
		    r.files + r.files_size > rco_size) {
			result = -15;
			break;
		}
		refs = (FileRef *)arena_alloc(sizeof(FileRef) * FILES_MAX);
		ref_count = 0;
		if (!refs)
			break;
		rco_walk(&r, 0, 0);
		// In the order they're in the file.
		for (int i = 1; i < ref_count; i++)
			for (int j = i; j > 0 && refs[j].off < refs[j - 1].off; j--) {
				FileRef t = refs[j];
				refs[j] = refs[j - 1];
				refs[j - 1] = t;
			}

		// The font, and its scale: the system's H's height.
		uint8_t *font_data = NULL;
		uint32_t font_size = 0;
		if (read_file(font_path, &font_data, KEY_FONT_MAX, &font_size) < 0) {
			result = -16;
			break;
		}
		Font font;
		if (!stbtt_InitFont(&font.info, font_data, stbtt_GetFontOffsetForIndex(font_data, 0))) {
			log_line("keys: %s isn't a font stb_truetype reads\n", font_file);
			result = -17;
			break;
		}
		int hx0, hy0, hx1, hy1;
		int hglyph = stbtt_FindGlyphIndex(&font.info, 'H');
		if (!hglyph || !stbtt_GetGlyphBox(&font.info, hglyph, &hx0, &hy0, &hx1, &hy1) || hy1 <= hy0) {
			log_line("keys: %s has no H to measure\n", font_file);
			result = -18;
			break;
		}
		const float system_h = 56.0f; // the system's H, rows 1 to 56 of its 58
		font.scale = system_h / (float)(hy1 - hy0);
		const float base_scale = font.scale;

		// The new file: everything before the files as it is, then each file
		// again, the keys drawn.
		uint8_t *out = (uint8_t *)arena_alloc(out_cap);
		if (!out)
			break;
		sceClibMemcpy(out, rco, r.files);
		uint32_t at = 0, cap = out_cap - r.files;
		uint32_t mark = arena_used; // each key's work is given back after it
		uint8_t *files = out + r.files;
		bool full = false;
		// One shared scale for the letters and digits: the largest every one fits at.
		{
			for (int i = 0; i < ref_count; i++) {
				arena_used = mark;
				const FileRef *f = &refs[i];
				const KeyPic *k = f->texture && f->compressed && f->orig_at ? key_pic(f->id) : NULL;
				if (!k || k->floating)
					continue;
				uint32_t orig = rd32(rco + f->orig_at + 8);
				uint8_t *gd = (uint8_t *)arena_alloc(orig);
				if (!gd)
					continue;
				Gim g;
				sceClibMemset(&g, 0, sizeof(g));
				g.d = gd;
				g.size = (uint32_t)stbi_zlib_decode_buffer((char *)gd, (int)orig, (const char *)rco + r.files + f->off,
				                                           (int)f->size);
				if (g.size != orig || !gim_parse(&g))
					continue;
				Ink ink;
				gim_ink(&g, &ink);
				Place p;
				p.glyph = stbtt_FindGlyphIndex(&font.info, k->ch);
				if (!p.glyph || (k->ch < '0' || (k->ch > '9' && k->ch < 'A') || (k->ch > 'Z' && k->ch < 'a')))
					continue; // only letters and digits set the shared scale
				float s = fitting_scale(&font, k, &g, &ink, font.scale, &p);
				if (s < base_scale * 0.7f)
					s = base_scale * 0.7f; // a letter that wide makes itself smaller, not every key
				if (s < font.scale) {
					if (logs < 6) {
						logs++;
						log_line("keys: '%c' needs the scale down to %d%%\n", k->ch, (int)(s * 100.0f / font.scale));
					}
					font.scale = s;
				}
			}
		}
		log_line("keys: %s: font scale %d/100000, %d%% of the H's (the system's H is 56 px)\n", font_file,
		         (int)(font.scale * 100000.0f), (int)(font.scale * 100.0f / base_scale));

		for (int i = 0; i < ref_count && !full; i++) {
			arena_used = mark;
			const FileRef *f = &refs[i];
			const uint8_t *blob = rco + r.files + f->off;
			uint32_t blob_size = f->size, orig_size = 0;
			const KeyPic *k = f->texture && f->compressed && f->orig_at ? key_pic(f->id) : NULL;
			uint8_t *gd = NULL;
			if (k) {
				uint32_t orig = rd32(rco + f->orig_at + 8);
				gd = (uint8_t *)arena_alloc(orig);
				Gim g;
				sceClibMemset(&g, 0, sizeof(g));
				g.d = gd;
				g.size = gd ? (uint32_t)stbi_zlib_decode_buffer((char *)gd, (int)orig, (const char *)blob, (int)blob_size) : 0;
				Ink ink;
				Gim n;
				if (gd && g.size == orig && gim_parse(&g) && (gim_ink(&g, &ink), true) &&
				    draw_key(&font, k, &g, &ink, &n, &logs)) {
					uint8_t *z = (uint8_t *)arena_alloc(zlib_stored_size(n.size));
					if (z) {
						blob_size = zlib_pack(z, n.d, n.size);
						blob = z;
						orig_size = n.size;
						drawn++;
					}
				} else {
					kept++;
				}
			}
			at = (at + 15) & ~15u;
			if (at + blob_size > cap) {
				full = true;
				break;
			}
			sceClibMemcpy(files + at, blob, blob_size);
			wr32(out + f->src_at + 8, at);
			wr32(out + f->src_at + 12, blob_size);
			if (orig_size)
				wr32(out + f->orig_at + 8, orig_size);
			at += blob_size;
		}
		if (full) {
			result = -19;
			break;
		}
		wr32(out + 12 + 8 * 8, at); // the files' table, its new size
		uint32_t total = r.files + at;
		arena_used = mark;

		sceIoMkdir(KEYS_DIR, 0777);
		SceUID fd = sceIoOpen(KEYS_TMP, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		int wrote = fd >= 0 ? sceIoWrite(fd, out, total) : fd;
		if (fd >= 0)
			sceIoClose(fd);
		if (wrote != (int)total) {
			sceIoRemove(KEYS_TMP);
			log_line("keys: writing " KEYS_TMP " failed: 0x%08X\n", (unsigned)wrote);
			result = -20;
			break;
		}
		sceIoRemove(KEYS_RCO);
		int ren = sceIoRename(KEYS_TMP, KEYS_RCO);
		log_line("keys: wrote " KEYS_RCO " (%u bytes, %d files): %d keys drawn in %s, %d kept as the system's, "
		         "rename 0x%08X, %u KB of memory used\n",
		         (unsigned)total, ref_count, drawn, font_file, kept, (unsigned)ren, (unsigned)(arena_used / 1024));
		result = ren < 0 ? -21 : drawn;
	} while (0);

	kernel_done();
	arena = NULL;
	if (block >= 0)
		sceKernelFreeMemBlock(block);
	else
		sce_paf_free(base);
	if (result < 0)
		log_line("keys: not made from %s (%d bytes, ime_plugin.rco %d bytes): %d\n", font_file, font_bytes, rco_bytes,
		         result);
	return result;
}

// After Keyboard & Keypad's font (or the Live Area's, for Same as Live
// Area) is set: the keys drawn in it, or the system's again. Returns the keys
// drawn, 0 for the system's, < 0 if they couldn't be made (the file there is
// left as it was).
int keys_update(const Config *cfg) {
	const char *file = font_for_place(cfg, PLACE_KEYBOARD);
	if (!file[0])
		return remove_keys();
	int n = kf_strlen(file);
	if (n > 4 && (file[n - 4] == '.') && (file[n - 3] == 'p' || file[n - 3] == 'P')) {
		log_line("keys: %s is a .pvf, which can't be drawn with: the keys stay as they are\n", file);
		return -1;
	}
	return make_keys(file);
}
