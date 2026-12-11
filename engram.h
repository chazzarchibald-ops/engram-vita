// Engram: tweaks for the PS Vita, set in Settings > System > Engram. So far they
// are all in its Live Area category: Cylinder-style scroll animations, Motion
// Depth, ShadowBoard-style icons that float in 3D as you tilt the Vita, and Icon
// Placement, 3D layouts for the icons in place of the Vita's grid.
//
// One engram.suprx is listed under these sections of the taiHEN config:
//   *main       SceShell: moves the home screen's bubbles (shell.cpp)
//   *NPXS10015  the Settings app: adds Settings > System > Engram (settings.cpp)
//   *NPXS10016  the same Settings app, opened by the system or another app
//               through its settings_dlg: link
// The processes share nothing but the config file below.

#pragma once

#include <stdint.h>

#define ENGRAM_VERSION "2.0"

// Shadows and Wallpaper Parallax are shelved: neither worked on the console
// (1.2 to 1.6, see README). Their code stays; set this to 0 to bring them back.
#define ENGRAM_SHADOWS_SHELVED 1
// Wallpaper Parallax's second try (1.1 test builds, the Wallpaper Layer test)
// is shelved too, at the user's request. Its code stays; set this to 0 to
// bring back the Wallpaper Parallax and Wallpaper Layer rows and what they do.
#define ENGRAM_PARALLAX_SHELVED 1

#define DATA_DIR "ur0:data/engram"
#define CONFIG_PATH DATA_DIR "/config.txt"
#define LOG_PATH DATA_DIR "/log.txt"
#define BOOTING_PATH DATA_DIR "/booting"   // exists from boot until SceShell has run Engram for 30 s
#define DISABLED_PATH DATA_DIR "/disabled" // keeps the animations off until deleted
#define NOLOG_PATH DATA_DIR "/nolog"       // Logging is off while it exists
#define TAI_RELOAD_PATH DATA_DIR "/tai_reload" // Settings changed taiHEN's config: SceShell reloads it
#define FONT_DIR DATA_DIR "/fonts"         // fonts for Engram's Font category: .ttf, .otf or .pvf
// The installer's copies of those fonts trimmed to their Latin letters, same
// names (installer/fonttrim.h): the home screen's places and the Live Area
// read these, apps and the keyboard the whole fonts.
#define FONT_TRIM_DIR FONT_DIR "/latin"
#define FONT_NAME_MAX 64

// Application order matters when effects are combined: the ones that move icons
// around the page come first, then the ones that turn the whole page in 3D, then
// the ones that only spin, shrink or fade.
enum Effect {
	FX_STAY_PUT,
	FX_STAIRS,
	FX_CASCADE,
	FX_WAVE,
	FX_CHOMP,
	FX_VORTEX,
	FX_SCATTER,
	FX_CUBE_OUT,
	FX_CUBE_IN,
	FX_HINGE,
	FX_CARD,
	FX_FAN,
	FX_SLIDE_UP,
	FX_SLIDE_DOWN,
	FX_BLINDS,
	FX_SPIN,
	FX_SHRINK,
	FX_FADE,
	FX_COUNT
};

enum Intensity { INTENSITY_50, INTENSITY_75, INTENSITY_100, INTENSITY_125, INTENSITY_150, INTENSITY_COUNT };

enum FadeOut {
	FADE_OUT_OFF,
	FADE_OUT_DURING, // gone by 60% of the way
	FADE_OUT_LANDING, // fully visible until 60% of the way, gone as the next page lands
	FADE_OUT_COUNT
};

// Motion Depth: what the icons do as you tilt the Vita.
enum DepthStyle {
	DEPTH_FLOAT, // drift against the wallpaper, as if raised above it
	DEPTH_TURN,  // turn to keep facing you
	DEPTH_BOTH,
	DEPTH_STYLE_COUNT
};

enum DepthStrength { DEPTH_SUBTLE, DEPTH_NORMAL, DEPTH_STRONG, DEPTH_EXTREME, DEPTH_STRENGTH_COUNT };

// Wallpaper Parallax, second try: which widget carries a theme's wallpaper
// isn't known, so it's chosen in Settings while testing. Each moves that widget
// the other way as you tilt, zoomed a little so its edges don't show, and moves
// what's inside it back, so the icons stay where Motion Depth puts them.
enum WallLayer {
	WALL_PAGE_INSIDE, // A: each icon page's one child, with the icon container inside moved back
	WALL_PAGE,        // B: each icon page, with its child moved back
	WALL_HOME,        // C: the widget holding the pages' scroll box, with the scroll box moved back
	WALL_LAYER_COUNT
};

// Icon Placement: where the icons rest. Its strength is a DepthStrength.
enum Layout {
	LAYOUT_GRID,          // the Vita's own grid: Icon Placement is off
	LAYOUT_BOOK,          // an open book, 5 icons on each page
	LAYOUT_SPHERE,        // the near side of a ball, like the Apple Watch's app grid
	LAYOUT_SPHERE_INSIDE, // the inside of a ball
	LAYOUT_COUNT
};
// Folders choose from the layouts but the grid: folder_layout + 1 is a Layout.
#define FOLDER_LAYOUT_COUNT (LAYOUT_COUNT - 1)

// For testing: how the shadows are layered against the icons. Paf draws in
// child order and also depth-tests, and which way its depth runs isn't known,
// so each arrangement is a draw order and a depth offset (in shadow_depth
// units). Pick the one that puts the shadows behind.
enum ShadowLayer {
	LAYER_UNDER_BACK,     // A: drawn before the icons, pushed back
	LAYER_UNDER_FORWARD,  // B: drawn before, pulled forward
	LAYER_OVER_BACK,      // C: drawn after the icons, pushed back
	LAYER_OVER_FORWARD,   // D: drawn after, pulled forward
	LAYER_UNDER_FAR_BACK, // E: drawn before, pushed back 8 times as far
	LAYER_OVER_FAR_BACK,  // F: drawn after, pushed back 8 times as far
	SHADOW_LAYER_COUNT
};

// Lock Screen > Music Player > Color Flow: the cover's colours on the player
// only, or on the whole lock screen (the card, round it, the clock, the
// notifications).
enum ColorFlow { COLOR_FLOW_OFF, COLOR_FLOW_PLAYER, COLOR_FLOW_ALL, COLOR_FLOW_COUNT };

// Lock Screen > Music Player > Music Pulse: which outline glows with the music.
enum MusicPulse { MUSIC_PULSE_OFF, MUSIC_PULSE_LOCK, MUSIC_PULSE_PLAYER, MUSIC_PULSE_BOTH, MUSIC_PULSE_COUNT };
// ... > Pulse Source: the music's bass, all of it, or its highs.
enum PulseSource { PULSE_SRC_BASS, PULSE_SRC_LOUDNESS, PULSE_SRC_FREQUENCY, PULSE_SRC_COUNT };

// System > Loading Animations: what Engram draws in place of the system's
// loading animation (Paf's BusyIndicator, a ring of balls). Each time one
// shows, one of the effects switched on, picked at random.
enum LoadFx {
	LOAD_ORBIT,     // three balls chasing round a circle
	LOAD_COMET,     // a ball with a fading tail
	LOAD_BOUNCE,    // three balls hopping in a row
	LOAD_RIPPLE,    // rings of light spreading out
	LOAD_ATOM,      // balls on crossed orbits round a core
	LOAD_EQUALIZER, // bars rising and falling
	LOAD_FLIP,      // a square flipping over and over in 3D
	LOAD_GRID,      // a 3 x 3 grid of squares in a wave
	LOAD_FX_COUNT
};
enum LoadSpeed { LOAD_SLOW, LOAD_NORMAL, LOAD_FAST, LOAD_SPEED_COUNT };

// Lock Screen > Music Player > Visualizer (like the iOS tweak Mitsuha): each an
// index into its list in settings.cpp, toggles 0 or 1.
struct VisSettings {
	int place, autohide, style, points, bar_spacing, bar_radius, line, color, custom, alpha, water, gain, siri_pos;
};
#define VIS_PLACE_COUNT 3 // no Both: the Vita crashed with it (2026-12-04); a saved Both reads as Lock Screen
#define VIS_STYLE_COUNT 5
#define VIS_POINTS_COUNT 7
#define VIS_BAR_SPACING_COUNT 6
#define VIS_BAR_RADIUS_COUNT 6
#define VIS_LINE_COUNT 6
#define VIS_COLOR_COUNT 3
#define VIS_CUSTOM_COUNT 10
#define VIS_ALPHA_COUNT 6
#define VIS_WATER_COUNT 7
#define VIS_GAIN_COUNT 7
#define VIS_SIRI_POS_COUNT 3

struct Config {
	int enabled;   // Live Area > Scroll Animations' switch
	int random;    // each scroll uses one of the chosen effects, picked at random
	int intensity; // enum Intensity
	int tilt;      // 3D effects turn the icons themselves, not only their positions
	int fade_out;  // enum FadeOut: when the page you swipe away from fades out
	int fx[FX_COUNT];
	int depth;          // Live Area > Motion Depth's switch
	int depth_style;    // enum DepthStyle
	int depth_strength; // enum DepthStrength
	int shadows;        // a soft shadow under each icon, left on the wallpaper as the icons float
	int wallpaper;      // the wallpaper slides the other way as you tilt
	int shadow_depth;   // px the shadows sit behind the icons, for the depth test (not in Settings)
	int shadow_layer;   // enum ShadowLayer
	int layout;          // Live Area > Icon Placement: enum Layout
	int layout_strength; // enum DepthStrength
	int folder_place;    // open folders get a layout too
	int folder_layout;   // a Layout, less 1
	int folder_strength; // enum DepthStrength
	int app_enabled;     // Live Area > App Page Animation's switch
	int app_effect;      // an index into APP_EFFECT_CHOICES: one effect at a time
	int app_intensity;   // enum Intensity
	int app_fade_out;    // enum FadeOut: when the page you swipe away from fades out
	int app_fade_in;     // enum FadeOut's values: when the page you swipe to fades in
	int wall_layer;      // enum WallLayer: which widget Wallpaper Parallax moves (for testing)
	int music_player;    // Lock Screen > Music Player: the player on the lock screen while music is on
	int music_paused;    // the player stays while the music is paused
	int music_keep;      // music the power button stops is played again
	int music_colors;    // enum ColorFlow: the cover's colours on the player, or the whole lock screen
	int music_see_through; // on Everything, the lock screen's colour lets the picture show through a little
	int music_cache;     // each song's coverflow cover kept in COVER_CACHE_DIR, not made again
	int music_pulse;     // enum MusicPulse: an outline glows with the music (engram_kernel.skprx)
	int music_pulse_src; // enum PulseSource: what of the music it follows
	VisSettings vis;     // the visualizer
	int qm_cover;         // Quick Menu > Cover Art: the playing song's cover beside its title
	int qm_colors;        // Quick Menu > Color Flow: the quick menu coloured from the cover
	int qm_see_through;   // Quick Menu > Transparent Background
	int load_on;          // System > Loading Animations' switch
	int load_effect;      // its Animation: the one that plays (a LoadFx)
	int load_fx[LOAD_FX_COUNT]; // load_effect as switches, for loading.cpp (set from it)
	int load_speed;       // enum LoadSpeed
	int fluid_lock;       // Lock Screen > Fluid: smoke behind the clock
	int fluid_lock_grid;  // Lock Screen > Fluid's own Grid Size, Colors, Changing Colors, Idle Puffs, Fade
	int fluid_lock_colors;
	int fluid_lock_shift;
	int fluid_lock_puffs;
	int fluid_lock_fade;
	int fluid_lock_fps;   // Frame Rate: 0 30 fps, 1 60 fps
	int fluid_lock_game;  // While a Game Runs: 1 keeps the smoke going over a running game
	int fluid_lock_music; // React to Music: enum FluidMusic
	char font_file[FONT_NAME_MAX]; // Font > Live Area: a file in FONT_DIR, or empty for the system font
	// Font > Apps, one per FONT_APPS entry, and Font > Lock Screen, Status
	// Bar..., one per PLACE_KEYS entry: empty (or FONT_SYSTEM) for the system
	// font, FONT_SAME to follow the Live Area's, or a file in FONT_DIR.
	char app_font[17][FONT_NAME_MAX];
	char place_font[5][FONT_NAME_MAX];
};

// Keys in the config file, and in the Settings page's /CONFIG/ENGRAM namespace.
#define KEY_ENABLED "enabled"
#define KEY_RANDOM "random"
#define KEY_INTENSITY "intensity"
#define KEY_TILT "tilt"
#define KEY_FADE_OUT "fade_out"
#define KEY_DEPTH "depth"
#define KEY_DEPTH_STYLE "depth_style"
#define KEY_DEPTH_STRENGTH "depth_strength"
#define KEY_SHADOWS "shadows"
#define KEY_WALLPAPER "wallpaper"
#define KEY_SHADOW_DEPTH "shadow_depth"
#define KEY_SHADOW_LAYER "shadow_layer"
#define KEY_LAYOUT "layout"
#define KEY_LAYOUT_STRENGTH "layout_strength"
#define KEY_FOLDER_PLACE "folder_place"
#define KEY_FOLDER_LAYOUT "folder_layout"
#define KEY_FOLDER_STRENGTH "folder_strength"
#define KEY_APP_ENABLED "app_enabled"
#define KEY_APP_EFFECT "app_effect"
#define KEY_APP_INTENSITY "app_intensity"
#define KEY_APP_FADE_OUT "app_fade_out"
#define KEY_APP_FADE_IN "app_fade_in"
#define KEY_WALL_LAYER "wall_layer"
#define KEY_MUSIC "music_player"
#define KEY_MUSIC_PAUSED "music_paused"
#define KEY_MUSIC_KEEP "music_keep_playing"
#define KEY_MUSIC_COLORS "music_colors"
#define KEY_MUSIC_SEE_THROUGH "music_see_through"
#define KEY_MUSIC_CACHE "music_cover_cache"
#define KEY_MUSIC_PULSE "music_pulse"
#define KEY_MUSIC_PULSE_SRC "music_pulse_source"
#define KEY_VIS_PLACE "vis_place"
#define KEY_VIS_AUTOHIDE "vis_autohide"
#define KEY_VIS_STYLE "vis_style"
#define KEY_VIS_POINTS "vis_points"
#define KEY_VIS_BAR_SPACING "vis_bar_spacing"
#define KEY_VIS_BAR_RADIUS "vis_bar_radius"
#define KEY_VIS_LINE "vis_line_thickness"
#define KEY_VIS_COLOR "vis_color"
#define KEY_VIS_CUSTOM "vis_custom_color"
#define KEY_VIS_ALPHA "vis_alpha"
#define KEY_VIS_WATER "vis_water_level"
#define KEY_VIS_GAIN "vis_overall_gain"
#define KEY_VIS_SIRI_POS "vis_siri_position"
#define COVER_CACHE_DIR "ur0:data/engram/Coverflow"
#define KEY_QM_COVER "quick_cover"
#define KEY_QM_COLORS "quick_colors"
#define KEY_QM_SEE_THROUGH "quick_see_through"
#define KEY_LOAD "loading_anim"
#define KEY_LOAD_SPEED "loading_speed"
#define KEY_LOAD_EFFECT "loading_effect"
#define KEY_FLUID_LOCK "fluid_lock"
#define KEY_FLUID_LOCK_GRID "fluid_lock_grid"
#define KEY_FLUID_LOCK_COLORS "fluid_lock_colors"
#define KEY_FLUID_LOCK_SHIFT "fluid_lock_changing_colors"
#define KEY_FLUID_LOCK_PUFFS "fluid_lock_idle_puffs"
#define KEY_FLUID_LOCK_FADE "fluid_lock_fade"
#define KEY_FLUID_LOCK_FPS "fluid_lock_frame_rate"
#define FLUID_FPS_COUNT 2
#define KEY_FLUID_LOCK_GAME "fluid_lock_in_games"
#define KEY_FLUID_LOCK_MUSIC "fluid_lock_music"
// React to Music: Off, then what of the music the puffs follow, as PulseSource + 1.
enum FluidMusic { FLUID_MUSIC_OFF, FLUID_MUSIC_BASS, FLUID_MUSIC_LOUDNESS, FLUID_MUSIC_FREQUENCY, FLUID_MUSIC_COUNT };
// The HD ones are a 64 x 36 flow carrying colour on a finer grid (fluid.cpp).
enum FluidGrid {
	FLUID_GRID_48,
	FLUID_GRID_64,
	FLUID_GRID_96,
	FLUID_GRID_128,
	FLUID_GRID_HD160,
	FLUID_GRID_HD192,
	FLUID_GRID_HD256,
	FLUID_GRID_HD320, // HD 384 x 216 was taken out: SceShell crashed with it on 3.60
	FLUID_LOCK_GRID_COUNT
};
enum FluidColors { FLUID_RAINBOW, FLUID_OCEAN, FLUID_EMBER, FLUID_SMOKE, FLUID_COLORS_COUNT };
#define FLUID_FADE_COUNT 3
enum FluidPlace { FLUID_LOCK, FLUID_PLACES }; // the lock screen only: the Live Area's went after the sixth test build
extern const char *const LOAD_KEYS[LOAD_FX_COUNT];
extern const char *const LOAD_NAMES[LOAD_FX_COUNT];
#define KEY_FONT_FILE "font_file" // a string, not an int: the font's file name
#define KEY_FONT "font"           // Settings' Home Screen font list: its index into the fonts found
#define KEY_ENGRAM_ON "engram_on" // Settings' top switch: on while DISABLED_PATH doesn't exist (not in the config)
#define KEY_LOGGING "logging"     // Settings' Logging switch: on while NOLOG_PATH doesn't exist (not in the config)
#define KEY_APP_FONT "font_"      // + an app's first title id: its font, a string in the config file
#define SHADOW_DEPTH_DEFAULT 16
#define SHADOW_DEPTH_MAX 400
extern const char *const EFFECT_KEYS[FX_COUNT];
extern const char *const EFFECT_NAMES[FX_COUNT];
extern const char *const EFFECT_HINTS[FX_COUNT];
// App Page Animation's Effect list, one at a time. Each page moves as one
// card, so the effects that move icons one by one across a page (Stairs,
// Cascade, Chomp) aren't offered, nor Stay Put: holding two whole pages still
// in the middle of the screen covered one with the other, and the screen no
// longer followed the swipe (1.1 test build). Vortex, which shrinks both pages
// into the middle of the screen while spinning them, Scatter, which flings them
// off in random directions, Card Flip and Blinds, which flip both pages in the
// middle of the screen, Hinge, which never landed cleanly, and Cube (Outside),
// Wave and Page Fade were taken out too: glitchy on whole pages (and a page's
// peelable background never fades). Random picks one per swipe.
#define APP_EFFECT_RANDOM -1
#define APP_EFFECT_COUNT 4
extern const int APP_EFFECT_CHOICES[APP_EFFECT_COUNT]; // an enum Effect, or APP_EFFECT_RANDOM
extern const char *const APP_EFFECT_NAMES[APP_EFFECT_COUNT];

// Font > Apps: the system apps that can have a font of their own. An app is
// matched by any of its title ids (a few run under two); its config key is
// KEY_APP_FONT plus the first. Engram has to be loaded for the app (under its
// *NPXS section in ur0:tai/config.txt) to change its font. Panoramic Camera
// (NPXS10095) isn't one: with Engram loaded it stopped opening, with error
// C1-2569-2, before Engram logged anything (1.1 test, 2026-11-12).
#define FONT_APP_COUNT 17
struct FontApp {
	const char *name;
	const char *ids[2];
};
extern const FontApp FONT_APPS[FONT_APP_COUNT];
// Font's places: parts of SceShell with a font of their own (shell.cpp,
// Place fonts). The boot warning's isn't shown in Settings until Engram
// knows where it is.
// The biggest font a place takes. SceShell has little memory to spare: with a
// 3.4 MB status bar font (M PLUS Rounded) loaded beside three others, it
// crashed during boot twice (1.1 test, 2026-11-13), and with 735 KB of fonts
// read in (2026-11-17). 1 MB until 2.1.
#define PLACE_FONT_MAX (512 * 1024)
// What SceShell may hold of fonts read into its memory, all together: the
// Live Area's font and the place fonts read in (font.cpp, shell.cpp). The
// Live Area's font is read in whole, so it can be this big at most; past it
// the home screen keeps the system's font, and a place font isn't read in.
// SceShell's free memory blocks idle at 112 to 240 KB on a console with many
// icons, and running out of them crashes it (#9; 2026-12-09). With a 321 KB
// Live Area font (Pacifico), its biggest block idled at 112 KB and the wave
// and the bubbles' glass were lost (2026-12-09). At 128 KB, a 115 KB Live Area
// font (Press Start 2P) still took the biggest block from 240 KB to 112 and
// then 80 KB (2026-12-10), while one opened from its file (LIVE_AREA_FILE)
// left 240 KB. So 64 KB (128, 256 and 512 KB in earlier 2.1 test builds):
// bigger fonts are opened from their files. The boot warning's font isn't
// counted: it's freed once the warning's gone (shell.cpp, place_temp_step).
// With fonts trimmed to their Latin letters (installer/fonttrim.h), 128 KB of
// them in memory (116 KB: Press Start 2P, Ubuntu, Audiowide) left a biggest
// block of 128 KB, the wave and glass still fine (2026-12-10); 96 KB, with
// the biggest font always opened from its file (home_file_font), leaves more.
#define SHELL_FONT_BUDGET (96 * 1024)
// A place font up to this is read into SceShell's memory; a bigger one is
// opened from its file, which SceShell then holds open, and only one place
// may have one (shell.cpp, place_fonts): with three held open, SceShell's FTP
// server stopped taking connections and SceShell crashed minutes later, its
// memory blocks run out (2026-12-09; four, 2026-11-17).
#define PLACE_MEMORY_MAX SHELL_FONT_BUDGET
// A bigger Live Area font (up to PLACE_FONT_MAX) opened from its file by Paf's
// Latin slot (shell.cpp, shell_live_area_file). It was off for a day: both
// boots tried crashed SceShell about 11 s in (2026-12-09). Crash dumps taken
// later showed every crash at that moment was vitacompanion 1.10's network
// thread (a null read in SceShellSvc, from sceNetCtlInit while SceShell was
// still starting), not the fonts; vitacompanion 1.12 with a wait fixed it.
// Off, a Live Area font over SHELL_FONT_BUDGET leaves the system font.
#define LIVE_AREA_FILE 1
extern unsigned shell_font_bytes; // font.cpp: read into SceShell's memory so far
// The one home screen font opened from its file: the biggest of the Live
// Area's, lock screen's, status bar's and quick menu's fonts (each counted
// once, by what the home screen reads: font_home_path), always, so it takes
// none of SceShell's memory blocks; "" with none set. The others are read in
// while they fit in SHELL_FONT_BUDGET. *total gets all of them together.
// Set by shell.cpp before font_shell.
extern char shell_file_font[FONT_NAME_MAX];
const char *home_file_font(const struct Config *cfg, unsigned *total);
// The lock screen's font isn't in yet: Fluid waits for it (shell.cpp).
bool lock_font_waiting(void);
#define PLACE_COUNT 5
#define PLACES_SHOWN 5
enum PlaceId { PLACE_LOCK, PLACE_STATUS, PLACE_WARNING, PLACE_QUICK, PLACE_KEYBOARD };
extern const char *const PLACE_KEYS[PLACE_COUNT];  // "font_lock"...: config keys, file names
extern const char *const PLACE_NAMES[PLACE_COUNT]; // "Lock Screen"...
int place_key(const char *key);                    // the place a key is for, or -1
// Until 2026-11-16 an empty choice meant Same as Live Area, and the Live
// Area's font was SceShell's base font: it reached the boot warning, lock
// screen, status bar, quick menu, dialogs and keyboard, and every app left on
// Same (user report). Now nothing follows the Live Area unless it's set to.
#define FONT_SAME "same"     // follow the Live Area's font
#define FONT_SYSTEM "system" // the system's own font, as an empty choice is
static_assert(sizeof(((Config *)0)->app_font) / FONT_NAME_MAX == FONT_APP_COUNT, "Config::app_font is one per app");
static_assert(sizeof(((Config *)0)->place_font) / FONT_NAME_MAX == PLACE_COUNT, "Config::place_font is one per place");
int font_app_index(const char *title_id); // -1 if it isn't one of FONT_APPS
int font_app_key(const char *key);         // the app a KEY_APP_FONT key is for, or -1
// The font file app (an index into FONT_APPS, or -1) uses: its own choice,
// the Live Area's on Same as Live Area, or "" for the system font. An app
// that isn't one of FONT_APPS gets the system font.
const char *font_for_app(const Config *cfg, int app);
// The same for a place (enum PlaceId).
const char *font_for_place(const Config *cfg, int place);
// keys.cpp: Keyboard & Keypad's keys drawn in its font (ur0:data/engram/keys), or the
// system's again. Returns the keys drawn, 0 for the system's, < 0 if not made.
int keys_update(const Config *cfg);

void config_defaults(Config *cfg);
// Reads CONFIG_PATH over the defaults. Returns 0 if the file was read.
int config_load(Config *cfg);
int config_save(const Config *cfg);
// The value behind a key, or a pointer to it; NULL if the key isn't one of ours.
int *config_field(Config *cfg, const char *key);

// String helpers: there is no libc.
int str_len(const char *s);
bool str_eq(const char *a, const char *b);
bool str_starts(const char *s, const char *prefix);

// Appends to LOG_PATH, unless Logging is off (NOLOG_PATH exists).
void log_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// music.cpp: Lock Screen > Music Player. music_frame runs on SceShell's UI thread, every frame.
void music_start(void);
void music_stop(void);
void music_frame(bool enabled, bool when_paused, bool keep_playing, int color_mode, bool see_through, bool cache,
                 int pulse_mode, int pulse_source, const VisSettings *vis);
// The screen's off (music.cpp, from the kernel plugin, which sees the kernel turn
// touch off and on with the screen): SceShell's UI still runs, about 30 frames a
// second, with nothing to see. Engram's drawing rests then (Fluid's let go, the
// player and its covers, Color Flow, the visualizer, Loading, the home page),
// music held on or not, and comes back as the screen does. 0 without the kernel plugin.
extern volatile int engram_dark;
// Each frame: in the dark, asks the kernel plugin whether the screen's back (music.cpp).
void kernel_dark_poll(void);
// Quick Menu: the playing song's cover and Color Flow in the quick menu, every frame too.
void quickmenu_frame(bool cover_on, bool colors_on, bool see_through);
// System > Loading Animations (loading.cpp), each frame on SceShell's UI thread.
void loading_frame(bool on, const int *fx, int speed);
bool loading_first_stopped(void); // a loading animation SceShell started has stopped: at boot, the Live Area's
// Fluid (fluid.cpp): fluid_frame once a frame on SceShell's UI thread steps the
// simulation for the places shown last frame; each place's owner hands over its
// plane (a ui::Widget) every frame it's on screen with fluid_show.
struct Config;
void fluid_frame(const Config *cfg);
void fluid_show(int place, void *plane, bool on); // plane may be NULL: the place is up, without smoke
void lock_fluid_frame(bool on, bool in_games); // music.cpp: the lock screen's plane
float fluid_music_level(int source); // music.cpp: enum PulseSource, 0..1 against the song's own range, -1 with no music
void memory_survey(const char *when); // fluid.cpp: SceShell's spare memory, to the log (UI thread)
void loading_hooks_start(void); // SceShell's imports of BusyIndicator::Start and Stop, once Paf's loaded
void loading_hooks_stop(void);
// The scene with this id in Paf's on-screen lists (the Environment's), or NULL:
// a scene can stay drawn there after it has left its plugin's pages.
void *loading_scene_on_screen(uint32_t id); // a ui::Widget *
void loading_app_start(void); // in another system app: its loading animations
void loading_app_stop(void);
void log_recheck(void); // look at Logging's switch again on the next line, not up to a second later
bool file_exists(const char *path);
// The file a home screen place (or the Live Area in SceShell) reads for a font
// in FONT_DIR: its trimmed copy in FONT_TRIM_DIR when there is one at least as
// new as the font, else the font. True for the trimmed copy. *size gets its
// size when it's there (0 otherwise); size may be NULL.
bool font_home_path(const char *file, char *out, int len, unsigned *size);
void write_marker(const char *path);

// shell.cpp
int shell_start(void);
void shell_stop(void);
void shell_paf_loaded(void);      // font.cpp tells SceShell's half when Paf has loaded,
void shell_framework_ready(void); // and when its Framework is made
void shell_base_font_in(void);    // and that Paf got the Live Area's font in all four slots,
void shell_share_cjk_slots(void); // or the system font, with place fonts set
bool shell_live_area_file(const char *path); // or a Live Area font too big to read in: Paf opens its file

// settings.cpp
void settings_start(void);
void settings_stop(void);

// font.cpp: the Font category. Swaps the font Paf opens in this process for
// file (in FONT_DIR; "" keeps the system font); host is the process's main
// module, which loads Paf after Engram starts, or NULL for the main module.
void font_start(const char *file, const char *host);
// SceShell: the Live Area's font as Paf's base font (live_area_file), or with
// the system font and place fonts set (places), the shared Japanese font in the
// Hangul and Chinese slots. Either way shell_paf_loaded() and
// shell_framework_ready() get called.
void font_shell(const char *live_area_file, bool places);
void font_stop(void);
// Engram in one of FONT_APPS' apps: only the font.
void app_font_start(void);
bool font_name_ok(const char *name); // a plain file name ending .ttf, .otf or .pvf

// tai.cpp: Engram's lines under the Fonts > Apps apps in taiHEN's config.
// Settings: lists Engram under each app with a font, and takes it out from
// under the rest. Returns the lines changed, 0 if none, < 0 if it couldn't.
int tai_sync(const Config *cfg);
// SceShell's poll thread: reloads taiHEN's config after Settings changed it.
void tai_reload_check(void);
bool tai_lists_kernel_plugin(void); // engram_kernel.skprx in taiHEN's config
