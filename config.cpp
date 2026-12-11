// The settings both processes share, kept as key=value lines in CONFIG_PATH.

#include "engram.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdarg.h>

const char *const EFFECT_KEYS[FX_COUNT] = {
	"stay_put", "stairs", "cascade", "wave", "chomp", "vortex", "scatter", "cube_out",
	"cube_in",  "hinge",  "card",    "fan",     "slide_up", "slide_down", "blinds", "spin", "shrink", "fade",
};

const char *const LOAD_KEYS[LOAD_FX_COUNT] = {
	"loading_orbit", "loading_comet", "loading_bounce", "loading_ripple",
	"loading_atom",  "loading_equalizer", "loading_flip", "loading_grid",
};

const char *const LOAD_NAMES[LOAD_FX_COUNT] = {
	"Orbit", "Comet", "Bounce", "Ripple", "Atom", "Equalizer", "Flip", "Grid",
};

const char *const EFFECT_NAMES[FX_COUNT] = {
	"Stay Put", "Stairs", "Cascade", "Wave", "Chomp", "Vortex", "Scatter", "Cube (Outside)",
	"Cube (Inside)", "Hinge", "Card Flip", "Fan", "Page Slide Up", "Page Slide Down", "Blinds", "Spin", "Shrink", "Page Fade",
};

const char *const EFFECT_HINTS[FX_COUNT] = {
	"Icons hold still and fade out while the page slides away.",
	"Columns leave one after another, left to right, like steps.",
	"Icons leave one by one in reading order.",
	"A ripple runs across the rows as the page moves.",
	"The page splits down the middle and the halves slide apart.",
	"Icons swirl into the middle of the screen and vanish.",
	"Icons fly apart in every direction and fade.",
	"Pages are the faces of a turning cube, seen from outside.",
	"Pages are the walls of a turning cube, seen from inside.",
	"The page swings away on its top or bottom edge.",
	"The page flips over like a card to show the next one.",
	"The page turns and swings out to the side like a fan's blade. Cylinder's EmotionUI, by ViktorX11.",
	"The pages are a deck of cards: the page you leave slides up off the deck, and the next lies still underneath.",
	"The pages are a deck of cards: the next page slides up onto the deck, over the one you were on.",
	"Each icon flips in place like a slat of a blind.",
	"Every icon turns one full circle per page.",
	"Icons shrink to nothing as their page leaves.",
	"The page fades out as it leaves and in as it arrives.",
};

const int APP_EFFECT_CHOICES[APP_EFFECT_COUNT] = {
	FX_CUBE_IN, FX_SPIN, FX_SHRINK, APP_EFFECT_RANDOM,
};

const char *const APP_EFFECT_NAMES[APP_EFFECT_COUNT] = {
	"Cube (Inside)", "Spin", "Shrink", "Random",
};

int str_len(const char *s) {
	int n = 0;
	while (s && s[n])
		n++;
	return n;
}

bool str_eq(const char *a, const char *b) {
	if (!a || !b)
		return false;
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

bool str_starts(const char *s, const char *prefix) {
	if (!s || !prefix)
		return false;
	while (*prefix)
		if (*s++ != *prefix++)
			return false;
	return true;
}

// Logging's switch is a file (NOLOG_PATH), so every process sees it without
// reading the config. It's looked at once a second at most: each line written
// costs an open, a write and a close on the memory card.
#define LOG_RECHECK_US 1000000
static int log_on = -1;
static SceUInt64 log_checked;

void log_recheck(void) {
	log_on = -1;
}

static bool log_enabled(void) {
	SceUInt64 now = sceKernelGetProcessTimeWide();
	if (log_on < 0 || now - log_checked > LOG_RECHECK_US) {
		log_on = file_exists(NOLOG_PATH) ? 0 : 1;
		log_checked = now;
	}
	return log_on != 0;
}

// One writer at a time: two threads appending at once wrote over each other's
// line (the poll thread's first line never once reached the log). A writer
// waits up to about 50 ms for the other, then writes anyway.
static volatile int log_busy;

// Each line starts with the system's time since boot in ms, the clock the
// kernel plugin's log uses, so the two logs line up (it stands still while
// the console sleeps). A line's leading newlines (the "== Engram" headers)
// come before it.
void log_line(const char *fmt, ...) {
	if (!log_enabled())
		return;
	char line[288];
	int nl = 0;
	while (fmt[nl] == '\n' && nl < 4)
		line[nl++] = '\n';
	int at = nl + sceClibSnprintf(line + nl, sizeof(line) - nl, "%u ms: ",
	                              (unsigned)(sceKernelGetSystemTimeWide() / 1000));
	va_list args;
	va_start(args, fmt);
	sceClibVsnprintf(line + at, sizeof(line) - at, fmt + nl, args);
	va_end(args);

	bool locked = false;
	for (int tries = 0; tries < 50 && !(locked = !__sync_lock_test_and_set(&log_busy, 1)); tries++)
		sceKernelDelayThread(1000);
	SceUID fd = sceIoOpen(LOG_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
	if (fd >= 0) {
		sceIoWrite(fd, line, sceClibStrnlen(line, sizeof(line)));
		sceIoClose(fd);
	}
	if (locked)
		__sync_lock_release(&log_busy);
}

// Which of two file times is later: <0, 0 or >0.
static int time_cmp(const SceDateTime *a, const SceDateTime *b) {
	int av[7] = {a->year, a->month, a->day, a->hour, a->minute, a->second, (int)a->microsecond};
	int bv[7] = {b->year, b->month, b->day, b->hour, b->minute, b->second, (int)b->microsecond};
	for (int i = 0; i < 7; i++)
		if (av[i] != bv[i])
			return av[i] < bv[i] ? -1 : 1;
	return 0;
}

bool font_home_path(const char *file, char *out, int len, unsigned *size) {
	char full[128];
	sceClibSnprintf(full, sizeof(full), FONT_DIR "/%s", file);
	sceClibSnprintf(out, len, FONT_TRIM_DIR "/%s", file);
	SceIoStat t, f;
	sceClibMemset(&t, 0, sizeof(t));
	sceClibMemset(&f, 0, sizeof(f));
	int tr = sceIoGetstat(out, &t), fr = sceIoGetstat(full, &f);
	bool trimmed = tr >= 0 && t.st_size > 0;
	bool have = fr >= 0;
	int cmp = trimmed && have ? time_cmp(&t.st_mtime, &f.st_mtime) : 0;
	log_line("font path: %s: copy 0x%08X, %u bytes, %04u-%02u-%02u %02u:%02u:%02u; font 0x%08X, %u bytes, "
	         "%04u-%02u-%02u %02u:%02u:%02u; cmp %d\n",
	         file, (unsigned)tr, (unsigned)t.st_size, t.st_mtime.year, t.st_mtime.month, t.st_mtime.day,
	         t.st_mtime.hour, t.st_mtime.minute, t.st_mtime.second, (unsigned)fr, (unsigned)f.st_size,
	         f.st_mtime.year, f.st_mtime.month, f.st_mtime.day, f.st_mtime.hour, f.st_mtime.minute,
	         f.st_mtime.second, cmp);
	// A copy older than its font is from a font of that name before: the whole one, till the installer runs.
	if (cmp < 0)
		trimmed = false;
	if (!trimmed)
		sceClibSnprintf(out, len, "%s", full);
	if (size)
		*size = trimmed ? (unsigned)t.st_size : have ? (unsigned)f.st_size : 0;
	return trimmed;
}

const char *home_file_font(const Config *c, unsigned *total) {
	static char names[1 + PLACE_COUNT][FONT_NAME_MAX];
	unsigned sizes[1 + PLACE_COUNT];
	int n = 0;
	unsigned sum = 0;
	for (int i = -1; i < PLACE_COUNT; i++) {
		// The boot warning's is freed after it shows, and the keyboard's isn't SceShell's text.
		if (i == PLACE_WARNING || i == PLACE_KEYBOARD)
			continue;
		const char *file = i < 0 ? c->font_file : font_for_place(c, i);
		if (!file || !file[0])
			continue;
		bool seen = false;
		for (int k = 0; k < n && !seen; k++)
			seen = str_eq(names[k], file);
		if (seen)
			continue;
		char path[128];
		unsigned size = 0;
		font_home_path(file, path, sizeof(path), &size);
		if (!size || size > PLACE_FONT_MAX) // missing, or too big for any place: left out anyway
			continue;
		sceClibStrncpy(names[n], file, FONT_NAME_MAX - 1);
		names[n][FONT_NAME_MAX - 1] = '\0';
		sizes[n++] = size;
		sum += size;
	}
	if (total)
		*total = sum;
	if (!n)
		return "";
	int big = 0;
	for (int k = 1; k < n; k++)
		if (sizes[k] > sizes[big])
			big = k;
	return names[big];
}

bool file_exists(const char *path) {
	SceIoStat stat;
	return sceIoGetstat(path, &stat) >= 0;
}

void write_marker(const char *path) {
	SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if (fd >= 0)
		sceIoClose(fd);
}

void config_defaults(Config *cfg) {
	sceClibMemset(cfg, 0, sizeof(*cfg));
	cfg->enabled = 1;
	cfg->random = 0;
	cfg->intensity = INTENSITY_100;
	cfg->tilt = 1;
	cfg->fade_out = FADE_OUT_DURING;
	cfg->fx[FX_CUBE_OUT] = 1;
	cfg->depth = 1;
	cfg->depth_style = DEPTH_BOTH;
	cfg->depth_strength = DEPTH_NORMAL;
	cfg->shadows = 1;
	cfg->wallpaper = 0; // still being tested
	cfg->shadow_depth = SHADOW_DEPTH_DEFAULT;
	cfg->shadow_layer = LAYER_UNDER_BACK;
	cfg->layout = LAYOUT_GRID;
	cfg->layout_strength = DEPTH_NORMAL;
	cfg->folder_place = 0;
	cfg->folder_layout = LAYOUT_SPHERE - 1;
	cfg->folder_strength = DEPTH_NORMAL;
	cfg->app_enabled = 1;
	cfg->app_effect = 0; // Cube (Inside)
	cfg->app_intensity = INTENSITY_100;
	cfg->app_fade_out = FADE_OUT_OFF;
	cfg->app_fade_in = FADE_OUT_OFF;
	cfg->wall_layer = WALL_PAGE_INSIDE;
	cfg->music_player = 0;
	cfg->music_paused = 1;
	cfg->music_keep = 1;
	cfg->music_colors = COLOR_FLOW_ALL;
	cfg->music_see_through = 1;
	cfg->music_cache = 0;
	cfg->music_pulse = MUSIC_PULSE_LOCK;
	cfg->music_pulse_src = PULSE_SRC_BASS;
	cfg->vis.place = 1;
	cfg->vis.autohide = 1;
	cfg->vis.style = 0;
	cfg->vis.points = 2;
	cfg->vis.bar_spacing = 3;
	cfg->vis.bar_radius = 0;
	cfg->vis.line = 3;
	cfg->vis.color = 0;
	cfg->vis.custom = 0;
	cfg->vis.alpha = 3;
	cfg->vis.water = 2; // 30%
	cfg->vis.gain = 0; // 25%
	cfg->vis.siri_pos = 0;
	cfg->qm_cover = 1;
	cfg->qm_colors = 1;
	cfg->qm_see_through = 1;
	cfg->load_on = 0;
	cfg->load_fx[LOAD_ORBIT] = 1;
	cfg->load_effect = -1; // none saved yet: from the old switches
	cfg->load_speed = LOAD_NORMAL;
	cfg->fluid_lock = 0;
	cfg->fluid_lock_grid = FLUID_GRID_64;
	cfg->fluid_lock_colors = FLUID_RAINBOW;
	cfg->fluid_lock_shift = 1;
	cfg->fluid_lock_puffs = 1;
	cfg->fluid_lock_fade = 1;
	cfg->fluid_lock_fps = 0;
	cfg->fluid_lock_game = 0;
	cfg->fluid_lock_music = FLUID_MUSIC_OFF;
}

int *config_field(Config *cfg, const char *key) {
	if (str_eq(key, KEY_ENABLED))
		return &cfg->enabled;
	if (str_eq(key, KEY_RANDOM))
		return &cfg->random;
	if (str_eq(key, KEY_INTENSITY))
		return &cfg->intensity;
	if (str_eq(key, KEY_TILT))
		return &cfg->tilt;
	if (str_eq(key, KEY_FADE_OUT))
		return &cfg->fade_out;
	if (str_eq(key, KEY_DEPTH))
		return &cfg->depth;
	if (str_eq(key, KEY_DEPTH_STYLE))
		return &cfg->depth_style;
	if (str_eq(key, KEY_DEPTH_STRENGTH))
		return &cfg->depth_strength;
	if (str_eq(key, KEY_SHADOWS))
		return &cfg->shadows;
	if (str_eq(key, KEY_WALLPAPER))
		return &cfg->wallpaper;
	if (str_eq(key, KEY_SHADOW_DEPTH))
		return &cfg->shadow_depth;
	if (str_eq(key, KEY_SHADOW_LAYER))
		return &cfg->shadow_layer;
	if (str_eq(key, KEY_LAYOUT))
		return &cfg->layout;
	if (str_eq(key, KEY_LAYOUT_STRENGTH))
		return &cfg->layout_strength;
	if (str_eq(key, KEY_FOLDER_PLACE))
		return &cfg->folder_place;
	if (str_eq(key, KEY_FOLDER_LAYOUT))
		return &cfg->folder_layout;
	if (str_eq(key, KEY_FOLDER_STRENGTH))
		return &cfg->folder_strength;
	if (str_eq(key, KEY_APP_ENABLED))
		return &cfg->app_enabled;
	if (str_eq(key, KEY_APP_EFFECT))
		return &cfg->app_effect;
	if (str_eq(key, KEY_APP_INTENSITY))
		return &cfg->app_intensity;
	if (str_eq(key, KEY_APP_FADE_OUT))
		return &cfg->app_fade_out;
	if (str_eq(key, KEY_APP_FADE_IN))
		return &cfg->app_fade_in;
	if (str_eq(key, KEY_WALL_LAYER))
		return &cfg->wall_layer;
	if (str_eq(key, KEY_MUSIC))
		return &cfg->music_player;
	if (str_eq(key, KEY_MUSIC_PAUSED))
		return &cfg->music_paused;
	if (str_eq(key, KEY_MUSIC_KEEP))
		return &cfg->music_keep;
	if (str_eq(key, KEY_MUSIC_COLORS))
		return &cfg->music_colors;
	if (str_eq(key, KEY_MUSIC_SEE_THROUGH))
		return &cfg->music_see_through;
	if (str_eq(key, KEY_MUSIC_CACHE))
		return &cfg->music_cache;
	if (str_eq(key, KEY_MUSIC_PULSE))
		return &cfg->music_pulse;
	if (str_eq(key, KEY_MUSIC_PULSE_SRC))
		return &cfg->music_pulse_src;
	if (str_eq(key, KEY_VIS_PLACE))
		return &cfg->vis.place;
	if (str_eq(key, KEY_VIS_AUTOHIDE))
		return &cfg->vis.autohide;
	if (str_eq(key, KEY_VIS_STYLE))
		return &cfg->vis.style;
	if (str_eq(key, KEY_VIS_POINTS))
		return &cfg->vis.points;
	if (str_eq(key, KEY_VIS_BAR_SPACING))
		return &cfg->vis.bar_spacing;
	if (str_eq(key, KEY_VIS_BAR_RADIUS))
		return &cfg->vis.bar_radius;
	if (str_eq(key, KEY_VIS_LINE))
		return &cfg->vis.line;
	if (str_eq(key, KEY_VIS_COLOR))
		return &cfg->vis.color;
	if (str_eq(key, KEY_VIS_CUSTOM))
		return &cfg->vis.custom;
	if (str_eq(key, KEY_VIS_ALPHA))
		return &cfg->vis.alpha;
	if (str_eq(key, KEY_VIS_WATER))
		return &cfg->vis.water;
	if (str_eq(key, KEY_VIS_GAIN))
		return &cfg->vis.gain;
	if (str_eq(key, KEY_VIS_SIRI_POS))
		return &cfg->vis.siri_pos;
	if (str_eq(key, KEY_QM_COVER))
		return &cfg->qm_cover;
	if (str_eq(key, KEY_FLUID_LOCK))
		return &cfg->fluid_lock;
	if (str_eq(key, KEY_FLUID_LOCK_GRID))
		return &cfg->fluid_lock_grid;
	if (str_eq(key, KEY_FLUID_LOCK_COLORS))
		return &cfg->fluid_lock_colors;
	if (str_eq(key, KEY_FLUID_LOCK_SHIFT))
		return &cfg->fluid_lock_shift;
	if (str_eq(key, KEY_FLUID_LOCK_PUFFS))
		return &cfg->fluid_lock_puffs;
	if (str_eq(key, KEY_FLUID_LOCK_FADE))
		return &cfg->fluid_lock_fade;
	if (str_eq(key, KEY_FLUID_LOCK_FPS))
		return &cfg->fluid_lock_fps;
	if (str_eq(key, KEY_FLUID_LOCK_GAME))
		return &cfg->fluid_lock_game;
	if (str_eq(key, KEY_FLUID_LOCK_MUSIC))
		return &cfg->fluid_lock_music;
	if (str_eq(key, KEY_QM_COLORS))
		return &cfg->qm_colors;
	if (str_eq(key, KEY_QM_SEE_THROUGH))
		return &cfg->qm_see_through;
	if (str_eq(key, KEY_LOAD))
		return &cfg->load_on;
	if (str_eq(key, KEY_LOAD_SPEED))
		return &cfg->load_speed;
	if (str_eq(key, KEY_LOAD_EFFECT))
		return &cfg->load_effect;
	for (int i = 0; i < LOAD_FX_COUNT; i++)
		if (str_eq(key, LOAD_KEYS[i]))
			return &cfg->load_fx[i];
	for (int i = 0; i < FX_COUNT; i++)
		if (str_eq(key, EFFECT_KEYS[i]))
			return &cfg->fx[i];
	return NULL;
}

static void clamp_config(Config *cfg) {
	cfg->enabled = cfg->enabled ? 1 : 0;
	cfg->random = cfg->random ? 1 : 0;
	cfg->tilt = cfg->tilt ? 1 : 0;
	if (cfg->fade_out < 0 || cfg->fade_out >= FADE_OUT_COUNT)
		cfg->fade_out = FADE_OUT_DURING;
	if (cfg->intensity < 0 || cfg->intensity >= INTENSITY_COUNT)
		cfg->intensity = INTENSITY_100;
	for (int i = 0; i < FX_COUNT; i++)
		cfg->fx[i] = cfg->fx[i] ? 1 : 0;
	cfg->app_enabled = cfg->app_enabled ? 1 : 0;
	cfg->music_player = cfg->music_player ? 1 : 0;
	cfg->music_paused = cfg->music_paused ? 1 : 0;
	cfg->music_keep = cfg->music_keep ? 1 : 0;
	if (cfg->music_colors < 0 || cfg->music_colors >= COLOR_FLOW_COUNT)
		cfg->music_colors = COLOR_FLOW_ALL;
	cfg->music_see_through = cfg->music_see_through ? 1 : 0;
	cfg->music_cache = cfg->music_cache ? 1 : 0;
	if (cfg->music_pulse < 0 || cfg->music_pulse >= MUSIC_PULSE_COUNT)
		cfg->music_pulse = MUSIC_PULSE_LOCK;
	if (cfg->music_pulse_src < 0 || cfg->music_pulse_src >= PULSE_SRC_COUNT)
		cfg->music_pulse_src = PULSE_SRC_BASS;
	if (cfg->vis.place < 0 || cfg->vis.place >= VIS_PLACE_COUNT)
		cfg->vis.place = 1;
	if (cfg->vis.autohide < 0 || cfg->vis.autohide >= 2)
		cfg->vis.autohide = 1;
	if (cfg->vis.style < 0 || cfg->vis.style >= VIS_STYLE_COUNT)
		cfg->vis.style = 0;
	if (cfg->vis.points < 0 || cfg->vis.points >= VIS_POINTS_COUNT)
		cfg->vis.points = 2;
	if (cfg->vis.bar_spacing < 0 || cfg->vis.bar_spacing >= VIS_BAR_SPACING_COUNT)
		cfg->vis.bar_spacing = 3;
	if (cfg->vis.bar_radius < 0 || cfg->vis.bar_radius >= VIS_BAR_RADIUS_COUNT)
		cfg->vis.bar_radius = 0;
	if (cfg->vis.line < 0 || cfg->vis.line >= VIS_LINE_COUNT)
		cfg->vis.line = 3;
	if (cfg->vis.color < 0 || cfg->vis.color >= VIS_COLOR_COUNT)
		cfg->vis.color = 0;
	if (cfg->vis.custom < 0 || cfg->vis.custom >= VIS_CUSTOM_COUNT)
		cfg->vis.custom = 0;
	if (cfg->vis.alpha < 0 || cfg->vis.alpha >= VIS_ALPHA_COUNT)
		cfg->vis.alpha = 3;
	if (cfg->vis.water < 0 || cfg->vis.water >= VIS_WATER_COUNT)
		cfg->vis.water = 2; // 30%
	if (cfg->vis.gain < 0 || cfg->vis.gain >= VIS_GAIN_COUNT)
		cfg->vis.gain = 0; // 25%
	if (cfg->vis.siri_pos < 0 || cfg->vis.siri_pos >= VIS_SIRI_POS_COUNT)
		cfg->vis.siri_pos = 0;
	cfg->qm_cover = cfg->qm_cover ? 1 : 0;
	cfg->qm_colors = cfg->qm_colors ? 1 : 0;
	cfg->qm_see_through = cfg->qm_see_through ? 1 : 0;
	cfg->fluid_lock = cfg->fluid_lock ? 1 : 0;
	cfg->fluid_lock_shift = cfg->fluid_lock_shift ? 1 : 0;
	cfg->fluid_lock_puffs = cfg->fluid_lock_puffs ? 1 : 0;
	if (cfg->fluid_lock_grid >= FLUID_LOCK_GRID_COUNT) // HD 384 x 216, taken out: the next size down
		cfg->fluid_lock_grid = FLUID_GRID_HD320;
	if (cfg->fluid_lock_grid < 0)
		cfg->fluid_lock_grid = FLUID_GRID_64;
	if (cfg->fluid_lock_colors < 0 || cfg->fluid_lock_colors >= FLUID_COLORS_COUNT)
		cfg->fluid_lock_colors = FLUID_RAINBOW;
	if (cfg->fluid_lock_fade < 0 || cfg->fluid_lock_fade >= FLUID_FADE_COUNT)
		cfg->fluid_lock_fade = 1;
	cfg->fluid_lock_fps = cfg->fluid_lock_fps ? 1 : 0;
	cfg->fluid_lock_game = cfg->fluid_lock_game ? 1 : 0;
	if (cfg->fluid_lock_music < 0 || cfg->fluid_lock_music >= FLUID_MUSIC_COUNT)
		cfg->fluid_lock_music = FLUID_MUSIC_OFF;
	cfg->load_on = cfg->load_on ? 1 : 0;
	// One animation at a time (2026-12-04: several could be on, and it
	// picked among them). Before loading_effect, the first switch that was on.
	if (cfg->load_effect < 0 || cfg->load_effect >= LOAD_FX_COUNT) {
		cfg->load_effect = LOAD_ORBIT;
		for (int i = LOAD_FX_COUNT - 1; i >= 0; i--)
			if (cfg->load_fx[i])
				cfg->load_effect = i;
	}
	for (int i = 0; i < LOAD_FX_COUNT; i++)
		cfg->load_fx[i] = i == cfg->load_effect ? 1 : 0;
	if (cfg->load_speed < 0 || cfg->load_speed >= LOAD_SPEED_COUNT)
		cfg->load_speed = LOAD_NORMAL;
	if (cfg->app_effect < 0 || cfg->app_effect >= APP_EFFECT_COUNT)
		cfg->app_effect = 0;
	if (cfg->app_fade_out < 0 || cfg->app_fade_out >= FADE_OUT_COUNT)
		cfg->app_fade_out = FADE_OUT_OFF;
	if (cfg->app_fade_in < 0 || cfg->app_fade_in >= FADE_OUT_COUNT)
		cfg->app_fade_in = FADE_OUT_OFF;
	if (cfg->wall_layer < 0 || cfg->wall_layer >= WALL_LAYER_COUNT)
		cfg->wall_layer = WALL_PAGE_INSIDE;
	if (cfg->app_intensity < 0 || cfg->app_intensity >= INTENSITY_COUNT)
		cfg->app_intensity = INTENSITY_100;
	cfg->depth = cfg->depth ? 1 : 0;
	cfg->shadows = cfg->shadows ? 1 : 0;
	cfg->wallpaper = cfg->wallpaper ? 1 : 0;
	if (cfg->shadow_depth < 0 || cfg->shadow_depth > SHADOW_DEPTH_MAX)
		cfg->shadow_depth = SHADOW_DEPTH_DEFAULT;
	if (cfg->shadow_layer < 0 || cfg->shadow_layer >= SHADOW_LAYER_COUNT)
		cfg->shadow_layer = LAYER_UNDER_BACK;
	if (cfg->depth_style < 0 || cfg->depth_style >= DEPTH_STYLE_COUNT)
		cfg->depth_style = DEPTH_BOTH;
	if (cfg->depth_strength < 0 || cfg->depth_strength >= DEPTH_STRENGTH_COUNT)
		cfg->depth_strength = DEPTH_NORMAL;
	if (cfg->layout < 0 || cfg->layout >= LAYOUT_COUNT)
		cfg->layout = LAYOUT_GRID;
	if (cfg->layout_strength < 0 || cfg->layout_strength >= DEPTH_STRENGTH_COUNT)
		cfg->layout_strength = DEPTH_NORMAL;
	cfg->folder_place = cfg->folder_place ? 1 : 0;
	if (cfg->folder_layout < 0 || cfg->folder_layout >= FOLDER_LAYOUT_COUNT)
		cfg->folder_layout = LAYOUT_SPHERE - 1;
	if (cfg->folder_strength < 0 || cfg->folder_strength >= DEPTH_STRENGTH_COUNT)
		cfg->folder_strength = DEPTH_NORMAL;
}

const FontApp FONT_APPS[FONT_APP_COUNT] = {
	{"Settings", {"NPXS10015", NULL}},
	{"Music", {"NPXS10009", NULL}},
	{"Videos", {"NPXS10010", "NPXS10085"}},
	{"Photos", {"NPXS10004", NULL}},
	{"Internet Browser", {"NPXS10003", "NPXS10090"}},
	{"PlayStation Store", {"NPXS10002", NULL}},
	{"Trophy Collection", {"NPXS10008", NULL}},
	{"Friends", {"NPXS10006", NULL}},
	{"Messages", {"NPXS10014", NULL}},
	{"Party", {"NPXS10001", NULL}},
	{"near", {"NPXS10000", NULL}},
	{"Content Manager", {"NPXS10026", NULL}},
	{"Email", {"NPXS10072", NULL}},
	{"Calendar", {"NPXS10091", NULL}},
	{"PS4 Link", {"NPXS10013", "NPXS10098"}},
	{"PS3 Remote Play", {"NPXS10012", NULL}},
	{"Parental Controls", {"NPXS10094", NULL}},
};

const char *const PLACE_KEYS[PLACE_COUNT] = {"font_lock", "font_status", "font_warning", "font_quickmenu",
                                             "font_keyboard"};
const char *const PLACE_NAMES[PLACE_COUNT] = {"Lock Screen", "Status Bar & Notifications", "Boot Warning",
                                              "Quick Menu", "Keyboard & Keypad"};

int place_key(const char *key) {
	for (int p = 0; p < PLACE_COUNT; p++)
		if (str_eq(key, PLACE_KEYS[p]))
			return p;
	return -1;
}

int font_app_index(const char *title_id) {
	for (int a = 0; a < FONT_APP_COUNT; a++)
		for (int k = 0; k < 2; k++)
			if (FONT_APPS[a].ids[k] && str_eq(title_id, FONT_APPS[a].ids[k]))
				return a;
	return -1;
}

int font_app_key(const char *key) {
	if (!str_starts(key, KEY_APP_FONT))
		return -1;
	key += sizeof(KEY_APP_FONT) - 1;
	for (int a = 0; a < FONT_APP_COUNT; a++)
		if (str_eq(key, FONT_APPS[a].ids[0]))
			return a;
	return -1;
}

// A choice's font file: "" or FONT_SYSTEM (the system font), FONT_SAME or a file.
static const char *font_for(const Config *cfg, const char *choice) {
	if (str_eq(choice, FONT_SAME))
		return cfg->font_file;
	if (str_eq(choice, FONT_SYSTEM))
		return "";
	return choice;
}

const char *font_for_app(const Config *cfg, int app) {
	return app >= 0 && app < FONT_APP_COUNT ? font_for(cfg, cfg->app_font[app]) : "";
}

const char *font_for_place(const Config *cfg, int place) {
	return place >= 0 && place < PLACE_COUNT ? font_for(cfg, cfg->place_font[place]) : "";
}

static void copy_value(char *out, const char *v) {
	int n = 0;
	while (v[n] && n < FONT_NAME_MAX - 1) {
		out[n] = v[n];
		n++;
	}
	out[n] = '\0';
}

int config_load(Config *cfg) {
	config_defaults(cfg);

	SceUID fd = sceIoOpen(CONFIG_PATH, SCE_O_RDONLY, 0);
	if (fd < 0)
		return fd;
	char text[4096];
	int size = sceIoRead(fd, text, sizeof(text) - 1);
	sceIoClose(fd);
	if (size < 0)
		return size;
	text[size] = '\0';

	char *line = text;
	while (*line) {
		char *end = line;
		while (*end && *end != '\n' && *end != '\r')
			end++;
		char saved = *end;
		*end = '\0';

		char *eq = line;
		while (*eq && *eq != '=')
			eq++;
		if (*eq == '=' && line[0] != '#') {
			*eq = '\0';
			if (str_eq(line, KEY_FONT_FILE)) {
				copy_value(cfg->font_file, eq + 1);
				if (!font_name_ok(cfg->font_file))
					cfg->font_file[0] = '\0';
			}
			int place = place_key(line);
			if (place >= 0) {
				copy_value(cfg->place_font[place], eq + 1);
				if (!str_eq(cfg->place_font[place], FONT_SAME) && !font_name_ok(cfg->place_font[place]))
					cfg->place_font[place][0] = '\0';
			}
			int app = font_app_key(line);
			if (app >= 0) {
				copy_value(cfg->app_font[app], eq + 1);
				if (!str_eq(cfg->app_font[app], FONT_SYSTEM) && !str_eq(cfg->app_font[app], FONT_SAME) &&
				    !font_name_ok(cfg->app_font[app]))
					cfg->app_font[app][0] = '\0';
			}
			int *field = config_field(cfg, line);
			if (field) {
				int value = 0, sign = 1;
				const char *v = eq + 1;
				if (*v == '-') {
					sign = -1;
					v++;
				}
				while (*v >= '0' && *v <= '9')
					value = value * 10 + (*v++ - '0');
				*field = value * sign;
			}
		}

		line = saved ? end + 1 : end;
	}

	clamp_config(cfg);
	return 0;
}

int config_save(const Config *cfg) {
	char text[4096];
	int len = sceClibSnprintf(text, sizeof(text),
	                          "# Engram " ENGRAM_VERSION " settings. Change them in Settings > System > Engram.\n"
	                          KEY_ENABLED "=%d\n" KEY_RANDOM "=%d\n" KEY_INTENSITY "=%d\n" KEY_TILT "=%d\n"
	                          KEY_FADE_OUT "=%d\n" KEY_DEPTH "=%d\n" KEY_DEPTH_STYLE "=%d\n" KEY_DEPTH_STRENGTH "=%d\n"
	                          KEY_SHADOWS "=%d\n" KEY_WALLPAPER "=%d\n" KEY_SHADOW_DEPTH "=%d\n" KEY_SHADOW_LAYER "=%d\n"
	                          KEY_LAYOUT "=%d\n" KEY_LAYOUT_STRENGTH "=%d\n" KEY_FOLDER_PLACE "=%d\n"
	                          KEY_FOLDER_LAYOUT "=%d\n" KEY_FOLDER_STRENGTH "=%d\n",
	                          cfg->enabled, cfg->random, cfg->intensity, cfg->tilt, cfg->fade_out, cfg->depth,
	                          cfg->depth_style, cfg->depth_strength, cfg->shadows,
	                          cfg->wallpaper, cfg->shadow_depth, cfg->shadow_layer, cfg->layout,
	                          cfg->layout_strength, cfg->folder_place, cfg->folder_layout, cfg->folder_strength);
	for (int i = 0; i < FX_COUNT && len < (int)sizeof(text); i++)
		len += sceClibSnprintf(text + len, sizeof(text) - len, "%s=%d\n", EFFECT_KEYS[i], cfg->fx[i]);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len,
		                       KEY_APP_ENABLED "=%d\n" KEY_APP_EFFECT "=%d\n" KEY_APP_INTENSITY "=%d\n"
		                       KEY_APP_FADE_OUT "=%d\n" KEY_APP_FADE_IN "=%d\n" KEY_WALL_LAYER "=%d\n",
		                       cfg->app_enabled, cfg->app_effect, cfg->app_intensity, cfg->app_fade_out,
		                       cfg->app_fade_in, cfg->wall_layer);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len,
		                       KEY_MUSIC "=%d\n" KEY_MUSIC_PAUSED "=%d\n" KEY_MUSIC_KEEP "=%d\n"
		                       KEY_MUSIC_COLORS "=%d\n" KEY_MUSIC_SEE_THROUGH "=%d\n" KEY_MUSIC_CACHE "=%d\n"
		                       KEY_MUSIC_PULSE "=%d\n" KEY_MUSIC_PULSE_SRC "=%d\n",
		                       cfg->music_player, cfg->music_paused, cfg->music_keep,
		                       cfg->music_colors, cfg->music_see_through, cfg->music_cache, cfg->music_pulse,
		                       cfg->music_pulse_src);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len,
		                       KEY_VIS_PLACE "=%d\n"
		                       KEY_VIS_AUTOHIDE "=%d\n"
		                       KEY_VIS_STYLE "=%d\n"
		                       KEY_VIS_POINTS "=%d\n"
		                       KEY_VIS_BAR_SPACING "=%d\n"
		                       KEY_VIS_BAR_RADIUS "=%d\n"
		                       KEY_VIS_LINE "=%d\n"
		                       KEY_VIS_COLOR "=%d\n"
		                       KEY_VIS_CUSTOM "=%d\n"
		                       KEY_VIS_ALPHA "=%d\n"
		                       KEY_VIS_WATER "=%d\n"
		                       KEY_VIS_GAIN "=%d\n"
		                       KEY_VIS_SIRI_POS "=%d\n",
		                       cfg->vis.place, cfg->vis.autohide, cfg->vis.style, cfg->vis.points, cfg->vis.bar_spacing, cfg->vis.bar_radius, cfg->vis.line, cfg->vis.color, cfg->vis.custom, cfg->vis.alpha, cfg->vis.water, cfg->vis.gain, cfg->vis.siri_pos);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len,
		                       KEY_QM_COVER "=%d\n" KEY_QM_COLORS "=%d\n" KEY_QM_SEE_THROUGH "=%d\n",
		                       cfg->qm_cover, cfg->qm_colors, cfg->qm_see_through);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len,
		                       KEY_FLUID_LOCK "=%d\n", cfg->fluid_lock);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len,
		                       KEY_FLUID_LOCK_GRID "=%d\n" KEY_FLUID_LOCK_COLORS "=%d\n" KEY_FLUID_LOCK_SHIFT
		                       "=%d\n" KEY_FLUID_LOCK_PUFFS "=%d\n" KEY_FLUID_LOCK_FADE "=%d\n" KEY_FLUID_LOCK_FPS
		                       "=%d\n",
		                       cfg->fluid_lock_grid, cfg->fluid_lock_colors, cfg->fluid_lock_shift,
		                       cfg->fluid_lock_puffs, cfg->fluid_lock_fade, cfg->fluid_lock_fps);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len, KEY_FLUID_LOCK_GAME "=%d\n" KEY_FLUID_LOCK_MUSIC "=%d\n",
		                       cfg->fluid_lock_game, cfg->fluid_lock_music);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len, KEY_LOAD "=%d\n" KEY_LOAD_SPEED "=%d\n" KEY_LOAD_EFFECT "=%d\n",
		                       cfg->load_on, cfg->load_speed, cfg->load_effect);
	for (int i = 0; i < LOAD_FX_COUNT && len < (int)sizeof(text); i++)
		len += sceClibSnprintf(text + len, sizeof(text) - len, "%s=%d\n", LOAD_KEYS[i], cfg->load_fx[i]);
	if (len < (int)sizeof(text))
		len += sceClibSnprintf(text + len, sizeof(text) - len, KEY_FONT_FILE "=%s\n", cfg->font_file);
	for (int p = 0; p < PLACE_COUNT && len < (int)sizeof(text); p++)
		if (cfg->place_font[p][0])
			len += sceClibSnprintf(text + len, sizeof(text) - len, "%s=%s\n", PLACE_KEYS[p], cfg->place_font[p]);
	// Only the places and apps that don't have the system font.
	for (int a = 0; a < FONT_APP_COUNT && len < (int)sizeof(text); a++)
		if (cfg->app_font[a][0])
			len += sceClibSnprintf(text + len, sizeof(text) - len, KEY_APP_FONT "%s=%s\n", FONT_APPS[a].ids[0],
			                       cfg->app_font[a]);
	if (len >= (int)sizeof(text))
		return -1;

	sceIoMkdir(DATA_DIR, 0777);
	SceUID fd = sceIoOpen(CONFIG_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if (fd < 0)
		return fd;
	int written = sceIoWrite(fd, text, len);
	sceIoClose(fd);
	return written == len ? 0 : -1;
}
