// System > Loading Animations: Engram's own loading animations in place of
// the system's.
//
// The system's loading animation is Paf's BusyIndicator widget, a ring of
// balls going round. SceShell has several (vs0:vsh/shell's .rco dumps):
// topmenu_plugin's after the boot warning (72 px, light blue), livearea_plugin's
// (32 px), indicator_plugin's (58 and 22 px). Engram finds them in SceShell's
// pages, makes their own balls clear (SetColor doesn't reach a widget's
// children) and draws its animation in planes it makes as their children, so
// the animation shows, hides, fades, moves and goes with them. Other apps
// (Settings, the Store...) are their own processes with their own spinners,
// which this doesn't reach.
//
// When one runs: SceShell starts and stops them itself, through its imports
// of BusyIndicator::Start and Stop, which Engram hooks (SceShell's imports,
// not Paf). A spinner stopped stays visible (1.7 test: Engram's went on
// spinning in the notifications), so Engram draws only between a Start and a
// Stop, and leaves the spinners it never saw started as they are. A Start
// on a spinner Engram hasn't found yet has it looked for at once, hidden
// widgets and all: the one after the boot warning came and went between the
// scans that only look at what's showing.
//
// A spinner SceShell starts is found by climbing from it to its root (Paf
// keeps each widget's parent): the one after the boot warning and the "Please
// wait..." dialog's (deleting an app) are in no plugin's pages (1.7 test:
// both never found). One under a page is followed as the scans' are; one
// that isn't is followed only while it runs, from its root down, and let go
// at its Stop.
//
// Whether one's running is read from it (1.7 tests, the hooks' logs): the
// word at 0x27C is 1 after Start and 3 after Stop. LiveArea's spinners are
// started with no call through SceShell's imports, so the hooks never see
// them; this does.
//
// Roots in no plugin's pages, found by the climbs (the boot spinner's and
// the "Please wait..." dialog's, 0A313F2B), are only logged: the dialog's
// is made again each time (1.7 test), so a root kept may be gone. The
// plugins SceShell finds and loads are learnt instead (see learn_plugin), so
// their pages are scanned.
//
// A spinner is never touched after it may have gone: each frame its page is
// looked up again in its plugin's draw order and the path of child indexes
// from the page down to it walked again. If anything's changed, Engram lets
// it go (its planes went with it, or stay as its children, clear, and are
// found again by id on the next scan).

#include <limits> // paf/std/vector uses it without including it

#define private public
#define protected public
#include <paf.h>
#undef private
#undef protected

#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <taihen.h>

#include "effects.h" // fsin, fcos
#include "engram.h"

// taiHEN's TAI_CONTINUE doesn't compile as C++ (shell.cpp's).
#define TAI_NEXT(this_func, hook, ...)                                                                        \
	({                                                                                                        \
		struct _tai_hook_user *cur = (struct _tai_hook_user *)(hook), *next;                                  \
		next = (struct _tai_hook_user *)cur->next;                                                            \
		(next == NULL) ? ((__typeof__(&this_func))cur->old)(__VA_ARGS__)                                      \
		               : ((__typeof__(&this_func))next->func)(__VA_ARGS__);                                   \
	})

using namespace paf;

extern "C" void ld_busy_dtor(void) asm("_ZN3paf2ui13BusyIndicatorD1Ev");
extern "C" void *ld_surface_ctor(void *self, graph::SurfacePool *pool, int width, int height, int mode, int order,
                                 int num_page, int num_level, bool unk)
	asm("_ZN3paf5graph7SurfaceC1EPNS0_11SurfacePoolEii9ImageMode10ImageOrderiib");
extern "C" int ld_surface_copy(void *self, int page, const void *src, int order, int line_bytes, int level)
	asm("_ZN3paf5graph7Surface4CopyEiPKv10ImageOrderii");
extern "C" int ld_surface_add_ref(void *self) asm("_ZN3paf5graph7Surface6AddRefEv");
extern "C" int ld_surface_release(graph::Surface *self) asm("_ZN3paf5graph7Surface7ReleaseEv");
extern "C" graph::SurfacePool *ld_default_pool(void) asm("_ZN3paf5gutil21GetDefaultSurfacePoolEv");
extern "C" void *ld_new(unsigned size) asm("_Znwj");
struct LdSurfaceRef {
	graph::Surface *ptr;
};
extern "C" int ld_plane_set_texture(ui::Widget *self, const LdSurfaceRef *surf, int obj, unsigned index)
	asm("_ZN3paf2ui5Plane10SetTextureERKNS_13intrusive_ptrINS_5graph7SurfaceEEEij");

// Who makes Engram's planes, with a plain plane style of its own (the .rco
// dumps): the spinner's own plugin if it's here, or the first one loaded.
// The lock screen's plugin isn't loaded yet after the boot warning.
static const struct {
	const char *plugin;
	uint32_t style;
} MAKERS[] = {
	{"topmenu_plugin", 0x03C69492},      // white, no texture
	{"power_manage_plugin", 0xE5AFF5EA}, // white at 24% (music.cpp's STYLE_LINE)
	{"livearea_plugin", 0xA5B06F48},
	{"indicator_plugin", 0x750F184A},
	{"store_browser_plugin", 0x14D5B36A}, // the PlayStation Store's (its .rco)
	// The other system apps' own: a white style_plane each, from their .rco
	// files in vs0:app (plain where there's one, else one whose plane object
	// only scales or has a texture, which Engram's own replaces).
	{"system_settings_main", 0x526C4B0E},  // Settings
	{"musicbrowser_plugin", 0x1F408AD0},   // Music
	{"videobrowser_plugin", 0x2D64872D},   // Videos
	{"videoplayer_plugin", 0xD03FE56B},
	{"photocam_plugin", 0x20EB3C26},       // Photos
	{"webbrowser_plugin", 0xA39B3558},     // Internet Browser
	{"friend_plugin", 0x30FF3FEE},         // Friends
	{"psn_mail_plugin", 0x2CAE0566},       // Messages
	{"host_select_plugin", 0x30FF3FEE},    // Content Manager
	{"resource", 0x14D5B36A},
	{"account_bind_plugin", 0x142AD597},
	{"email_settings_plugin", 0x5AF090A9}, // Email
	{"email_edit_preview_plugin", 0xF4944695},
	{"email_plugin", 0x9FED720E},
	{"calendar_plugin", 0xF4307F7A},       // Calendar
	{"second_screen", 0x88A5658E},         // PS4 Link
	{"remoteplay_plugin", 0x4792275C},     // PS3 Remote Play
	{"kids_app_plugin", 0x2EA11B0E},       // Parental Controls
	// Trophy Collection's .rco files have no style_plane: no style at all
	// (hash 0), which Plugin::CreateWidget takes as Paf's default plane style
	// from its common resource, as for an .rco's planes with no style (ScePaf
	// 3.65 at 0xE0263638: a style hash that isn't found fails, 0 doesn't).
	{"trophy_plugin", 0},
	{"trophy_local_plugin", 0},
	{"trophy_network_plugin", 0},
};
#define MAKER_COUNT (int)(sizeof(MAKERS) / sizeof(MAKERS[0]))
#define ID_DOT 0x45474E00                  // Engram's planes: ID_DOT + 0..DOTS-1
#define DOTS 9
#define SPINS 12
#define PATH_DEPTH 24
#define SCAN_EVERY 4      // frames between looks for new spinners
#define SCAN_WIDGETS 5000 // widgets visited in one look at most
#define RECLEAR_EVERY 30  // frames between making a spinner's own balls clear again
#define PI 3.14159265f
#define TWO_PI 6.28318531f

// SceShell's plugins with pages, the font probe's list (shell.cpp).
static const char *const PLUGINS[] = {
	"topmenu_plugin", "livearea_plugin", "impose_plugin", "indicator_plugin", "power_manage_plugin",
	"coldboot_plugin", "theme_plugin", "applauncher_plugin", "game_plugin", "ime_plugin", "impose_net_plugin",
	"download_plugin", "location_plugin", "mail_resident_plugin", "musiccore_plugin", "telephony_plugin",
	"sysupchk_plugin", "patch_chk_plugin", "photoimport_dialog_plugin", "auth_reset_plugin",
	"dbrecovery_plugin", "gamecard_installer_plugin", "idu_update_plugin", "import_savedata_plugin",
	"online_storage_plugin", "tel_initial_check_plugin",
};
#define PLUGIN_COUNT (int)(sizeof(PLUGINS) / sizeof(PLUGINS[0]))

static bool looks_like_object(const void *ptr);

// The walks' state (see walk).
static uint16_t walk_path[PATH_DEPTH];
static ui::Widget *walk_anc[PATH_DEPTH + 1]; // a climb's widgets, root first
static int visited, visit_limit;
static ui::Widget *walk_target; // a hunt: the spinner looked for, hidden or not
static bool walk_found;

// In another system app (the Store, Music, Settings...): the plugins are the
// ones the app loads, learnt as it loads them.
static bool app_mode;
#define APP_PLUGINS 24
static char app_names[APP_PLUGINS][40];
static int app_name_count;

static const char *plugin_name(int p) {
	if (app_mode)
		return app_names[p];
	return p < PLUGIN_COUNT ? PLUGINS[p] : app_names[p - PLUGIN_COUNT];
}
static int plugin_total(void) {
	return app_mode ? app_name_count : PLUGIN_COUNT + app_name_count;
}

// A plugin's name, the first time it's seen: SceShell's beyond PLUGINS (the
// dialogs' pages, maybe), or an app's.
static bool learn_plugin(const char *name) {
	if (!looks_like_object(name) || !name[0])
		return false;
	if (!app_mode)
		for (int i = 0; i < PLUGIN_COUNT; i++)
			if (str_eq(PLUGINS[i], name))
				return false;
	for (int i = 0; i < app_name_count; i++)
		if (str_eq(app_names[i], name))
			return false;
	if (app_name_count >= APP_PLUGINS)
		return false;
	sceClibStrncpy(app_names[app_name_count], name, sizeof(app_names[0]) - 1);
	app_name_count++;
	log_line("loading: learnt plugin %s\n", name);
	return true;
}

// The spinners in the dumps, for when BusyIndicator's destructor can't be
// had to know one by.
static const uint32_t KNOWN_IDS[] = {0xAE8FA25B, 0x989C52E1, 0x2D08677D, 0x814605C6};
#define TOPMENU_BUSY 0xAE8FA25B
static const float TOPMENU_BLUE[3] = {0.66f, 0.9f, 1.0f}; // its style's colour

struct Spin {
	ui::Widget *busy;
	ui::Scene *scene;
	short plugin;
	short depth;
	uint16_t path[PATH_DEPTH];
	ui::Widget *dot[DOTS];
	int fx;
	float t;       // seconds of animation so far
	uint32_t orig; // its own colour (RGBA), given back when Engram lets go
	float rgb[3];  // Engram's animation's colour
	bool seen;     // found again by the last scan
	bool cleared;  // its own balls made clear (kept so through its fade out after a Stop)
	bool shown;    // Engram's planes drawn
	bool stopping; // stopped: Engram's fading out, as the system's own does
	bool was_running;
	float fade;    // seconds left while stopping: a hold, then the fade
	float idle;    // seconds stopped and done fading (one in no plugin's pages is let go after a while)
	uint32_t last_state;
	uint8_t reclimbs; // times found again by climbing from it, after a move
	bool free_born; // first found in no plugin's pages (the boot screen's, a dialog's)
	// Its parents: anc[0] is its root (a page, or one in no plugin's pages),
	// anc[depth] itself, with each one's vtable when found.
	ui::Widget *anc[PATH_DEPTH + 1];
	const void *vt[PATH_DEPTH + 1];
	ui::Widget *root_parent;
	uint32_t root_id;
	const void *dot_vt;
};

// Which spinners SceShell has started and not stopped, by address, from the
// hooks. Unknown, with the hooks in: not running.
#define RUNS 32
static struct {
	ui::Widget *w;
	bool running;
	unsigned started; // the frame it started at, for the log
} runs[RUNS];
static int run_next;
static SceUID start_hook = -1, stop_hook = -1;
static tai_hook_ref_t start_ref, stop_ref;
// Spinners started that no scan has found yet: looked for, hidden ones too.
#define HUNTS 8
#define HUNT_FRAMES 120
#define HUNT_WIDGETS 20000
static struct {
	ui::Widget *w;
	int frames_left;
} hunts[HUNTS];
static bool loading_on; // the switch, as the last frame saw it
static Spin spins[SPINS];
static int spin_count;
static uint32_t busy_fn;       // BusyIndicator's destructor, as a vtable holds it
static const uint32_t *busy_vt; // a BusyIndicator's vtable, once one's seen
static graph::Surface *dot_tex, *ring_tex, *square_tex;
static bool tex_failed;
static unsigned frames;
static uint64_t last_at;
static uint32_t rng = 0x2545F491u;
static int logs;
#define LOG_LIMIT 60

static bool looks_like_object(const void *ptr) {
	uintptr_t value = (uintptr_t)ptr;
	return value >= 0x80000000 && value < 0xF0000000 && (value & 3) == 0;
}

static uint32_t id_of(ui::Widget *w) {
	return w->GetName().GetIDHash();
}

static float *size_of(ui::Widget *w) {
	return (float *)&w->m_size;
}

// An import stub once resolved: movw r12, lo / movt r12, hi / bx r12.
static uint32_t stub_target(const void *stub) {
	const uint32_t *w = (const uint32_t *)((uintptr_t)stub & ~(uintptr_t)1);
	if ((w[0] & 0x0FF00000) != 0x03000000 || (w[1] & 0x0FF00000) != 0x03400000)
		return 0;
	uint32_t lo = ((w[0] >> 4) & 0xF000) | (w[0] & 0xFFF), hi = ((w[1] >> 4) & 0xF000) | (w[1] & 0xFFF);
	return (hi << 16) | lo;
}

static uint32_t next_random(void) {
	rng = rng * 1664525u + 1013904223u;
	return rng >> 8;
}

static inline float frac(float x) {
	return x - (float)(int)x; // x >= 0 here
}
static inline float smooth(float x) {
	return x * x * (3.0f - 2.0f * x);
}
static inline float absf(float x) {
	return x < 0 ? -x : x;
}

// ---- textures, made once and kept ----

static graph::Surface *pixels_texture(const uint8_t *rgba, int w, int h) {
	graph::SurfacePool *pool = ld_default_pool();
	if (!looks_like_object(pool))
		return NULL;
	void *mem = ld_new(0x400); // more than a Surface needs (music.cpp)
	if (!looks_like_object(mem))
		return NULL;
	sceClibMemset(mem, 0, 0x400);
	ld_surface_ctor(mem, pool, w, h, ImageMode_RGBA8888, ImageOrder_Linear, 1, 1, false);
	ld_surface_add_ref(mem);
	if (ld_surface_copy(mem, 0, rgba, ImageOrder_Linear, w * 4, 0) < 0) {
		ld_surface_release((graph::Surface *)mem);
		return NULL;
	}
	return (graph::Surface *)mem;
}

// White pixels, their alpha from cover(x, y) sampled 4 x 4 for smooth edges.
static uint8_t shape_px[64 * 64 * 4]; // shared: one each was 48 KB in SceShell
template <typename F> static graph::Surface *shape_texture(int size, F cover) {
	uint8_t *px = shape_px;
	for (int y = 0; y < size; y++)
		for (int x = 0; x < size; x++) {
			float a = 0;
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 4; i++)
					a += cover(x + (i + 0.5f) / 4 - size / 2.0f, y + (j + 0.5f) / 4 - size / 2.0f);
			a /= 16.0f;
			uint8_t *o = px + (y * size + x) * 4;
			o[0] = o[1] = o[2] = 0xFF;
			o[3] = (uint8_t)(255.0f * (a > 1 ? 1 : a));
		}
	return pixels_texture(px, size, size);
}

static bool make_textures(void) {
	if (dot_tex && ring_tex && square_tex)
		return true;
	if (tex_failed)
		return false;
	// A ball with a soft glow round it.
	if (!dot_tex)
		dot_tex = shape_texture(32, [](float x, float y) {
			float d2 = x * x + y * y;
			if (d2 <= 10.0f * 10.0f)
				return 1.0f;
			if (d2 >= 16.0f * 16.0f)
				return 0.0f;
			float t = 1.0f - (d2 - 100.0f) / (256.0f - 100.0f); // no libm: by the square
			return 0.45f * t * t;
		});
	// A thin ring, soft at both edges.
	if (!ring_tex)
		ring_tex = shape_texture(64, [](float x, float y) {
			float d2 = x * x + y * y;
			const float in = 26.0f * 26.0f, out = 30.0f * 30.0f, soft = 70.0f;
			if (d2 < in - soft || d2 > out + soft)
				return 0.0f;
			if (d2 < in)
				return (d2 - (in - soft)) / soft;
			if (d2 > out)
				return 1.0f - (d2 - out) / soft;
			return 1.0f;
		});
	// A square with rounded corners.
	if (!square_tex)
		square_tex = shape_texture(32, [](float x, float y) {
			float ax = absf(x), ay = absf(y);
			const float half = 15.0f, r = 5.0f;
			if (ax > half || ay > half)
				return 0.0f;
			if (ax > half - r && ay > half - r) {
				float dx = ax - (half - r), dy = ay - (half - r);
				return dx * dx + dy * dy <= r * r ? 1.0f : 0.0f;
			}
			return 1.0f;
		});
	if (!dot_tex || !ring_tex || !square_tex) {
		tex_failed = true;
		log_line("loading: couldn't make the textures (%p %p %p)\n", dot_tex, ring_tex, square_tex);
		return false;
	}
	return true;
}

// ---- the effects ----

static const int FX_DOTS[LOAD_FX_COUNT] = {3, 8, 3, 4, 4, 4, 1, 9};

static graph::Surface *fx_texture(int fx, int i) {
	switch (fx) {
	case LOAD_RIPPLE:
		return i < 3 ? ring_tex : dot_tex;
	case LOAD_EQUALIZER:
	case LOAD_FLIP:
	case LOAD_GRID:
		return square_tex;
	default:
		return dot_tex;
	}
}

struct Piece {
	float x, y, w, h, a, rx, ry, rz;
};

static void fx_pieces(int fx, float t, float r, Piece *p) {
	for (int i = 0; i < DOTS; i++)
		p[i] = Piece{0, 0, 0, 0, 0, 0, 0, 0};
	switch (fx) {
	case LOAD_ORBIT: // three balls chasing round, speeding up and slowing down
		for (int i = 0; i < 3; i++) {
			float ang = TWO_PI * smooth(frac(t * 0.75f + 10.0f - i * 0.1f));
			float s = r * (0.44f - i * 0.08f);
			p[i] = Piece{0.62f * r * fsin(ang), 0.62f * r * fcos(ang), s, s, 1.0f - i * 0.2f, 0, 0, 0};
		}
		break;
	case LOAD_COMET: { // a ball and its tail
		float head = t * TWO_PI * 0.8f;
		for (int i = 0; i < 8; i++) {
			float ang = head - i * 0.3f, k = 1.0f - i / 8.0f;
			float s = r * 0.44f * (1.0f - i * 0.09f);
			p[i] = Piece{0.62f * r * fsin(ang), 0.62f * r * fcos(ang), s, s, k * k, 0, 0, 0};
		}
		break;
	}
	case LOAD_BOUNCE: // three balls hopping in turn, squashed as they land
		for (int i = 0; i < 3; i++) {
			float up = fsin(t * TWO_PI * 0.9f - i * 0.9f);
			float hop = up > 0 ? up : 0;
			float s = r * 0.42f, sx = s, sy = s;
			if (up < -0.6f) {
				sx = s * 1.15f;
				sy = s * 0.85f;
			}
			p[i] = Piece{(i - 1) * 0.66f * r, -0.3f * r + 0.75f * r * hop - (s - sy) / 2, sx, sy, 1.0f, 0, 0, 0};
		}
		break;
	case LOAD_RIPPLE: // rings spreading out, and a core that beats with them
		for (int i = 0; i < 3; i++) {
			float k = frac(t * 0.55f + i / 3.0f);
			float s = r * 2.0f * (0.15f + 0.85f * k);
			p[i] = Piece{0, 0, s, s, (1.0f - k) * (1.0f - k), 0, 0, 0};
		}
		{
			float beat = 0.5f + 0.5f * fcos(t * TWO_PI * 1.65f);
			float s = r * (0.38f + 0.1f * beat);
			p[3] = Piece{0, 0, s, s, 0.75f + 0.25f * beat, 0, 0, 0};
		}
		break;
	case LOAD_ATOM: // three balls on crossed orbits round a core
		for (int i = 0; i < 3; i++) {
			float th = t * TWO_PI * 0.9f + i * 2.1f, ph = i * PI / 3.0f;
			float lx = 0.8f * r * fcos(th), ly = 0.3f * r * fsin(th);
			float front = fsin(th); // nearer the eye going one way round
			float s = r * 0.26f * (1.0f + 0.25f * front);
			p[i] = Piece{lx * fcos(ph) - ly * fsin(ph), lx * fsin(ph) + ly * fcos(ph), s, s, 0.7f + 0.3f * front, 0, 0, 0};
		}
		{
			float s = r * (0.36f + 0.04f * fsin(t * TWO_PI * 1.3f));
			p[3] = Piece{0, 0, s, s, 1.0f, 0, 0, 0};
		}
		break;
	case LOAD_EQUALIZER: // bars rising from a baseline
		for (int i = 0; i < 4; i++) {
			float k = absf(fsin(t * PI * 1.25f + i * 0.85f)) * (0.75f + 0.25f * fsin(t * TWO_PI * 0.4f + i * 2.0f));
			float h = r * (0.3f + 1.25f * k);
			p[i] = Piece{(i - 1.5f) * 0.44f * r, -0.8f * r + h / 2, r * 0.3f, h, 1.0f, 0, 0, 0};
		}
		break;
	case LOAD_FLIP: { // a square flipping over, one way then the other
		float step = t / 0.65f;
		int n = (int)step;
		float ang = PI * smooth(frac(step));
		// Paf doesn't draw a plane's back: past edge-on, the same square seen
		// from the front, a half turn back (1.7 test: it vanished every flip).
		if (ang > PI / 2)
			ang -= PI;
		float s = r * 1.05f;
		p[0] = Piece{0, 0, s, s, 1.0f, (n & 1) ? 0.0f : ang, (n & 1) ? ang : 0.0f, 0};
		break;
	}
	case LOAD_GRID: // a wave of squares from corner to corner
		for (int i = 0; i < 9; i++) {
			int col = i % 3, row = i / 3;
			float k = 0.5f + 0.5f * fcos(t * TWO_PI * 0.8f - (row + col) * 0.65f);
			float s = r * 0.5f * (0.3f + 0.7f * k);
			p[i] = Piece{(col - 1) * 0.58f * r, (1 - row) * 0.58f * r, s, s, 0.35f + 0.65f * k, 0, 0, 0};
		}
		break;
	}
}

// ---- finding the spinners ----

static bool is_busy(ui::Widget *w) {
	const uint32_t *vt = *(const uint32_t *const *)w;
	if (!looks_like_object(vt))
		return false;
	if (vt == busy_vt)
		return true;
	if (busy_fn)
		for (int i = 0; i < 4; i++)
			if ((vt[i] | 1u) == (busy_fn | 1u)) {
				if (!busy_vt && logs < LOG_LIMIT) {
					logs++;
					log_line("loading: BusyIndicator's vtable %p (destructor in slot %d)\n", vt, i);
				}
				busy_vt = vt;
				return true;
			}
	uint32_t id = id_of(w);
	for (unsigned k = 0; k < sizeof(KNOWN_IDS) / sizeof(KNOWN_IDS[0]); k++)
		if (id == KNOWN_IDS[k]) {
			if (!busy_vt && logs < LOG_LIMIT) {
				logs++;
				log_line("loading: BusyIndicator's vtable %p, from %08X\n", vt, (unsigned)id);
			}
			busy_vt = vt;
			return true;
		}
	return false;
}

static ui::Scene *const *plugin_pages(int plugin, uint32_t *count) {
	Plugin *p = Plugin::Find(plugin_name(plugin));
	if (!looks_like_object(p))
		return NULL;
	const uint32_t *words = (const uint32_t *)&p->draw_order;
	DrawOrderElement *pages = (DrawOrderElement *)words[0];
	uint32_t n = words[1];
	if (n == 0 || n > 64 || !looks_like_object(pages))
		return NULL;
	*count = n;
	return (ui::Scene *const *)pages; // DrawOrderElement's first word is its page
}

static ui::Scene *page_at(ui::Scene *const *pages, uint32_t i) {
	return ((DrawOrderElement *)pages)[i].page;
}

// Is the spinner still where it was found? Never touches anything that may have gone.
static int run_state(ui::Widget *w);
static void walk(ui::Widget *w, int depth, ui::Scene *scene, int plugin, const int *fx);
static bool refind(Spin *s);
static bool refind_anywhere(Spin *s);

static const char *gone_why; // for the log

// It and each of its parents up to its root still as found: by plain reads
// of their parent fields and first words, never a walk down a child list,
// so nothing of a widget that's gone is followed. A freed widget's first
// word is the heap's, not its vtable. Engram's first plane is checked too,
// as it's what's drawn on.
static bool chain_ok(Spin *s) {
	if (s->dot[0] && *(const void *const *)s->dot[0] != s->dot_vt)
		return false;
	ui::Widget *w = s->busy;
	for (int k = s->depth; k >= 0; k--) {
		if (!looks_like_object(w) || w != s->anc[k] || *(const void *const *)w != s->vt[k])
			return false;
		ui::Widget *up = w->m_parent;
		if (k == 0)
			return up == s->root_parent && id_of(w) == s->root_id;
		w = up;
	}
	return false;
}

// Not where it was in its plugin's pages, but still hung from the same
// parents (the Store's first "Please wait" box, 1.7 test: its page left the
// draw order while it went on showing): followed from its root from now on.
static bool reclimb(Spin *s);
static bool keep_by_chain(Spin *s) {
	if (!chain_ok(s))
		return reclimb(s);
	if (logs < LOG_LIMIT) {
		logs++;
		log_line("loading: %p kept by its parents under %08X (%s)\n", s->busy, (unsigned)s->root_id, gone_why);
	}
	s->plugin = -1;
	s->scene = NULL;
	return true;
}

static bool alive(Spin *s) {
	gone_why = "gone or moved";
	if (s->plugin < 0) {
		// In no plugin's pages (the boot spinner's root, the dialogs'): while
		// its parents are as they were. Its root is made again for each
		// dialog, and when that one goes, so does the chain.
		if (chain_ok(s) || reclimb(s))
			return true;
		gone_why = "its root's gone";
		return false;
	}
	uint32_t count = 0;
	ui::Scene *const *pages = plugin_pages(s->plugin, &count);
	bool found = false;
	for (uint32_t i = 0; pages && i < count && !found; i++)
		found = page_at(pages, i) == s->scene;
	if (!found) {
		gone_why = pages ? "its page isn't drawn" : "its plugin's gone";
		return refind_anywhere(s) || keep_by_chain(s);
	}
	ui::Widget *w = s->scene;
	for (int k = 0; k < s->depth; k++) {
		int n = w->GetChildrenNum();
		if (n < 0 || s->path[k] >= n)
			return refind(s) || keep_by_chain(s);
		w = w->GetChild(s->path[k]);
		if (!looks_like_object(w))
			return refind(s) || keep_by_chain(s);
	}
	return w == s->busy || refind(s) || keep_by_chain(s);
}

// Moved within its page (its list filled in, say): looked for again there,
// its page being one its plugin still draws. note() takes its new path.
static bool refind(Spin *s) {
	int saved_visited = visited, saved_limit = visit_limit;
	ui::Widget *saved_target = walk_target;
	bool saved_found = walk_found;
	visited = 0;
	visit_limit = 3000;
	walk_target = s->busy;
	walk_found = false;
	walk(s->scene, 0, s->scene, s->plugin, NULL);
	bool found = walk_found;
	if (!found)
		gone_why = "not in its page";
	visited = saved_visited;
	visit_limit = saved_limit;
	walk_target = saved_target;
	walk_found = saved_found;
	return found;
}

// Its page gone from its plugin's draw order (LiveArea's, 1.7 test, let go
// at once): looked for in every page drawn, hidden widgets and all. A
// spinner that went isn't found, and so isn't touched.
static bool scan(const int *fx, ui::Widget *target);
static bool refind_anywhere(Spin *s) {
	int saved_visited = visited, saved_limit = visit_limit;
	ui::Widget *saved_target = walk_target;
	bool saved_found = walk_found;
	bool found = scan(NULL, s->busy);
	visited = saved_visited;
	visit_limit = saved_limit;
	walk_target = saved_target;
	walk_found = saved_found;
	if (found && logs < LOG_LIMIT) {
		logs++;
		log_line("loading: %p found again in %s's page %08X\n", s->busy, s->plugin < 0 ? "no plugin" : plugin_name(s->plugin),
		         s->scene ? (unsigned)id_of(s->scene) : 0u);
	}
	return found;
}

// Spinners let go of lately, so one found again goes on as it was.
#define RECENT 8
static struct {
	ui::Widget *w;
	int fx;
	float t;
} recent[RECENT];
static int recent_next;

static void remember(Spin *s) {
	recent[recent_next].w = s->busy;
	recent[recent_next].fx = s->fx;
	recent[recent_next].t = s->t;
	recent_next = (recent_next + 1) % RECENT;
}

static void choose_fx(Spin *s, const int *fx) {
	int on[LOAD_FX_COUNT], n = 0;
	for (int i = 0; i < LOAD_FX_COUNT; i++)
		if (fx[i])
			on[n++] = i;
	s->fx = n ? on[next_random() % n] : LOAD_ORBIT;
	for (int i = 0; i < RECENT; i++)
		if (recent[i].w == s->busy && (n == 0 || fx[recent[i].fx])) {
			s->fx = recent[i].fx;
			s->t = recent[i].t;
			recent[i].w = NULL;
			break;
		}
	for (int i = 0; i < DOTS; i++) {
		ui::Widget *d = s->dot[i];
		if (!d)
			continue;
		if (i < FX_DOTS[s->fx]) {
			LdSurfaceRef ref = {fx_texture(s->fx, i)};
			ld_plane_set_texture(d, &ref, 0, 0);
		}
		d->SetColor(math::v4(s->rgb[0], s->rgb[1], s->rgb[2], 0.0f));
	}
}

// Its own colour, clear: its balls aren't drawn, Engram's planes are.
static void clear_native(Spin *s) {
	uint32_t o = s->orig;
	s->busy->SetColor(
		math::v4((float)(o >> 24) / 255.0f, (float)((o >> 16) & 0xFF) / 255.0f, (float)((o >> 8) & 0xFF) / 255.0f, 0.0f));
}

static uint32_t busy_state(ui::Widget *w);

// Roots that are in no plugin's pages, from the climbs.
#define ROOTS 4
static struct {
	ui::Widget *w;
	const uint32_t *vt;
	uint32_t id;
} roots[ROOTS];
static int root_count;

static void add_root(ui::Widget *w) {
	for (int i = 0; i < root_count; i++)
		if (roots[i].w == w)
			return;
	if (root_count >= ROOTS)
		return;
	roots[root_count].w = w;
	roots[root_count].vt = *(const uint32_t *const *)w;
	roots[root_count].id = id_of(w);
	root_count++;
	log_line("loading: root %08X (%p) is in no plugin's pages\n", (unsigned)id_of(w), w);
}


// The walk's or climb's widgets, root first, down to it at depth.
static void take_chain(Spin *s, int depth) {
	sceClibMemcpy(s->anc, walk_anc, sizeof(walk_anc));
	for (int k = 0; k <= depth; k++)
		s->vt[k] = *(const void *const *)walk_anc[k];
	s->root_parent = walk_anc[0]->m_parent;
	s->root_id = id_of(walk_anc[0]);
}

static void note(ui::Widget *busy, ui::Scene *scene, int plugin, int depth, const int *fx) {
	bool from_env = plugin == -2; // env_scan's: never moves one already followed
	if (from_env)
		plugin = -1;
	for (int i = 0; i < spin_count; i++)
		if (spins[i].busy == busy) {
			Spin *t = &spins[i];
			if (from_env) {
				t->seen = true;
				return;
			}
			if (t->plugin != plugin && logs < LOG_LIMIT) {
				logs++;
				log_line("loading: %p now in %s's page %08X, depth %d\n", busy,
				         plugin < 0 ? "no plugin" : plugin_name(plugin), (unsigned)id_of(walk_anc[0]), depth);
			}
			t->seen = true;
			t->scene = scene;
			t->plugin = (short)plugin;
			t->depth = (short)depth;
			sceClibMemcpy(t->path, walk_path, sizeof(walk_path));
			take_chain(t, depth);
			return;
		}
	if (spin_count >= SPINS || !make_textures())
		return;
	Plugin *maker = NULL;
	uint32_t style = 0;
	for (int pass = 0; pass < 2 && !maker; pass++)
		for (int m = 0; m < MAKER_COUNT && !maker; m++) {
			if (pass == 0 && (plugin < 0 || !str_eq(MAKERS[m].plugin, plugin_name(plugin))))
				continue;
			Plugin *p = Plugin::Find(MAKERS[m].plugin);
			if (looks_like_object(p)) {
				maker = p;
				style = MAKERS[m].style;
			}
		}
	if (!maker) {
		if (logs < LOG_LIMIT) {
			logs++;
			log_line("loading: no plugin to make planes with for %08X\n", (unsigned)id_of(busy));
		}
		return;
	}

	Spin *s = &spins[spin_count];
	sceClibMemset(s, 0, sizeof(*s));
	s->busy = busy;
	s->scene = scene;
	s->plugin = (short)plugin;
	s->depth = (short)depth;
	sceClibMemcpy(s->path, walk_path, sizeof(walk_path));
	take_chain(s, depth);
	s->free_born = plugin < 0;
	s->seen = true;
	s->last_state = busy_state(busy);
	s->orig = busy->GetColor32();
	s->rgb[0] = (float)(s->orig >> 24) / 255.0f;
	s->rgb[1] = (float)((s->orig >> 16) & 0xFF) / 255.0f;
	s->rgb[2] = (float)((s->orig >> 8) & 0xFF) / 255.0f;
	if ((s->orig >> 8) == 0xFFFFFF && id_of(busy) == TOPMENU_BUSY) // its blue is in its style, not its colour
		sceClibMemcpy(s->rgb, TOPMENU_BLUE, sizeof(s->rgb));

	// Its planes: Engram's from before if it still has them (Engram let go
	// of it, or was off a while), or new ones.
	int n = busy->GetChildrenNum();
	for (int c = 0; c < n && c < 32; c++) {
		ui::Widget *w = busy->GetChild(c);
		if (!looks_like_object(w))
			continue;
		uint32_t id = id_of(w);
		if (id >= ID_DOT && id < ID_DOT + DOTS)
			s->dot[id - ID_DOT] = w;
	}
	if (s->dot[0])
		s->orig |= 0xFF; // Engram made it clear before: it was solid
	for (int i = 0; i < DOTS; i++) {
		if (s->dot[i])
			continue;
		struct {
			uint32_t raw[(sizeof(IDParam) + 3) / 4];
		} name, look;
		static char empty[1];
		sceClibMemset(&name, 0, sizeof(name));
		sceClibMemset(&look, 0, sizeof(look));
		IDParam *nid = (IDParam *)&name, *lid = (IDParam *)&look;
		nid->m_id.ptr = empty;
		nid->m_idhash = ID_DOT + i;
		lid->m_id.ptr = empty;
		lid->m_idhash = style;
		ui::Widget *d = maker->CreateWidget(busy, "plane", *nid, *lid);
		if (!looks_like_object(d))
			break;
		d->SetSize(math::v4(0.0f, 0.0f, 0.0f, 0.0f));
		s->dot[i] = d;
	}
	s->dot_vt = s->dot[0] ? *(const void *const *)s->dot[0] : NULL;
	spin_count++;
	choose_fx(s, fx);
	if (logs < LOG_LIMIT) {
		logs++;
		float *sz = size_of(busy);
		log_line("loading: %s's spinner %08X (%dx%d, colour %08X) in page %08X, depth %d: %s, planes from %s\n",
		         plugin < 0 ? "no plugin" : plugin_name(plugin), (unsigned)id_of(busy), (int)sz[0], (int)sz[1],
		         (unsigned)s->orig, plugin < 0 ? (unsigned)id_of(s->anc[0]) : (unsigned)id_of(scene), depth, LOAD_NAMES[s->fx], s->dot[0] ? "ok" : "none");
	}
}

static void walk(ui::Widget *w, int depth, ui::Scene *scene, int plugin, const int *fx) {
	if (visited >= visit_limit || walk_found || !looks_like_object(w))
		return;
	visited++;
	walk_anc[depth] = w;
	if (walk_target) {
		if (w == walk_target) {
			walk_found = true;
			note(w, scene, plugin, depth, fx);
			return;
		}
	} else if (!w->IsVisible()) {
		return;
	}
	if (!walk_target && is_busy(w)) {
		note(w, scene, plugin, depth, fx);
		return; // not into it: Engram's own planes are in there
	}
	if (depth >= PATH_DEPTH)
		return;
	int n = w->GetChildrenNum();
	if (n < 0 || n > 1024)
		return;
	for (int i = 0; i < n; i++) {
		walk_path[depth] = (uint16_t)i;
		walk(w->GetChild(i), depth + 1, scene, plugin, fx);
	}
}

// target NULL: every spinner showing; or that one spinner, wherever it is.
static bool scan(const int *fx, ui::Widget *target) {
	visited = 0;
	visit_limit = target ? HUNT_WIDGETS : SCAN_WIDGETS;
	walk_target = target;
	walk_found = false;
	for (int p = 0; p < plugin_total() && visited < visit_limit && !walk_found; p++) {
		uint32_t count = 0;
		ui::Scene *const *pages = plugin_pages(p, &count);
		if (!pages)
			continue;
		for (uint32_t i = 0; i < count; i++) {
			ui::Scene *scene = page_at(pages, i);
			if (looks_like_object(scene))
				walk(scene, 0, scene, p, fx);
		}
	}
	walk_target = NULL;
	return walk_found;
}

// Every scene Paf has on screen, by its Environment's entries (1.7 test: the
// Store's network check dialog, Paf's common dialog, is in no plugin Engram
// knows, and its spinner's started with no call through the app's imports).
// Scenes that are pages of known plugins are left to scan(). What's on
// screen now is there, so walking it is safe.
#define ENV_ENTRIES 32
#define ENV_WIDGETS 4000
static int env_logs;
static ui::Widget *env_logged[24]; // roots logged once each

static void env_scan(const int *fx) {
	Framework *fw = Framework::Instance();
	if (!looks_like_object(fw))
		return;
	ui::Environment *env = fw->GetEnvironmentInstance();
	if (!looks_like_object(env))
		return;
	ui::Widget *known[64];
	int known_n = 0;
	for (int p = 0; p < plugin_total(); p++) {
		uint32_t count = 0;
		ui::Scene *const *pages = plugin_pages(p, &count);
		for (uint32_t i = 0; pages && i < count && known_n < 64; i++)
			known[known_n++] = page_at(pages, i);
	}
	visited = 0;
	visit_limit = ENV_WIDGETS;
	walk_target = NULL;
	walk_found = false;
	for (int e = 0; e < ENV_ENTRIES && visited < visit_limit; e++) {
		int n = env->GetSceneNum(e);
		if (n <= 0 || n > 64)
			continue;
		list<ui::Widget *>::iterator it, end;
		if (env->GetSceneTop(e, it) < 0 || env->GetSceneEnd(e, end) < 0)
			continue;
		for (int k = 0; k < n && it != end; k++, ++it) {
			ui::Widget *root = *it;
			if (!looks_like_object(root))
				break;
			bool skip = false;
			for (int j = 0; j < known_n && !skip; j++)
				skip = known[j] == root;
			bool logged = false;
			for (int j = 0; j < env_logs && !logged; j++)
				logged = env_logged[j] == root;
			if (env_logs < 24 && !skip && !logged) {
				env_logged[env_logs++] = root;
				log_line("loading: on screen, entry %d: %08X (%p), in no known plugin's pages\n", e, (unsigned)id_of(root),
				         root);
			}
			if (!skip)
				walk(root, 0, NULL, -2, fx);
		}
	}
}

void *loading_scene_on_screen(uint32_t id) {
	Framework *fw = Framework::Instance();
	if (!looks_like_object(fw))
		return NULL;
	ui::Environment *env = fw->GetEnvironmentInstance();
	if (!looks_like_object(env))
		return NULL;
	for (int e = 0; e < ENV_ENTRIES; e++) {
		int n = env->GetSceneNum(e);
		if (n <= 0 || n > 64)
			continue;
		list<ui::Widget *>::iterator it, end;
		if (env->GetSceneTop(e, it) < 0 || env->GetSceneEnd(e, end) < 0)
			continue;
		for (int k = 0; k < n && it != end; k++, ++it) {
			ui::Widget *root = *it;
			if (!looks_like_object(root))
				break;
			if (id_of(root) == id)
				return root;
		}
	}
	return NULL;
}

// ---- each frame ----

static void draw(Spin *s, float r, float k) {
	Piece p[DOTS];
	fx_pieces(s->fx, s->t, r, p);
	int n = FX_DOTS[s->fx];
	for (int i = 0; i < n; i++) {
		ui::Widget *d = s->dot[i];
		if (!d)
			continue;
		d->SetPos(math::v4(p[i].x, p[i].y, 0.0f, 0.0f));
		d->SetSize(math::v4(p[i].w, p[i].h, 0.0f, 0.0f));
		d->SetRot(math::v4(p[i].rx, p[i].ry, p[i].rz, 0.0f));
		d->SetColor(math::v4(s->rgb[0], s->rgb[1], s->rgb[2], p[i].a * k));
	}
}

static void hide_dots(Spin *s) {
	for (int i = 0; i < DOTS; i++)
		if (s->dot[i])
			s->dot[i]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
	s->shown = false;
}

static void let_go(Spin *s) {
	hide_dots(s);
	if (!s->cleared)
		return;
	uint32_t o = s->orig;
	s->busy->SetColor(math::v4((float)(o >> 24) / 255.0f, (float)((o >> 16) & 0xFF) / 255.0f,
	                           (float)((o >> 8) & 0xFF) / 255.0f, (float)(o & 0xFF) / 255.0f));
	s->cleared = false;
}

// ---- each spinner, each frame ----

static bool running(Spin *s);
// After a Stop the system's own balls go on showing about a second (1.7
// test: the original showed the last second before the lock screen), so
// Engram's do too, then fade.
#define HOLD_S 0.8f
#define FADE_S 0.4f
// One in no plugin's pages holds until its root goes (the boot screen, a
// dialog: 1.7 test, the boot one faded before the lock screen came), or
// this long at most.
#define FREE_HOLD_S 20.0f
#define FREE_IDLE_S 10.0f // then let go, stopped and done, so no root's kept long
static float speed_mul = 1.0f;

static float hold_of(Spin *s) {
	return (s->free_born ? FREE_HOLD_S : HOLD_S) + FADE_S;
}

static int state_logs;

static void step(Spin *s, float dt) {
	uint32_t state = busy_state(s->busy);
	if (state != s->last_state && state_logs < 30) {
		state_logs++;
		log_line("loading: %p state %u to %u (%s, shown %d, visible %d)\n", s->busy, (unsigned)s->last_state,
		         (unsigned)state, s->plugin < 0 ? "no plugin" : plugin_name(s->plugin), (int)s->shown,
		         (int)s->busy->IsVisible());
	}
	s->last_state = state;
	bool run = state == 1 || state == 2;
	if (run) {
		s->stopping = false;
		s->fade = hold_of(s);
	} else if (s->was_running && (s->shown || s->free_born) && !s->stopping) {
		s->stopping = true; // stopped with no Stop through SceShell's imports (LiveArea's)
		s->fade = hold_of(s);
	}
	s->was_running = run;
	if (run || s->stopping)
		s->idle = 0.0f;
	else
		s->idle += dt;
	if ((run || s->stopping) && !s->cleared) {
		clear_native(s);
		s->cleared = true;
	} else if (s->cleared && frames % RECLEAR_EVERY == 0) {
		clear_native(s); // in case its own colour was set again
	}
	if (!run && !s->stopping) {
		if (s->shown)
			hide_dots(s); // its own balls stay clear, so nothing's left going
		return;
	}
	if (s->stopping) {
		s->fade -= dt; // seconds left
		if (s->fade <= 0.0f) {
			s->stopping = false;
			s->fade = hold_of(s);
			hide_dots(s);
			return;
		}
	}
	if (!s->busy->IsVisible()) {
		if (s->shown)
			hide_dots(s);
		return;
	}
	s->shown = true;
	s->t += dt * speed_mul;
	float *sz = size_of(s->busy);
	float r = (sz[0] < sz[1] ? sz[0] : sz[1]) / 2.0f;
	if (r < 8.0f) {
		// Made in code with no size (the one after the boot warning): by its
		// ball size, as topmenu's 72 px one has balls of 16.
		float ball = *(const float *)((const char *)s->busy + 0x2A0);
		r = ball > 1.0f && ball < 64.0f ? ball * 2.25f : 16.0f;
	}
	draw(s, r, s->stopping && s->fade < FADE_S ? s->fade / FADE_S : 1.0f);
}

static Spin *spin_of(ui::Widget *w) {
	for (int i = 0; i < spin_count; i++)
		if (spins[i].busy == w)
			return &spins[i];
	return NULL;
}

// ---- SceShell's Start and Stop ----

static int run_state(ui::Widget *w) {
	for (int i = 0; i < RUNS; i++)
		if (runs[i].w == w)
			return runs[i].running ? 1 : 0;
	return -1;
}

static void set_run(ui::Widget *w, bool running) {
	for (int i = 0; i < RUNS; i++)
		if (runs[i].w == w) {
			if (running && !runs[i].running)
				runs[i].started = frames;
			runs[i].running = running;
			return;
		}
	runs[run_next].w = w;
	runs[run_next].running = running;
	runs[run_next].started = frames;
	run_next = (run_next + 1) % RUNS;
}

static unsigned frames_since_start(ui::Widget *w) {
	for (int i = 0; i < RUNS; i++)
		if (runs[i].w == w)
			return frames - runs[i].started;
	return 0;
}

static bool hooked(void) {
	return start_hook >= 0 && stop_hook >= 0;
}

// Is it going? Without the hooks, any spinner found is taken to be.
#define BUSY_STATE 0x27C // 1 running, 3 stopped (from the hooks' logs)

static uint32_t busy_state(ui::Widget *w) {
	return *(const uint32_t *)((const char *)w + BUSY_STATE);
}

// 1 just started, 2 going (1.7 test: a frame after Start), 3 stopping, 0 done.
static bool running(Spin *s) {
	uint32_t st = busy_state(s->busy);
	return st == 1 || st == 2;
}

static bool tracked(ui::Widget *w) {
	for (int i = 0; i < spin_count; i++)
		if (spins[i].busy == w)
			return true;
	return false;
}

static int hook_logs;
#define HOOK_LOG_LIMIT 24

// What Start and Stop change in a BusyIndicator, for a later build to read
// whether one's going without the hooks.
static void log_call(const char *what, ui::Widget *w) {
	if (hook_logs >= HOOK_LOG_LIMIT || !looks_like_object(w))
		return;
	hook_logs++;
	const uint32_t *f = (const uint32_t *)((const char *)w + 0x27C);
	log_line("loading: %s %08X (%p): %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X\n", what,
	         (unsigned)id_of(w), w, (unsigned)f[0], (unsigned)f[1], (unsigned)f[2], (unsigned)f[3], (unsigned)f[4],
	         (unsigned)f[5], (unsigned)f[6], (unsigned)f[7], (unsigned)f[8], (unsigned)f[9], (unsigned)f[10]);
}

// Only notes: the frame does the drawing.
static const int *last_fx; // the Effects switches, as the last frame had them
static void climb(ui::Widget *busy, const int *fx);

// Engram's planes in it, from before: its own balls were made clear.
static void give_back_colour(ui::Widget *busy) {
	int n = busy->GetChildrenNum();
	for (int c = 0; c < n && c < 32; c++) {
		ui::Widget *w = busy->GetChild(c);
		if (looks_like_object(w) && id_of(w) == ID_DOT) {
			uint32_t o = busy->GetColor32();
			busy->SetColor(math::v4((float)(o >> 24) / 255.0f, (float)((o >> 16) & 0xFF) / 255.0f,
			                        (float)((o >> 8) & 0xFF) / 255.0f, 1.0f));
			return;
		}
	}
}

// It's being started, so it's there, on SceShell's UI thread: Engram takes
// it over at once, not at the next frame (the "Please wait..." dialog's came
// and went with no frame of Engram's between, 1.7 test).
static void busy_start_patched(ui::Widget *self) {
	TAI_NEXT(busy_start_patched, start_ref, self);
	set_run(self, true);
	log_call("Start", self);
	Spin *s = spin_of(self);
	if (s) {
		s->stopping = false;
		s->fade = hold_of(s);
		return;
	}
	if (!loading_on) {
		give_back_colour(self);
		return;
	}
	if (last_fx) {
		climb(self, last_fx);
		s = spin_of(self);
		if (s) {
			s->fade = hold_of(s);
			step(s, 0.0f);
			return;
		}
	}
	for (int i = 0; i < HUNTS; i++)
		if (hunts[i].w == self)
			return;
	for (int i = 0; i < HUNTS; i++)
		if (!hunts[i].w) {
			hunts[i].w = self;
			hunts[i].frames_left = HUNT_FRAMES;
			return;
		}
}

// It's stopping. Its own balls fade out over a second (1.7 test: the
// original showed for the last second at boot) and stay clear; Engram's
// fade out instead. One in no plugin's pages is let go once they have.
static bool first_stopped; // Fluid waits for this at boot: the Live Area's loading is done

bool loading_first_stopped(void) {
	return first_stopped;
}

static void busy_stop_patched(ui::Widget *self) {
	TAI_NEXT(busy_stop_patched, stop_ref, self);
	bool was_running = run_state(self) == 1;
	if (was_running)
		first_stopped = true;
	unsigned ran = frames_since_start(self);
	set_run(self, false);
	for (int i = 0; i < HUNTS; i++)
		if (hunts[i].w == self)
			hunts[i].w = NULL;
	if (!was_running)
		return; // a second Stop, maybe on one already gone (1.7 test): not even logged
	log_call("Stop", self);
	Spin *s = spin_of(self);
	if (logs < LOG_LIMIT) {
		logs++;
		log_line("loading: %p stopped after %u frames, %s\n", self, ran, s ? "fading Engram's out" : "not Engram's");
	}
	if (s && (s->shown || s->free_born) && !s->stopping) {
		s->stopping = true; // its own balls stay clear: Engram's hold, then fade
		s->fade = hold_of(s);
	}
}

static void hooks_in(const char *module) {
	if (start_hook < 0)
		start_hook = taiHookFunctionImport(&start_ref, module, 0x073F8C68, 0x04310E14,
		                                   (const void *)busy_start_patched);
	if (stop_hook < 0)
		stop_hook = taiHookFunctionImport(&stop_ref, module, 0x073F8C68, 0x73D27A1B,
		                                  (const void *)busy_stop_patched);
	log_line("loading: BusyIndicator Start hook 0x%08X, Stop hook 0x%08X\n", (unsigned)start_hook,
	         (unsigned)stop_hook);
}

static SceUID find_hook = -1;
static tai_hook_ref_t find_ref;
static Plugin *found_plugins[48]; // the ones already looked at, by address
static int found_count;

static Plugin *find_patched(const char *name) {
	Plugin *p = TAI_NEXT(find_patched, find_ref, name);
	if (!p)
		return p;
	for (int i = 0; i < found_count; i++)
		if (found_plugins[i] == p)
			return p;
	if (found_count < 48)
		found_plugins[found_count++] = p;
	learn_plugin(name);
	return p;
}

static void plugin_hooks_in(const char *module);

void loading_hooks_start(void) {
	hooks_in("SceShell");
	plugin_hooks_in("SceShell");
	if (find_hook < 0)
		find_hook = taiHookFunctionImport(&find_ref, "SceShell", 0x4D9A9DD0, 0x004D98CC, (const void *)find_patched);
	log_line("loading: Plugin::Find hook 0x%08X\n", (unsigned)find_hook);
}

void loading_hooks_stop(void) {
	if (find_hook >= 0)
		taiHookRelease(find_hook, find_ref);
	find_hook = -1;
	if (start_hook >= 0)
		taiHookRelease(start_hook, start_ref);
	if (stop_hook >= 0)
		taiHookRelease(stop_hook, stop_ref);
	start_hook = stop_hook = -1;
}

// From a spinner just started (so there) up to its root, then down again
// for each one's place in its parent. Under a plugin's page it's followed
// like the scans' finds; else from its root, while it runs.
static void climb(ui::Widget *busy, const int *fx) {
	ui::Widget *up[PATH_DEPTH + 2];
	int n = 0;
	ui::Widget *w = busy;
	while (looks_like_object(w) && n < PATH_DEPTH + 1) {
		up[n++] = w;
		w = w->m_parent;
	}
	if (w) {
		if (logs < LOG_LIMIT) {
			logs++;
			log_line("loading: spinner %08X is too deep to follow\n", (unsigned)id_of(busy));
		}
		return;
	}
	int depth = n - 1;
	for (int k = 0; k <= depth; k++)
		walk_anc[k] = up[depth - k];
	for (int k = 0; k < depth; k++) {
		ui::Widget *parent = walk_anc[k], *child = walk_anc[k + 1];
		int c = parent->GetChildrenNum(), idx = -1;
		for (int j = 0; j < c && j < 1024 && idx < 0; j++)
			if (parent->GetChild(j) == child)
				idx = j;
		if (idx < 0) {
			if (logs < LOG_LIMIT) {
				logs++;
				log_line("loading: spinner %08X isn't among its parent %08X's children\n", (unsigned)id_of(busy),
				         (unsigned)id_of(parent));
			}
			return;
		}
		walk_path[k] = (uint16_t)idx;
	}
	ui::Widget *root = walk_anc[0];
	for (int p = 0; p < plugin_total(); p++) {
		uint32_t count = 0;
		ui::Scene *const *pages = plugin_pages(p, &count);
		for (uint32_t i = 0; pages && i < count; i++)
			if (page_at(pages, i) == root) {
				note(busy, (ui::Scene *)root, p, depth, fx);
				return;
			}
	}
	add_root(root);
	note(busy, NULL, -1, depth, fx);
}

// Moved to other parents while it goes (the Store's first "Please wait"
// box, 1.7 test: under a root of its own, then a page, then elsewhere, with
// no Stop): found again by climbing from it. Only while it still looks like
// itself (its vtable, Engram's plane's, and its state going), and a few
// times at most.
static bool reclimb(Spin *s) {
	if (s->reclimbs >= 8 || !last_fx)
		return false;
	if (!looks_like_object(s->busy) || *(const void *const *)s->busy != s->vt[s->depth])
		return false;
	if (s->dot[0] && *(const void *const *)s->dot[0] != s->dot_vt)
		return false;
	uint32_t st = busy_state(s->busy);
	if (st != 1 && st != 2)
		return false;
	s->reclimbs++;
	climb(s->busy, last_fx); // note() takes its new place and chain
	bool ok = chain_ok(s);
	if (logs < LOG_LIMIT) {
		logs++;
		log_line("loading: %p moved: %s under %08X, depth %d\n", s->busy, ok ? "found again" : "lost", (unsigned)s->root_id,
		         (int)s->depth);
	}
	return ok;
}

static void hunt(const int *fx) {
	for (int i = 0; i < HUNTS; i++) {
		ui::Widget *w = hunts[i].w;
		if (!w)
			continue;
		if (tracked(w)) {
			hunts[i].w = NULL;
			continue;
		}
		hunts[i].w = NULL;
		if (run_state(w) != 1)
			continue; // stopped since
		climb(w, fx);
		return; // one a frame
	}
}

static const float SPEEDS[LOAD_SPEED_COUNT] = {0.65f, 1.0f, 1.5f};

// In an app, nothing's looked for until one of the plugins Engram makes its
// planes with is loaded there (looked for once a second): an app it can't draw
// in costs it no walks (1.7 test: the Videos app hung loading a video, with
// Engram walking its pages and drawing nothing).
static bool can_draw(void) {
	static bool found;
	if (!app_mode || found)
		return true;
	if (frames % 60 != 0)
		return false;
	for (int m = 0; m < MAKER_COUNT && !found; m++)
		found = looks_like_object(Plugin::Find(MAKERS[m].plugin));
	if (found)
		log_line("loading: this app has a plugin to make planes with: looking for spinners\n");
	return found;
}

void loading_frame(bool on, const int *fx, int speed) {
	frames++;
	uint64_t now = sceKernelGetProcessTimeWide();
	float dt = last_at ? (float)(now - last_at) / 1000000.0f : 0.0f;
	last_at = now;
	static int stall_logs;
	if (dt > 0.3f && frames > 120 && stall_logs < 20) {
		stall_logs++;
		log_line("loading: no frame for %d ms (frame %u), %d spinners followed\n", (int)(dt * 1000.0f), frames,
		         spin_count);
	}
	if (dt > 0.1f)
		dt = 0.1f;
	loading_on = on;
	// font.cpp's call when Paf loads comes only with a font set: else, here.
	static bool hooks_tried;
	if (!hooks_tried) {
		hooks_tried = true;
		if (!hooked())
			loading_hooks_start();
	}
	if (!on && spin_count == 0)
		return;
	if (!busy_fn)
		busy_fn = stub_target((const void *)ld_busy_dtor);

	last_fx = fx;
	speed_mul = SPEEDS[speed >= 0 && speed < LOAD_SPEED_COUNT ? speed : LOAD_NORMAL];
	if (on && can_draw()) {
		hunt(fx);
		if (frames % SCAN_EVERY == 0)
			scan(fx, NULL);
		else if (frames % SCAN_EVERY == 1)
			env_scan(fx);
	}

	for (int i = 0; i < spin_count;) {
		Spin *s = &spins[i];
		bool ok = alive(s);
		if (ok && !on)
			let_go(s);
		if (!ok || !on) {
			if (logs < LOG_LIMIT) {
				logs++;
				log_line("loading: let go of %p (%s)\n", s->busy, ok ? "turned off" : gone_why);
			}
			remember(s);
			spins[i] = spins[--spin_count];
			continue;
		}
		if (s->plugin < 0 && s->idle > FREE_IDLE_S) {
			let_go(s); // its chain checked just now
			if (logs < LOG_LIMIT) {
				logs++;
				log_line("loading: let go of %p (stopped a while)\n", s->busy);
			}
			remember(s);
			spins[i] = spins[--spin_count];
			continue;
		}
		i++;
		step(s, dt);
	}

	// Other spinners under the roots of ones in no plugin's pages (a dialog's
	// own, started with no call through the hooks): those roots were just
	// found as they were, so they're there.
	if (on && frames % SCAN_EVERY == 2) {
		ui::Widget *seen_roots[SPINS];
		int n = 0, before = spin_count;
		for (int i = 0; i < before; i++) {
			if (spins[i].plugin >= 0)
				continue;
			bool dup = false;
			for (int k = 0; k < n; k++)
				dup = dup || seen_roots[k] == spins[i].anc[0];
			if (!dup)
				seen_roots[n++] = spins[i].anc[0];
		}
		for (int k = 0; k < n; k++) {
			visited = 0;
			visit_limit = SCAN_WIDGETS;
			walk_target = NULL;
			walk_found = false;
			walk(seen_roots[k], 0, NULL, -1, fx);
		}
	}
}

// ---- In other system apps ----

#define LIB_SCESYSMODULE 0x03FCF19D
#define NID_LOAD_INTERNAL_WITH_ARG 0xC3C26339
#define LIB_SCEPAFTOPLEVEL 0x4D9A9DD0
#define NID_PLUGIN_LOAD_SYNC 0xBE479650
#define NID_PLUGIN_LOAD_ASYNC 0xF702E40A

static SceUID app_load_hook = -1, sync_hook = -1, async_hook = -1;
static tai_hook_ref_t app_load_ref, sync_ref, async_ref;
static bool app_ready, app_frame_on;
static Config app_cfg;

static void app_frame(void *arg) {
	loading_frame(app_cfg.load_on != 0, app_cfg.load_fx, app_cfg.load_speed);
}

// InitParam's name is a paf::string, its characters first.
static void app_plugin(const void *param, const char *how) {
	const char *name = param ? *(const char *const *)param : NULL;
	if (!learn_plugin(name) || !app_mode)
		return;
	if (!app_frame_on) {
		app_frame_on = true;
		common::MainThreadCallList::Register(app_frame, NULL);
	}
}

static void load_sync_patched(const void *param, void *cb, int option) {
	app_plugin(param, "sync");
	TAI_NEXT(load_sync_patched, sync_ref, param, cb, option);
}

static void load_async_patched(const void *param, void *cb, int option) {
	app_plugin(param, "async");
	TAI_NEXT(load_async_patched, async_ref, param, cb, option);
}

static void plugin_hooks_in(const char *module) {
	if (sync_hook < 0)
		sync_hook = taiHookFunctionImport(&sync_ref, module, LIB_SCEPAFTOPLEVEL, NID_PLUGIN_LOAD_SYNC,
		                                  (const void *)load_sync_patched);
	if (async_hook < 0)
		async_hook = taiHookFunctionImport(&async_ref, module, LIB_SCEPAFTOPLEVEL, NID_PLUGIN_LOAD_ASYNC,
		                                   (const void *)load_async_patched);
	log_line("loading: plugin load hooks 0x%08X 0x%08X\n", (unsigned)sync_hook, (unsigned)async_hook);
}

static void app_paf_ready(void) {
	if (app_ready)
		return;
	app_ready = true;
	hooks_in(TAI_MAIN_MODULE);
	plugin_hooks_in(TAI_MAIN_MODULE);
}

static int app_sysmodule_patched(int id, SceSize args, void *argp, const void *option) {
	int ret = TAI_NEXT(app_sysmodule_patched, app_load_ref, id, args, argp, option);
	if (ret >= 0 && id == 0x80000008) // SCE_SYSMODULE_INTERNAL_PAF
		app_paf_ready();
	return ret;
}

void loading_app_start(void) {
	app_mode = true;
	config_load(&app_cfg);
	if (!app_cfg.load_on)
		return;
	tai_module_info_t info;
	info.size = sizeof(info);
	if (taiGetModuleInfo("ScePaf", &info) >= 0) {
		app_paf_ready();
		return;
	}
	app_load_hook = taiHookFunctionImport(&app_load_ref, TAI_MAIN_MODULE, LIB_SCESYSMODULE,
	                                      NID_LOAD_INTERNAL_WITH_ARG, (const void *)app_sysmodule_patched);
}

void loading_app_stop(void) {
	if (app_frame_on)
		common::MainThreadCallList::Unregister(app_frame, NULL);
	if (sync_hook >= 0)
		taiHookRelease(sync_hook, sync_ref);
	if (async_hook >= 0)
		taiHookRelease(async_hook, async_ref);
	if (app_load_hook >= 0)
		taiHookRelease(app_load_hook, app_load_ref);
	sync_hook = async_hook = app_load_hook = -1;
	loading_hooks_stop();
}
