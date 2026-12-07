/*
 * engram_kernel: what Engram needs from the kernel.
 *
 * Music with the screen off (a suspend from the power button becomes a screen
 * off while music plays), the music covers (cover.c), and Keyboard & Keypad
 * (the system's keyboard file served from Engram's copy). It writes a short
 * log of what it did.
 *
 * Its thread starts 20 s after boot, so a failure there can't stop the
 * console from booting; the keyboard's hook goes in as the module starts.
 *
 * Its log, ur0:data/engram/kernel_log.txt, is written only while Engram's
 * Logging switch is on (no ur0:data/engram/nolog), like Engram's own log.
 */

#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/threadmgr.h>
#include <psp2kern/kernel/sysroot.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/sysclib.h>
#include <psp2kern/kernel/sysmem/data_transfers.h>
#include <psp2kern/kernel/suspend.h>
#include <psp2kern/kernel/processmgr.h>
#include <psp2kern/io/fcntl.h>
#include <psp2kern/io/stat.h>
#include <psp2kern/power.h>
#include <psp2kern/ctrl.h>
#include <psp2kern/registrymgr.h>
#include <taihen.h>

int kscePowerRequestDisplayOn(void); /* in the stubs, not the header */
#include <stdarg.h>

#define REPORT "ur0:data/engram/kernel_log.txt"
#define NOLOG "ur0:data/engram/nolog"      /* Engram's Logging switch is off while it exists */
#define OLD_REPORT "ur0:data/engram/kernel_probe.txt" /* the test builds' name for it */

static char line[512];

static int logging_on(void) {
	SceIoStat st;
	return ksceIoGetstat(NOLOG, &st) < 0;
}

static void vsay(const char *fmt, va_list ap) {
	if (!logging_on())
		return;
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	if (n < 0)
		return;
	if (n > (int)sizeof(line) - 1)
		n = sizeof(line) - 1;
	SceUID fd = ksceIoOpen(REPORT, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
	if (fd < 0)
		return;
	ksceIoWrite(fd, line, n);
	ksceIoClose(fd);
}

static void say(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsay(fmt, ap);
	va_end(ap);
}

/* For cover.c: a line in the report. */
void kernel_log(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsay(fmt, ap);
	va_end(ap);
}

/*
 * What happens, noted where it happens (in hooks, where writing a file isn't
 * safe) and written later by the thread. A ring, with repeats of one note
 * folded into a count.
 */

#define NOTES_MAX 256
typedef struct { int kind, a, b, c, d, count; SceInt64 first, last; } Note;
static Note notes[NOTES_MAX];
static volatile int notes_head;  /* written by note() */
static int notes_tail;           /* read by the thread */
static volatile int notes_lost;

static void note4(int kind, int a, int b, int c, int d) {
	SceInt64 now = ksceKernelGetSystemTimeWide();
	int head = notes_head;
	if (head > notes_tail) {
		Note *prev = &notes[(head - 1) % NOTES_MAX];
		if (prev->kind == kind && prev->a == a && prev->b == b && prev->c == c && prev->d == d) {
			prev->count++;
			prev->last = now;
			return;
		}
	}
	if (head - notes_tail >= NOTES_MAX) {
		notes_lost++;
		return;
	}
	Note *n = &notes[head % NOTES_MAX];
	n->kind = kind;
	n->a = a;
	n->b = b;
	n->c = c;
	n->d = d;
	n->count = 1;
	n->first = n->last = now;
	notes_head = head + 1;
}

static void note(int kind, int a, int b) {
	note4(kind, a, b, 0, 0);
}

/*
 * ScePower's suspend and display on requests, hooked for the music hold below.
 */
#define POWER_USER_LIB   0x1082DA7F
#define POWER_DRIVER_LIB 0x1590166F
#define NID_SUSPEND      0xAC32C9CC
#define NID_DISPLAY_ON   0x3EA75C88

/*
 * Each request has one function behind both libraries (the hooks on each came
 * back with the same uid, and one call from SceShell was noted twice, probe
 * 2026-12-02), so one hook per request, on the app library, sees them all.
 */
#define HOOKS_MAX 4
static SceUID hook_uid[HOOKS_MAX];
static tai_hook_ref_t hook_ref[HOOKS_MAX];

/*
 * Music with the screen off.
 *
 * The power button doesn't turn the screen off: SceShell asks for a suspend,
 * which waits about 4 s for the system to be ready and then sleeps, music and
 * all (probe 2026-12-02). While Engram's Keep Playing When Screen Off is on,
 * that suspend becomes a screen off: the screen goes dark and the music plays
 * on. Engram says, through engram_kernel_music, whether music is playing.
 * Engram only reads the music while the lock screen is up, and the lock screen
 * comes up with the press, so the press holds the suspend for a moment
 * (HOLD_GRACE_US) for Engram to say; music not playing, or Engram not saying,
 * and the console sleeps after all, as it would have.
 *
 * Engram reports: MUSIC_OFF (the setting is off), MUSIC_UNKNOWN (on, music
 * not read: lock screen down), MUSIC_STOPPED (nothing loaded), MUSIC_PLAYING,
 * MUSIC_PAUSED (a song loaded, paused).
 *
 * Paused music holds the screen off too: from a real sleep, the Music app's
 * song didn't play again (2026-12-02). Paused, the console sleeps after all
 * when it's been paused as long as the system's own auto sleep setting.
 *
 * The hold ends when the screen comes back by any way: the power button (a
 * suspend asked for again), a display on asked for, the kernel turning touch
 * back on (it turns it off and on with the screen), or Engram saying the lock
 * screen is down. Without that, a hold left over from a screen that came back
 * another way put the console to sleep minutes later (2026-12-02).
 */
enum { MUSIC_OFF = -1, MUSIC_STOPPED = 0, MUSIC_PLAYING = 1, MUSIC_UNKNOWN = 2, MUSIC_PAUSED = 3 };
#define REPORT_FRESH_US (2 * 1000 * 1000)
#define HOLD_GRACE_US   (2500 * 1000)
#define QUIET_SLEEP_US  (3 * 1000 * 1000)
#define PAUSED_SLEEP_DEFAULT_S 1800
#define PAUSED_SLEEP_MIN_S     60

static volatile int music_report = MUSIC_OFF;
static volatile SceInt64 music_report_at, music_playing_at, music_loaded_at;
static volatile int holding;             /* the screen is off in place of a suspend */
static volatile SceInt64 holding_since;
static volatile int passing;             /* our own suspend: let it through */
static int paused_sleep_s = PAUSED_SLEEP_DEFAULT_S;

enum { NOTE_HOLD = 3, NOTE_MUSIC_REPORT };
enum { HOLD_START = 1, HOLD_WAKE, HOLD_SLEEP_AFTER_ALL, HOLD_SCREEN_BACK };

static void end_hold(const char *why) {
	(void)why;
	if (holding) {
		holding = 0;
		note(NOTE_HOLD, HOLD_SCREEN_BACK, 0);
	}
}

/* The system's auto sleep, in seconds (Settings > System > Power Save). */
static void read_paused_sleep(void) {
	int v = 0;
	if (ksceRegMgrGetKeyInt("/CONFIG/POWER_SAVING", "suspend_interval", &v) >= 0 && v > 0)
		paused_sleep_s = v < PAUSED_SLEEP_MIN_S ? PAUSED_SLEEP_MIN_S : v;
	else
		paused_sleep_s = PAUSED_SLEEP_DEFAULT_S;
}

static int music_reported_on(SceInt64 now) {
	return music_report != MUSIC_OFF && now - music_report_at < REPORT_FRESH_US;
}

/* A syscall, for Engram in SceShell. */
int engram_kernel_music(int state) {
	SceInt64 now = ksceKernelGetSystemTimeWide();
	if (state != music_report)
		note(NOTE_MUSIC_REPORT, state, 0);
	music_report = state;
	music_report_at = now;
	if (state == MUSIC_PLAYING)
		music_playing_at = now;
	if (state == MUSIC_PLAYING || state == MUSIC_PAUSED)
		music_loaded_at = now;
	if (state == MUSIC_UNKNOWN)
		end_hold("lock screen down"); /* someone's using the console */
	return holding;
}

static int on_suspend(void) {
	SceUID pid = ksceKernelGetProcessId();
	SceInt64 now = ksceKernelGetSystemTimeWide();
	if (!passing && pid == ksceKernelSysrootGetShellPid()) {
		if (holding) {
			/* The power button again, while the screen is off for music: on. */
			holding = 0;
			note(NOTE_HOLD, HOLD_WAKE, kscePowerRequestDisplayOn());
			return 0;
		}
		if (music_reported_on(now) && music_report != MUSIC_STOPPED) {
			read_paused_sleep();
			holding_since = now;
			holding = 1;
			note(NOTE_HOLD, HOLD_START, kscePowerRequestDisplayOff());
			return 0;
		}
	}
	return TAI_CONTINUE(int, hook_ref[0]);
}

static int on_display_on(void) {
	end_hold("display on");
	return TAI_CONTINUE(int, hook_ref[3]);
}

/* From the thread: while the screen is held off, is the music still there? */
static void check_hold(void) {
	if (!holding)
		return;
	SceInt64 now = ksceKernelGetSystemTimeWide();
	if (now - holding_since < HOLD_GRACE_US)
		return;
	int fresh = music_reported_on(now);
	if (fresh && music_report == MUSIC_PLAYING)
		return;
	/* Paused: as long as the system's auto sleep, from the last time it played
	 * (or from the screen going off). */
	SceInt64 played = music_playing_at > holding_since ? music_playing_at : holding_since;
	if (fresh && music_report == MUSIC_PAUSED && now - played < (SceInt64)paused_sleep_s * 1000 * 1000)
		return;
	/* Stopped, or a report missing for a moment: a few seconds' grace. */
	SceInt64 since = music_loaded_at > holding_since ? music_loaded_at : holding_since;
	if (music_report != MUSIC_PAUSED && now - since < QUIET_SLEEP_US && fresh)
		return;
	/* Nothing to keep the screen off for: the suspend it would have been. */
	holding = 0;
	passing = 1;
	/* Written now, not noted: the log stopped once while the screen was held
	 * off (2026-12-02), maybe in this very call. */
	say("%lld ms: music: not playing (report %d, %lld ms old): suspending after all...\n",
		now / 1000, music_report, (now - music_report_at) / 1000);
	int rc = kscePowerRequestSuspend();
	passing = 0;
	note(NOTE_HOLD, HOLD_SLEEP_AFTER_ALL, rc);
}

/*
 * Touch turned back on: the kernel turns it off and on with the screen, so
 * the screen's back and a music hold is over.
 */
#define TOUCH_DRIVER_LIB 0xA4A7DAFC
#define NID_TOUCH_SET_ENABLE_FLAG 0x328E38B0
static SceUID touch_uid = -1;
static tai_hook_ref_t touch_ref;

static int on_touch_enable(int a0, int a1, int a2, int a3) {
	if (a1 == 1)
		end_hold("touch on: the screen's back");
	return TAI_CONTINUE(int, touch_ref, a0, a1, a2, a3);
}

static void hook_touch(void) {
	touch_uid = taiHookFunctionExportForKernel(KERNEL_PID, &touch_ref, "SceTouch", TOUCH_DRIVER_LIB,
		NID_TOUCH_SET_ENABLE_FLAG, on_touch_enable);
	say("hook ksceTouchSetEnableFlag: 0x%08X\n", touch_uid);
}

/*
 * Keyboard & Keypad: the on-screen keyboard's keys are pictures in
 * vs0:vsh/shell/ime_plugin.rco (581 of them), not text, so no font reaches
 * them (key probes, 2026-12-03). While ur0:data/engram/keys/ime_plugin.rco is
 * there, every open of the system's file, by any process (SceShell, the apps,
 * the games' keyboards), opens that one instead: a copy of the system's with
 * the keys drawn again. No file, nothing changes. Only reads: an open for
 * writing gets the system's path as asked.
 *
 * Hooked as the module starts, so SceShell's first load is caught too, on
 * ksceIoOpenForPid, which every open goes through with the path already in
 * kernel memory (ioPlus hooks it the same way).
 */
#define KEYS_RCO "ur0:data/engram/keys/ime_plugin.rco"
#define NID_OPEN_FOR_PID 0xC3D34965
enum { NOTE_KEYS = 7 };
static SceUID keys_uid = -1;
static tai_hook_ref_t keys_ref;
static volatile int keys_on; /* KEYS_RCO is there: checked as the module starts, then every 2 s */

static int lower(int c) {
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* "vs0:" ... "ime_plugin.rco", any case, with or without a slash after the colon. */
static int is_ime_rco(const char *path) {
	static const char tail[] = "ime_plugin.rco";
	if (lower(path[0]) != 'v' || lower(path[1]) != 's' || path[2] != '0' || path[3] != ':')
		return 0;
	int n = 0;
	while (path[n] && n < 256)
		n++;
	int t = sizeof(tail) - 1;
	if (n < t + 4)
		return 0;
	for (int i = 0; i < t; i++)
		if (lower(path[n - t + i]) != tail[i])
			return 0;
	return path[n - t - 1] == '/';
}

/* The process making Engram's copy (Engram in Settings): it reads the
 * system's file itself, so its opens aren't sent to the copy. */
static volatile SceUID keys_maker = -1;

/* L and R held as the keyboard first loads (as SceShell starts): the
 * system's keys till the next boot, in case Engram's copy ever upsets it. */
static int keys_buttons_read, keys_skipped;

static int keys_skip(void) {
	if (!keys_buttons_read) {
		keys_buttons_read = 1;
		SceCtrlData pad;
		memset(&pad, 0, sizeof(pad));
		if (ksceCtrlPeekBufferPositive(0, &pad, 1) >= 0 &&
		    (pad.buttons & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) == (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) {
			keys_skipped = 1;
			note(NOTE_KEYS, -1, 0);
		}
	}
	return keys_skipped;
}

static SceUID on_open_for_pid(SceUID pid, const char *path, int flags, SceIoMode mode) {
	if (keys_on && path && pid != keys_maker && !(flags & SCE_O_WRONLY) && is_ime_rco(path) && !keys_skip()) {
		SceUID fd = TAI_CONTINUE(SceUID, keys_ref, pid, KEYS_RCO, flags, mode);
		if (fd >= 0)
			return fd;
	}
	return TAI_CONTINUE(SceUID, keys_ref, pid, path, flags, mode);
}

static int keys_file_there(void) {
	SceIoStat st;
	return ksceIoGetstat(KEYS_RCO, &st) >= 0 && st.st_size > 0;
}

/*
 * A syscall, for Engram making the keys (keys.cpp): KEYS_MAKING before it
 * reads the system's file, so the caller's opens get the system's; KEYS_DONE
 * after it's written or removed the copy, which is checked again now rather
 * than in 2 s. Returns KEYS_HOOKED (the open hook is in) | KEYS_SERVING.
 */
#define KEYS_MAKING  1
#define KEYS_DONE    2
#define KEYS_HOOKED  1
#define KEYS_SERVING 2
static int keys_file_there(void);
int engram_kernel_keys(int request) {
	if (request == KEYS_MAKING)
		keys_maker = ksceKernelGetProcessId();
	else if (request == KEYS_DONE) {
		keys_maker = -1;
		keys_on = keys_file_there();
	}
	return (keys_uid >= 0 ? KEYS_HOOKED : 0) | (keys_on ? KEYS_SERVING : 0);
}

static void hook_keys(void) {
	keys_on = keys_file_there();
	keys_uid = taiHookFunctionExportForKernel(KERNEL_PID, &keys_ref, "SceIofilemgr", TAI_ANY_LIBRARY,
		NID_OPEN_FOR_PID, on_open_for_pid);
}

/*
 * The music's loudness, for Engram's Music Pulse (a glow round an outline on
 * the lock screen). The music plays in SceShell, through sceAudioOutOutput on
 * a BGM port; each buffer it sends is measured here three ways, each the mean
 * of the samples' sizes, 0 to 32767: all of it (LEVEL_LOUD), its bass, below
 * about 150 Hz (LEVEL_BASS), and its highs, above about 3 kHz (LEVEL_HIGH).
 * Engram reads the loudest since its last read through engram_kernel_level.
 * Only SceShell's BGM ports, opened after this module starts (it starts
 * before SceShell), are measured; nothing is changed. Integers only: the
 * kernel has no floating point.
 */
#define AUDIO_USER_LIB      0x438BB957
#define NID_AUDIO_OUTPUT    0x02DB3F5F
#define NID_AUDIO_OPEN_PORT 0x5BC341E4
#define NID_AUDIO_RELEASE   0x69E2E6B5
#define AUDIO_PORT_BGM 1
#define AUDIO_PORTS 8
#define LEVEL_FRAMES 1024
#define LEVEL_FRESH_US (250 * 1000)
enum { NOTE_AUDIO = 8 };
static SceUID audio_uid[3] = {-1, -1, -1};
static tai_hook_ref_t audio_ref[3];
enum { LEVEL_LOUD, LEVEL_BASS, LEVEL_HIGH, LEVELS };
#define BASS_HZ 150
#define HIGH_HZ 3000
static volatile struct { int port, frames, channels, freq; } audio_port[AUDIO_PORTS];
static volatile int level_max[LEVELS] = {-1, -1, -1};
static int bass_a, bass_b, high_lp; /* the filters, sample to sample, 8 bits below the sample's */
/* The last buffer's samples, mono, for Engram's visualizer: two, so one's
 * always whole while the other's written. */
#define VIS_FRAMES LEVEL_FRAMES
static int16_t vis_buf[2][VIS_FRAMES];
static volatile int vis_cur = -1, vis_n, vis_rate;
static volatile SceInt64 level_at;
static int16_t level_buf[LEVEL_FRAMES * 2];
static volatile int level_busy;

static int on_audio_open(int type, int len, int freq, int mode) {
	int port = TAI_CONTINUE(int, audio_ref[1], type, len, freq, mode);
	if (port >= 0 && type == AUDIO_PORT_BGM && ksceKernelGetProcessId() == ksceKernelSysrootGetShellPid()) {
		for (int i = 0; i < AUDIO_PORTS; i++)
			if (audio_port[i].frames == 0) {
				audio_port[i].port = port;
				audio_port[i].channels = mode == 0 ? 1 : 2;
				audio_port[i].frames = len;
				audio_port[i].freq = freq;
				break;
			}
		note4(NOTE_AUDIO, port, len, freq, mode);
	}
	return port;
}

static int on_audio_release(int port) {
	if (ksceKernelGetProcessId() == ksceKernelSysrootGetShellPid())
		for (int i = 0; i < AUDIO_PORTS; i++)
			if (audio_port[i].frames && audio_port[i].port == port)
				audio_port[i].frames = 0;
	return TAI_CONTINUE(int, audio_ref[2], port);
}

static void measure(int port, const void *buf) {
	int frames = 0, channels = 0, freq = 48000;
	for (int i = 0; i < AUDIO_PORTS; i++)
		if (audio_port[i].frames && audio_port[i].port == port) {
			frames = audio_port[i].frames;
			channels = audio_port[i].channels;
			if (audio_port[i].freq > 0)
				freq = audio_port[i].freq;
			break;
		}
	if (frames <= 0)
		return;
	if (frames > LEVEL_FRAMES)
		frames = LEVEL_FRAMES;
	if (__sync_lock_test_and_set(&level_busy, 1))
		return; /* another buffer's being measured: this one's skipped */
	int n = frames * channels;
	if (ksceKernelCopyFromUser(level_buf, buf, n * 2) >= 0) {
		/* One-pole low passes, k/65536 each sample: about 2 pi f / rate. The
		 * bass two in a row, for a steeper fall above it; the highs what's
		 * left over a low pass at HIGH_HZ. */
		int kb = (int)(411775LL * BASS_HZ / freq), kh = (int)(411775LL * HIGH_HZ / freq);
		unsigned sum[LEVELS] = {0, 0, 0};
		int next = vis_cur == 0 ? 1 : 0;
		for (int f = 0; f < frames; f++) {
			int x = channels == 2 ? (level_buf[f * 2] + level_buf[f * 2 + 1]) / 2 : level_buf[f];
			vis_buf[next][f] = (int16_t)x;
			sum[LEVEL_LOUD] += x < 0 ? -x : x;
			int x8 = x * 256;
			bass_a += (int)(((long long)(x8 - bass_a) * kb) >> 16);
			bass_b += (int)(((long long)(bass_a - bass_b) * kb) >> 16);
			high_lp += (int)(((long long)(x8 - high_lp) * kh) >> 16);
			int b = bass_b / 256, h = (x8 - high_lp) / 256;
			sum[LEVEL_BASS] += b < 0 ? -b : b;
			sum[LEVEL_HIGH] += h < 0 ? -h : h;
		}
		vis_n = frames;
		vis_rate = freq;
		vis_cur = next;
		for (int k = 0; k < LEVELS; k++) {
			int level = (int)(sum[k] / (unsigned)frames);
			if (level > level_max[k])
				level_max[k] = level;
		}
		level_at = ksceKernelGetSystemTimeWide();
	}
	__sync_lock_release(&level_busy);
}

static int on_audio_output(int port, const void *buf) {
	if (buf && ksceKernelGetProcessId() == ksceKernelSysrootGetShellPid())
		measure(port, buf);
	return TAI_CONTINUE(int, audio_ref[0], port, buf);
}

/*
 * A syscall, for Engram: the music's loudness, 0 to 32767, measured as the
 * request says (LEVEL_LOUD, LEVEL_BASS or LEVEL_HIGH): the loudest buffer
 * since the last call for it (the last one again, if none since); -1 with no
 * music sent in the last LEVEL_FRESH_US.
 */
int engram_kernel_level(int request) {
	static int last[LEVELS];
	if (request < 0 || request >= LEVELS)
		request = LEVEL_LOUD;
	if (level_at == 0 || ksceKernelGetSystemTimeWide() - level_at > LEVEL_FRESH_US)
		return -1;
	int level = level_max[request];
	level_max[request] = -1;
	if (level < 0)
		return last[request];
	last[request] = level;
	return level;
}

/*
 * A syscall, for Engram's visualizer: the last buffer's samples, mono, up to
 * max of them, copied to Engram's buf. Returns how many | the rate / 100 << 16
 * (441 or 480); -1 with no music sent in the last LEVEL_FRESH_US.
 */
int engram_kernel_samples(void *buf, int max) {
	int cur = vis_cur;
	if (cur < 0 || ksceKernelGetSystemTimeWide() - level_at > LEVEL_FRESH_US)
		return -1;
	int n = vis_n;
	if (n > max)
		n = max;
	if (n <= 0 || !buf)
		return -1;
	if (ksceKernelCopyToUser(buf, vis_buf[cur], n * 2) < 0)
		return -2;
	return n | ((vis_rate / 100) << 16);
}

static void hook_audio(void) {
	static const struct { uint32_t nid; void *fn; } hooks[] = {
		{ NID_AUDIO_OUTPUT, on_audio_output },
		{ NID_AUDIO_OPEN_PORT, on_audio_open },
		{ NID_AUDIO_RELEASE, on_audio_release },
	};
	for (int i = 0; i < 3; i++)
		audio_uid[i] = taiHookFunctionExportForKernel(KERNEL_PID, &audio_ref[i], "SceAudio", AUDIO_USER_LIB,
			hooks[i].nid, hooks[i].fn);
}

static void hook_power(void) {
	static const struct { int slot; uint32_t lib, nid; void *fn; const char *name; } hooks[] = {
		{ 0, POWER_USER_LIB, NID_SUSPEND, on_suspend, "suspend" },
		{ 3, POWER_USER_LIB, NID_DISPLAY_ON, on_display_on, "display on" },
	};
	for (unsigned i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++) {
		int k = hooks[i].slot;
		hook_uid[k] = taiHookFunctionExportForKernel(KERNEL_PID, &hook_ref[k], "ScePower",
			hooks[i].lib, hooks[i].nid, hooks[i].fn);
		say("hook %s: 0x%08X\n", hooks[i].name, hook_uid[k]);
	}
}

static void write_notes(void) {
	while (notes_tail < notes_head) {
		Note *n = &notes[notes_tail % NOTES_MAX];
		int count = n->count;
		if (n->kind == NOTE_MUSIC_REPORT)
			say("%lld ms: Engram says the music is %s", n->first / 1000,
				n->a == MUSIC_PLAYING ? "playing" : n->a == MUSIC_STOPPED ? "stopped" :
				n->a == MUSIC_PAUSED ? "paused" :
				n->a == MUSIC_UNKNOWN ? "not read (lock screen down)" : "not its business (setting off)");
		else if (n->kind == NOTE_AUDIO)
			say("%lld ms: music audio: SceShell's BGM port %d opened, %d frames, %d Hz, mode %d",
				n->first / 1000, n->a, n->b, n->c, n->d);
		else if (n->kind == NOTE_KEYS)
			say("%lld ms: keyboard: L and R held: the system's keys till the next boot", n->first / 1000);
		else if (n->kind == NOTE_HOLD)
			say("%lld ms: music: %s (0x%08X)", n->first / 1000,
				n->a == HOLD_START ? "screen off in place of the suspend" :
				n->a == HOLD_WAKE ? "power button: screen on again" :
				n->a == HOLD_SCREEN_BACK ? "screen back on: hold over" : "nothing to hold for: suspending after all",
				n->b);
		else
			say("%lld ms: note %d (%d, %d)", n->first / 1000, n->kind, n->a, n->b);
		if (count > 1)
			say(", x%d until %lld ms\n", count, n->last / 1000);
		else
			say("\n");
		notes_tail++;
	}
	if (notes_lost) {
		say("(%d notes lost)\n", notes_lost);
		notes_lost = 0;
	}
}

static int kernel_thread(SceSize args, void *argp) {
	(void)args; (void)argp;
	ksceKernelDelayThread(20 * 1000 * 1000);

	ksceIoMkdir("ur0:data/engram", 0777);
	ksceIoRemove(OLD_REPORT);
	if (logging_on()) { /* a fresh log each boot */
		SceUID fd = ksceIoOpen(REPORT, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		if (fd >= 0)
			ksceIoClose(fd);
	}

	say("engram_kernel, firmware 0x%08X\n", ksceKernelSysrootGetSystemSwVersion());
	hook_power();
	hook_touch();
	say("music audio: hooks 0x%08X 0x%08X 0x%08X\n", audio_uid[0], audio_uid[1], audio_uid[2]);
	say("keyboard: open hook 0x%08X, %s\n", keys_uid,
		keys_on ? "serving " KEYS_RCO : "no " KEYS_RCO ": the system's keys");

	/* Write what was noted, every 2 s. */
	SceInt64 wrote_at = 0;
	for (;;) {
		ksceKernelDelayThread(250 * 1000);
		check_hold();
		SceInt64 now = ksceKernelGetSystemTimeWide();
		if (now - wrote_at < 2 * 1000 * 1000)
			continue;
		wrote_at = now;
		int was_on = keys_on;
		keys_on = keys_file_there();
		if (keys_on != was_on)
			say("%lld ms: keyboard: %s\n", now / 1000, keys_on ? "Engram's keys are back" : "the system's keys now");
		write_notes();
	}
	return 0;
}

int _start(SceSize, void *) __attribute__((weak, alias("module_start")));
int module_start(SceSize args, void *argp) {
	(void)args; (void)argp;
	hook_keys(); /* now, not in the thread: SceShell loads the keyboard as it starts */
	hook_audio(); /* and opens its music port */
	SceUID thid = ksceKernelCreateThread("EngramKernel", kernel_thread, 0x3C, 0x2000, 0, 0, NULL);
	if (thid >= 0)
		ksceKernelStartThread(thid, 0, NULL);
	return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize args, void *argp) {
	(void)args; (void)argp;
	return SCE_KERNEL_STOP_SUCCESS;
}
