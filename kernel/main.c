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
#include <psp2kern/kernel/rtc.h>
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
#define PREV_REPORT "ur0:data/engram/kernel_log.old.txt" /* the last boot's */

static char line[512];

/*
 * From the system's suspend event till its resume, this module's thread does
 * nothing at all: no file, no clock, no power request. People with only the
 * kernel plugin loaded (Engram itself off) had their Vitas reboot once asleep,
 * at once or a few minutes in, and not with it taken out (GitHub #7, #8,
 * 2026-12-08), while its thread looked at a file every 2 s, asleep or not.
 */
static volatile int suspending;

/*
 * No file is touched while the screen is off, either: not by the thread, not
 * by a log line. With only the suspend to go by, the thread could be partway
 * through a write as the system's storage went to sleep, and a restart (no
 * suspend event at all) turns the screen off and unmounts ur0: with the
 * thread still writing. Vitas with this module loaded died in sleep or in a
 * restart, and not with it taken out (2026-12-10). Lines said in the dark
 * wait in memory (dark_lines) and are written once the screen's back on.
 */
static volatile int screen_off; /* below, with the music hold */
static volatile int panel_dark;  /* the screen's brightness reads 0, with the hooks out (screen_dark, below) */
static int quiet(void) {
	return suspending || screen_off || panel_dark;
}

#define DARK_LINES 24
#define DARK_LINE_MAX 200
static char dark_lines[DARK_LINES][DARK_LINE_MAX];
static int dark_count, dark_dropped;

static int logging_on(void) {
	SceIoStat st;
	return ksceIoGetstat(NOLOG, &st) < 0;
}

static void write_line(const char *text, int n) {
	SceUID fd = ksceIoOpen(REPORT, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
	if (fd < 0)
		return;
	ksceIoWrite(fd, text, n);
	ksceIoClose(fd);
}

static void vsay(const char *fmt, va_list ap) {
	if (quiet()) {
		if (dark_count >= DARK_LINES) {
			dark_dropped++;
			return;
		}
		vsnprintf(dark_lines[dark_count], DARK_LINE_MAX, fmt, ap);
		dark_count++;
		return;
	}
	if (!logging_on())
		return;
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	if (n < 0)
		return;
	if (n > (int)sizeof(line) - 1)
		n = sizeof(line) - 1;
	write_line(line, n);
}

/* From the thread, with the screen back on: what was said in the dark. */
static void write_dark_lines(void) {
	if (!dark_count && !dark_dropped)
		return;
	int on = logging_on();
	for (int i = 0; i < dark_count && on; i++)
		write_line(dark_lines[i], strnlen(dark_lines[i], DARK_LINE_MAX));
	if (dark_dropped && on) {
		int n = snprintf(line, sizeof(line), "(%d lines from the dark lost)\n", dark_dropped);
		if (n > 0)
			write_line(line, n < (int)sizeof(line) ? n : (int)sizeof(line) - 1);
	}
	dark_count = 0;
	dark_dropped = 0;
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
 * all (probe 2026-12-02). While Engram's Keep Playing When Screen Off is on
 * and music is playing, that suspend becomes a screen off: the screen goes
 * dark and the music plays on. Playing means Engram says so (it reads the
 * music service while the lock screen is up), or SceShell's music has been
 * heard on its BGM port in the last AUDIBLE_US (from the home screen, where
 * Engram doesn't read the music). Anything else, paused included, and the
 * suspend goes through as it would have.
 *
 * Engram reports: MUSIC_OFF (the setting is off), MUSIC_UNKNOWN (on, music
 * not read: lock screen down), MUSIC_STOPPED (nothing loaded), MUSIC_PLAYING,
 * MUSIC_PAUSED (a song loaded, paused).
 *
 * When the music stops (nothing heard for QUIET_SLEEP_US), the hold ends with
 * the suspend it put off, asked for by Engram from SceShell (engram_kernel_music
 * returns HOLD_RC_SLEEP), the way SceShell asked for it. Asked for from this
 * module's own thread, it didn't sleep: SceShell stalled 0.7 s and ran on with
 * the screen dark for two hours, until the battery ran out (2.0, log of
 * 2026-12-08). If no suspend comes, or one comes and the console is still
 * awake SLEEP_WAIT_US later, the screen comes back on instead, so the console
 * is never left awake in the dark.
 *
 * 2.0 also held the screen off for paused music, for as long as the system's
 * auto sleep (30 minutes by default), which ended the same way: that's gone.
 *
 * The hold ends when the screen comes back by any way: the power button (a
 * suspend asked for again), a display on asked for, the kernel turning touch
 * back on (it turns it off and on with the screen), or Engram saying the lock
 * screen is down. Without that, a hold left over from a screen that came back
 * another way put the console to sleep minutes later (2026-12-02).
 */
enum { MUSIC_OFF = -1, MUSIC_STOPPED = 0, MUSIC_PLAYING = 1, MUSIC_UNKNOWN = 2, MUSIC_PAUSED = 3 };
/*
 * Engram 1.1 reads SceShell's own play state (in SceShell's memory, 3.65),
 * from any screen, and reports it with MUSIC_KNOWN added: MUSIC_KNOWN |
 * MUSIC_PLAYING / MUSIC_PAUSED / MUSIC_STOPPED with Keep Playing When Screen
 * Off on, MUSIC_KNOWN | MUSIC_NO_HOLD for music playing with it off (the
 * Music Pulse still hears it), MUSIC_OFF for anything else with it off.
 *
 * With such a report, this module's hooks (the audio, the suspend, display
 * on, touch, the system events) are in only while the music plays (and while
 * a hold they started is still ending): paused, stopped or no music, none of
 * them is there, and the console suspends and sleeps as if this module
 * weren't loaded (the user, 2026-12-10). An Engram that can't read the state
 * (another firmware's SceShell, or Engram 2.0) reports as before, without
 * MUSIC_KNOWN, and the hooks are in only while it says the music plays,
 * which it reads on the lock screen: kept in through every sleep, as 2.0
 * did, a 3.60 Vita rebooted out of a sleep with paused music (2026-12-10).
 */
#define MUSIC_KNOWN   0x10
#define MUSIC_NO_HOLD 4
#define REPORT_FRESH_US (2 * 1000 * 1000)
#define HOLD_GRACE_US   (2500 * 1000)
#define AUDIBLE_US      (1500 * 1000)
#define QUIET_SLEEP_US  (5 * 1000 * 1000)
#define SLEEP_WAIT_US   (15 * 1000 * 1000)

/*
 * Awake in the dark: the screen off, no music held, and the console still
 * awake DARK_AWAKE_US later. A suspend went through and the console came
 * back up with the screen off, or something kept it from sleeping: on
 * 2026-12-09 it ran so for four hours, till the battery was flat, with
 * vitacompanion's nosleep (a power lock, on at every boot) loaded. The
 * suspend is asked for again, by Engram from SceShell, the way the end of a
 * hold asks for it; awake in the dark once more, it's asked for again
 * DARK_AWAKE_US later.
 */
#define DARK_AWAKE_US   (2 * 60 * 1000 * 1000)

/* engram_kernel_music's return: bits */
#define HOLD_RC_HOLDING    1 /* the screen is off for the music */
#define HOLD_RC_SLEEP      2 /* the music's stopped: Engram, ask for the suspend */
#define HOLD_RC_SCREEN_OFF 4 /* the screen's off (hold or not): nothing to draw for */

static volatile int music_report = MUSIC_OFF;
static volatile SceInt64 music_report_at;
static volatile int holding;             /* the screen is off in place of a suspend */
static volatile SceInt64 holding_since, heard_at;
static volatile int sleep_asked;         /* the hold's over: the next suspend from SceShell goes through */
static volatile SceInt64 sleep_asked_at, sleep_passed_at;
static volatile int sleep_for_dark;      /* that suspend's asked for by the dark watch, not a hold */
static volatile int sleep_for_stop;      /* that suspend's asked for by the stop watch (check_stopped), not a hold */

/* The hooks that are in only while music plays (arm_hooks, below). */
static volatile int power_hooked;        /* suspend, display on, touch, system events */
static volatile int audio_hooked;        /* the audio output */
/* Threads inside one of those hooks: none may be, as one's taken out. */
static volatile int power_in_use, audio_in_use;
#define HOOK_IN()  __sync_fetch_and_add(&power_in_use, 1)
#define HOOK_OUT() __sync_fetch_and_sub(&power_in_use, 1)

/* The screen, as the kernel turns touch off and on with it (unknown: on):
 * screen_off is declared with quiet(), above. */
static volatile SceInt64 screen_off_since;
/* The last time the console came back from a sleep (the system's resume
 * event, or the wall clock jumping past the system's time), and how often. */
static volatile SceInt64 woke_at;
static volatile int wakes;
static SceInt64 dark_from;               /* the dark watch counts from here */
static int dark_asks;

enum { NOTE_HOLD = 3, NOTE_MUSIC_REPORT, NOTE_SCREEN = 9, NOTE_SLEEP, NOTE_RESUMED };
enum { HOLD_START = 1, HOLD_WAKE, HOLD_SLEEP_AFTER_ALL, HOLD_SCREEN_BACK, HOLD_SLEEP_PASSED, HOLD_NO_SLEEP,
       HOLD_PASSED };

static int music_audible(SceInt64 now); /* below, with the audio */
static void write_notes(void);

/* The screen's back on, or the console's back from sleep: nothing pending. */
static void end_hold(const char *why) {
	(void)why;
	if (holding || sleep_asked || sleep_passed_at) {
		holding = 0;
		sleep_asked = 0;
		sleep_passed_at = 0;
		sleep_for_dark = 0;
		sleep_for_stop = 0;
		note(NOTE_HOLD, HOLD_SCREEN_BACK, 0);
	}
}

static int music_reported_on(SceInt64 now) {
	return music_report != MUSIC_OFF && now - music_report_at < REPORT_FRESH_US;
}

/* The report is SceShell's own play state (see MUSIC_KNOWN). */
static int music_known(void) {
	int r = music_report;
	return r != MUSIC_OFF && (r & MUSIC_KNOWN);
}

/* Music playing now, with Keep Playing When Screen Off on. */
static int music_playing_now(SceInt64 now) {
	if (!music_reported_on(now))
		return 0;
	if (music_known())
		return music_report == (MUSIC_KNOWN | MUSIC_PLAYING);
	return music_report == MUSIC_PLAYING || music_audible(now);
}

/*
 * The screen's off, without a hook: the display's brightness, as its driver
 * reads it, is 0 (0x10000 at full on this OLED Vita). It followed the touch
 * hook's screen state at every change, and read 0 going into a sleep (screen
 * probe, 2026-12-10); the vblank count and the touch panel's sampling state
 * didn't change. The OLED's reader, or the LCD's on a Vita with an LCD, is
 * looked up by its NID; with neither (a PS TV) the screen's taken as on.
 * Used while the hooks are out; with them in, the touch hook says.
 */
typedef int (*BrightFn)(int *out);
static BrightFn bright_fn;
static int bright_looked;
int module_get_export_func(SceUID pid, const char *modname, uint32_t libnid, uint32_t funcnid, uintptr_t *func);

static void find_bright(void) {
	uintptr_t fn = 0;
	if (module_get_export_func(KERNEL_PID, "SceOled", 0x60C7478A, 0x43EF811A, &fn) >= 0 && fn)
		bright_fn = (BrightFn)fn;
	else if ((fn = 0, module_get_export_func(KERNEL_PID, "SceLcd", 0xFA916D71, 0x3A6D6AC3, &fn)) >= 0 && fn)
		bright_fn = (BrightFn)fn;
	bright_looked = 1;
}

static int screen_dark(void) {
	if (power_hooked)
		return screen_off;
	if (!bright_looked || !bright_fn)
		return 0;
	int out = 0; /* a place to write to, in case it takes one */
	return bright_fn(&out) == 0;
}

/* A syscall, for Engram in SceShell. */
int engram_kernel_music(int state) {
	SceInt64 now = ksceKernelGetSystemTimeWide();
	if (state != music_report)
		note(NOTE_MUSIC_REPORT, state, 0);
	music_report = state;
	music_report_at = now;
	if (state == MUSIC_UNKNOWN && power_hooked) {
		/* Lock screen down: someone's using the console. Not in the hold's
		 * first moments, while the lock screen's still coming up. */
		if (holding && now - holding_since < HOLD_GRACE_US)
			return HOLD_RC_HOLDING;
		int was_holding = holding;
		end_hold("lock screen down");
		/* The screen's on already, if someone's using it; if it isn't, it
		 * must be, rather than the console left awake in the dark. */
		if (was_holding)
			kscePowerRequestDisplayOn();
	}
	return (holding ? HOLD_RC_HOLDING : 0) | (sleep_asked ? HOLD_RC_SLEEP : 0) |
	       (screen_dark() ? HOLD_RC_SCREEN_OFF : 0);
}

static int on_suspend_counted(void);
static int on_suspend(void) {
	HOOK_IN();
	int rc = on_suspend_counted();
	HOOK_OUT();
	return rc;
}

static int on_suspend_counted(void) {
	SceUID pid = ksceKernelGetProcessId();
	SceInt64 now = ksceKernelGetSystemTimeWide();
	if (pid == ksceKernelSysrootGetShellPid()) {
		if (sleep_asked) {
			/* The suspend the hold put off, asked for again: through it goes. */
			sleep_asked = 0;
			sleep_passed_at = now;
			note(NOTE_HOLD, HOLD_SLEEP_PASSED, 0);
		} else if (holding) {
			/* The power button again, while the screen is off for music: on. */
			holding = 0;
			note(NOTE_HOLD, HOLD_WAKE, kscePowerRequestDisplayOn());
			return 0;
		} else if (music_playing_now(now)) {
			holding_since = now;
			heard_at = now;
			sleep_passed_at = 0;
			holding = 1;
			note(NOTE_HOLD, HOLD_START, kscePowerRequestDisplayOff());
			return 0;
		} else {
			/* Through, as it would have gone: noted, so a console found
			 * awake later shows what it was asked to do. */
			note(NOTE_HOLD, HOLD_PASSED, music_report);
		}
	}
	return TAI_CONTINUE(int, hook_ref[0]);
}

static int on_display_on(void) {
	HOOK_IN();
	end_hold("display on");
	int rc = TAI_CONTINUE(int, hook_ref[3]);
	HOOK_OUT();
	return rc;
}

/* From the thread, every 250 ms. */
/* Awake in the dark (see DARK_AWAKE_US): the suspend asked for again. */
static void check_dark(SceInt64 now) {
	if (!screen_off) {
		dark_from = now;
		return;
	}
	/* Only with a song in the Music app, playing or paused (the user's
	 * call, 2026-12-09), and none of it heard: music heard with the screen
	 * off and not held is left to play. */
	if (!music_reported_on(now) || (music_report != MUSIC_PLAYING && music_report != MUSIC_PAUSED) ||
	    music_audible(now)) {
		dark_from = now;
		return;
	}
	SceInt64 from = dark_from;
	if (screen_off_since > from)
		from = screen_off_since;
	if (woke_at > from)
		from = woke_at;
	if (now - from < DARK_AWAKE_US)
		return;
	dark_asks++;
	sleep_for_dark = 1;
	sleep_asked_at = now;
	sleep_asked = 1;
	dark_from = now;
	say("%lld ms: dark: awake with the screen off for %lld s, none heard (report %d): asking Engram for the suspend (%d)\n",
		now / 1000, (now - from) / 1000000, music_report, dark_asks);
}

/*
 * The stop watch: the music stopped, or a song's paused, with the screen off
 * and no hold. On 3.60 the power button never reaches the suspend hook: the
 * screen went off with the music playing on and no hold began, so when the
 * music paused nothing asked for the sleep, and the console stayed awake in
 * the dark till the power button, 44 to 125 s (3.60 log, 2026-12-10). A song
 * left paused with the screen off didn't sleep either, hooks out. So with
 * SceShell's own play state read: the screen dark QUIET_SLEEP_US, the music
 * not playing for as long, and a song paused, or one played while the screen
 * was dark or just before: Engram's asked for the suspend, as at the end of
 * a hold. Once a dark spell. The hooks aren't needed for it: a suspend the
 * hook sees with no hold and nothing playing goes through.
 */
static SceInt64 played_at;      /* the music last played (SceShell's own state) */
static SceInt64 dark_seen_from; /* the screen's been dark since (0: lit) */
static int stop_asked;          /* asked this dark spell */

static void check_stopped(SceInt64 now) {
	int fresh = music_reported_on(now), r = music_report;
	int known = fresh && music_known(), st = r & 0xF;
	if (known && (st == MUSIC_PLAYING || st == MUSIC_NO_HOLD))
		played_at = now;
	if (!screen_dark()) {
		dark_seen_from = 0;
		stop_asked = 0;
		return;
	}
	if (!dark_seen_from || woke_at > dark_seen_from) {
		dark_seen_from = now; /* from here, or from the wake */
		stop_asked = 0;
	}
	if (stop_asked || holding || sleep_asked || sleep_passed_at || !known)
		return;
	if (st != MUSIC_PAUSED && st != MUSIC_STOPPED)
		return;
	if (now - dark_seen_from < QUIET_SLEEP_US || (played_at && now - played_at < QUIET_SLEEP_US))
		return;
	if (st == MUSIC_STOPPED && (!played_at || played_at < dark_seen_from - QUIET_SLEEP_US))
		return; /* nothing played this dark spell: the system's own sleep */
	stop_asked = 1;
	sleep_for_stop = 1;
	sleep_asked_at = now;
	sleep_asked = 1;
	say("%lld ms: music: %s with the screen off %lld s, no hold (report 0x%X): asking Engram for the suspend\n",
		now / 1000, st == MUSIC_PAUSED ? "paused" : "stopped", (now - dark_seen_from) / 1000000, r);
}

static void check_hold(void) {
	SceInt64 now = ksceKernelGetSystemTimeWide();
	check_stopped(now);
	if (sleep_asked && sleep_for_stop && !screen_dark()) {
		/* The screen's back before the sleep: someone's using it. */
		sleep_asked = 0;
		sleep_for_stop = 0;
		say("%lld ms: music: the screen's back on: no suspend\n", now / 1000);
		return;
	}
	if (sleep_asked || sleep_passed_at) {
		SceInt64 since = sleep_asked ? sleep_asked_at : sleep_passed_at;
		if (wakes && woke_at > since) {
			/* It slept and it's back (3.60's suspend goes past the hook,
			 * so it's seen by the wall clock, asked or not); with the
			 * screen still off, the dark watch takes it from here. */
			say("%lld ms: %s: slept as asked, and woke\n", now / 1000,
				sleep_for_dark ? "dark" : "music");
			sleep_asked = 0;
			sleep_passed_at = 0;
			sleep_for_dark = 0;
			sleep_for_stop = 0;
			dark_from = now;
			return;
		}
		if (now - since < SLEEP_WAIT_US)
			return;
		int asked = sleep_asked, dark = sleep_for_dark;
		sleep_asked = 0;
		sleep_passed_at = 0;
		sleep_for_dark = 0;
		sleep_for_stop = 0;
		/* No suspend asked for (2.0's Engram doesn't ask), or one went
		 * through and the console never slept: the screen comes back on,
		 * rather than leave the console awake in the dark. Back from a real
		 * sleep by the power button, touch coming on has already ended this. */
		dark_from = now;
		say("%lld ms: %s: %s: screen on\n", now / 1000, dark ? "dark" : "music",
			asked ? "no suspend asked for (is Engram running?)" : "the suspend went through, but the console's still awake");
		note(NOTE_HOLD, HOLD_NO_SLEEP, kscePowerRequestDisplayOn());
		return;
	}
	if (!holding) {
		check_dark(now);
		return;
	}
	if (now - holding_since < HOLD_GRACE_US)
		return;
	if (music_playing_now(now)) {
		heard_at = now;
		return;
	}
	/* Quiet for a few seconds (not a gap between songs): the suspend it would
	 * have been, asked for by Engram in SceShell. */
	SceInt64 since = heard_at > holding_since ? heard_at : holding_since;
	if (now - since < QUIET_SLEEP_US)
		return;
	holding = 0;
	sleep_asked_at = now;
	sleep_asked = 1;
	say("%lld ms: music: stopped (report %d, %lld ms old): asking Engram for the suspend\n",
		now / 1000, music_report, (now - music_report_at) / 1000);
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
	HOOK_IN();
	if (a1 == 1) {
		if (screen_off)
			note(NOTE_SCREEN, 1, 0);
		screen_off = 0;
		suspending = 0; /* the screen's back: awake, resume event seen or not */
		end_hold("touch on: the screen's back");
	} else if (a1 == 0 && !screen_off) {
		screen_off_since = ksceKernelGetSystemTimeWide();
		screen_off = 1;
		note(NOTE_SCREEN, 0, 0);
	}
	int rc = TAI_CONTINUE(int, touch_ref, a0, a1, a2, a3);
	HOOK_OUT();
	return rc;
}

/*
 * The system's suspend and resume events: a resume is the console back from
 * a sleep, whichever way it woke (the power button, or something that leaves
 * the screen off).
 */
/* One sleep is a few hundred events; the log gets one line for the suspend's
 * (how many, the last) as the resume starts, and one for the resume's once its
 * last comes, or 15 s after the latest (the thread). On every sleep so far the
 * suspend's last was 0x4000 and the resume's 0x400000, with 2.5 to 6.5 s
 * between 0x40000 and 0x100000 (2026-12-09). */
#define SUSPEND_LAST_USUAL 0x4000
#define RESUME_LAST_USUAL  0x400000
static volatile int sleep_steps, sleep_last_id, sleep_from_ms;
static volatile int resume_steps, resume_last_id, resume_from_ms;
static volatile SceInt64 resume_last_at, sysevent_at;

static int on_sysevent(int resume, int eventid, void *args, void *opt) {
	(void)args; (void)opt;
	HOOK_IN();
	SceInt64 now = ksceKernelGetSystemTimeWide();
	sysevent_at = now;
	if (resume) {
		if (suspending) { /* the first of this resume's */
			note4(NOTE_SLEEP, sleep_steps, sleep_last_id, sleep_from_ms, eventid);
			woke_at = now;
			wakes++;
			resume_steps = 0;
			resume_from_ms = (int)(now / 1000);
		}
		suspending = 0;
		resume_steps++;
		resume_last_id = eventid;
		resume_last_at = now;
	} else {
		if (!suspending) { /* the first of this suspend's */
			sleep_steps = 0;
			sleep_from_ms = (int)(now / 1000);
		}
		suspending = 1;
		sleep_steps++;
		sleep_last_id = eventid;
	}
	HOOK_OUT();
	return 0;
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
/* KEYS_RCO is there: checked as the module starts, and each time Engram makes
 * or removes it (engram_kernel_keys). Not looked at on a timer: that kept a
 * file being looked at every 2 s, asleep or not (2026-12-09); a file gone
 * behind Engram's back opens as nothing, and the system's keys are used. */
static volatile int keys_on;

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
static void hook_keys(void);
int engram_kernel_keys(int request) {
	if (request == KEYS_MAKING)
		keys_maker = ksceKernelGetProcessId();
	else if (request == KEYS_DONE) {
		keys_maker = -1;
		hook_keys();
	}
	return (keys_uid >= 0 ? KEYS_HOOKED : 0) | (keys_on ? KEYS_SERVING : 0);
}

/* Only with Engram's copy there (a keyboard font set): no copy, no hook. Put
 * in as the module starts, or when Engram makes the copy; once in, it stays
 * till the next boot (an open goes through it every moment, so it's never
 * taken out under one), passing every open on as asked once the copy's gone. */
static void hook_keys(void) {
	keys_on = keys_file_there();
	if (!keys_on || keys_uid >= 0)
		return;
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
 * Only SceShell's BGM port is measured; nothing is changed. Integers only:
 * the kernel has no floating point.
 *
 * The output hook is in only while the music plays (arm_hooks). Its port
 * isn't seen opening, so it's taken as SceShell's always was (17 opens in
 * the logs, 2026-12-10): BGM port 256, 2048 frames, stereo, 44100 or 48000
 * Hz; the rate is told from how often a buffer comes (each output call waits
 * for the one before to play).
 */
#define AUDIO_USER_LIB      0x438BB957
#define NID_AUDIO_OUTPUT    0x02DB3F5F
#define SHELL_BGM_FRAMES 2048
#define LEVEL_FRAMES 1024
#define LEVEL_FRESH_US (250 * 1000)
static SceUID audio_uid = -1;
static tai_hook_ref_t audio_ref;
static volatile SceInt64 audio_call_at; /* any process's last output, through the hook */
enum { LEVEL_LOUD, LEVEL_BASS, LEVEL_HIGH, LEVELS };
#define BASS_HZ 150
#define HIGH_HZ 3000
/* The rate: buffers counted from rate_from (after the first few, which fill
 * the system's queue faster than they play). */
#define RATE_SKIP 4
#define RATE_SPAN 16
static int rate_port = -1, rate_count, shell_freq = 44100;
static SceInt64 rate_from, rate_last;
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

/* A BGM port: 0x100 and up (SceShell's music was 256 in every log). */
static int is_bgm_port(int port) {
	return (port >> 8) == 1;
}

/* SceShell's rate, from how often its buffers come. */
static void count_rate(int port, SceInt64 now) {
	if (port != rate_port || now - rate_last > 200 * 1000) {
		rate_port = port;
		rate_count = 0;
	}
	rate_last = now;
	if (++rate_count == RATE_SKIP)
		rate_from = now;
	if (rate_count == RATE_SKIP + RATE_SPAN) {
		SceInt64 each = (now - rate_from) / RATE_SPAN; /* 46440 us at 44100 Hz, 42667 at 48000 */
		shell_freq = each > 0 && each < 44500 ? 48000 : 44100;
		rate_count = RATE_SKIP;
		rate_from = now;
	}
}

static void measure(const void *buf) {
	int frames = LEVEL_FRAMES, channels = 2, freq = shell_freq;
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
	__sync_fetch_and_add(&audio_in_use, 1);
	SceInt64 now = ksceKernelGetSystemTimeWide();
	audio_call_at = now;
	if (buf && is_bgm_port(port) && ksceKernelGetProcessId() == ksceKernelSysrootGetShellPid()) {
		count_rate(port, now);
		measure(buf);
	}
	int rc = TAI_CONTINUE(int, audio_ref, port, buf);
	__sync_fetch_and_sub(&audio_in_use, 1);
	return rc;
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

/* SceShell's music heard on its BGM port in the last AUDIBLE_US. */
static int music_audible(SceInt64 now) {
	return level_at != 0 && now - level_at < AUDIBLE_US;
}

/*
 * The hooks that are in only while the music plays: put in as Engram says
 * it plays, taken out UNHOOK_AFTER_US after it stops playing (a pause
 * between two taps, a skip), from this module's thread, never during a
 * suspend or a resume, and only with no thread inside them.
 */
#define UNHOOK_AFTER_US   (3 * 1000 * 1000)
#define RESUME_SETTLE_US  (10 * 1000 * 1000) /* after the system's last suspend or resume event */
#define AUDIO_IDLE_US     (1000 * 1000)      /* no output at all for this long (the port's closed) */
#define AUDIO_GIVE_UP_US  (30 * 1000 * 1000) /* or output still coming this long after: out anyway */
int ksceKernelUnregisterSysEventHandler(SceUID uid); /* in the stubs, not the header */
static SceUID sysevent_uid = -1;
static SceInt64 audio_unwanted_from, power_unwanted_from;

static void hook_audio(void) {
	audio_uid = taiHookFunctionExportForKernel(KERNEL_PID, &audio_ref, "SceAudio", AUDIO_USER_LIB,
		NID_AUDIO_OUTPUT, on_audio_output);
	audio_hooked = audio_uid >= 0;
	rate_port = -1;
}

static int unhook_audio(void) {
	int rc = audio_uid >= 0 ? taiHookReleaseForKernel(audio_uid, audio_ref) : 0;
	audio_uid = -1;
	audio_hooked = 0;
	return rc;
}

static void hook_power(void) {
	static const struct { int slot; uint32_t lib, nid; void *fn; } hooks[] = {
		{ 0, POWER_USER_LIB, NID_SUSPEND, on_suspend },
		{ 3, POWER_USER_LIB, NID_DISPLAY_ON, on_display_on },
	};
	for (unsigned i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++) {
		int k = hooks[i].slot;
		hook_uid[k] = taiHookFunctionExportForKernel(KERNEL_PID, &hook_ref[k], "ScePower",
			hooks[i].lib, hooks[i].nid, hooks[i].fn);
	}
	touch_uid = taiHookFunctionExportForKernel(KERNEL_PID, &touch_ref, "SceTouch", TOUCH_DRIVER_LIB,
		NID_TOUCH_SET_ENABLE_FLAG, on_touch_enable);
	sysevent_uid = ksceKernelRegisterSysEventHandler("zz_engram_sysevent", on_sysevent, NULL);
	power_hooked = 1;
}

static void unhook_power(void) {
	power_hooked = 0;
	for (int k = 0; k < HOOKS_MAX; k++)
		if (hook_uid[k] > 0) {
			taiHookReleaseForKernel(hook_uid[k], hook_ref[k]);
			hook_uid[k] = 0;
		}
	if (touch_uid >= 0)
		taiHookReleaseForKernel(touch_uid, touch_ref);
	touch_uid = -1;
	if (sysevent_uid >= 0)
		ksceKernelUnregisterSysEventHandler(sysevent_uid);
	sysevent_uid = -1;
	/* Nothing's watched now: the screen as on, nothing pending. */
	screen_off = 0;
	suspending = 0;
	holding = 0;
	sleep_asked = 0;
	sleep_passed_at = 0;
	sleep_for_dark = 0;
	sleep_for_stop = 0;
}

/* From the thread, every 250 ms, not while suspending. */
static void arm_hooks(SceInt64 now) {
	int fresh = music_reported_on(now), r = music_report;
	int known = fresh && music_known();
	/* An Engram that can't read SceShell's state: in while the lock screen's
	 * read says the music plays. */
	int legacy = fresh && !known && r == MUSIC_PLAYING;
	int want_audio = legacy || (known && (r == (MUSIC_KNOWN | MUSIC_PLAYING) || r == (MUSIC_KNOWN | MUSIC_NO_HOLD)));
	int want_power = legacy || (known && r == (MUSIC_KNOWN | MUSIC_PLAYING)) || holding ||
	                 (sleep_asked && !sleep_for_stop) || sleep_passed_at;

	if (want_audio) {
		audio_unwanted_from = 0;
		if (!audio_hooked) {
			hook_audio();
			say("%lld ms: music playing (report 0x%X): audio hook in 0x%08X\n", now / 1000, r, audio_uid);
		}
	} else if (audio_hooked) {
		if (!audio_unwanted_from)
			audio_unwanted_from = now;
		if (now - audio_unwanted_from >= UNHOOK_AFTER_US && !audio_in_use &&
		    (now - audio_call_at >= AUDIO_IDLE_US || now - audio_unwanted_from >= AUDIO_GIVE_UP_US)) {
			int rc = unhook_audio();
			say("%lld ms: music not playing (report 0x%X): audio hook out 0x%08X\n", now / 1000, r, rc);
		}
	}

	if (want_power) {
		power_unwanted_from = 0;
		if (!power_hooked) {
			hook_power();
			say("%lld ms: music playing (report 0x%X): suspend 0x%08X, display on 0x%08X, touch 0x%08X, "
				"system events 0x%08X in\n", now / 1000, r, hook_uid[0], hook_uid[3], touch_uid, sysevent_uid);
		}
	} else if (power_hooked) {
		if (!power_unwanted_from)
			power_unwanted_from = now;
		if (now - power_unwanted_from >= UNHOOK_AFTER_US && !power_in_use && !suspending && !resume_steps &&
		    (!sysevent_at || now - sysevent_at >= RESUME_SETTLE_US)) {
			write_notes(); /* what the hooks noted, before they go */
			unhook_power();
			say("%lld ms: music not playing (report 0x%X): power hooks out: the system's own sleep\n",
				now / 1000, r);
		}
	}
}

static void write_notes(void) {
	if (quiet())
		return; /* the notes wait in their ring till the screen's back */
	while (notes_tail < notes_head) {
		Note *n = &notes[notes_tail % NOTES_MAX];
		int count = n->count;
		if (n->kind == NOTE_MUSIC_REPORT)
		{
			int known = n->a != MUSIC_OFF && (n->a & MUSIC_KNOWN), st = known ? n->a & 0xF : n->a;
			say("%lld ms: Engram says the music is %s%s", n->first / 1000,
				n->a == MUSIC_OFF ? "not its business (setting off)" :
				st == MUSIC_PLAYING ? "playing" : st == MUSIC_STOPPED ? "stopped" :
				st == MUSIC_PAUSED ? "paused" : st == MUSIC_NO_HOLD && known ? "playing (setting off: no hold)" :
				st == MUSIC_UNKNOWN ? "not read (lock screen down)" : "?",
				known ? " (SceShell's own state)" : "");
		}
		else if (n->kind == NOTE_KEYS)
			say("%lld ms: keyboard: L and R held: the system's keys till the next boot", n->first / 1000);
		else if (n->kind == NOTE_HOLD && n->a == HOLD_PASSED)
			say("%lld ms: a suspend from SceShell: through (music report %d)", n->first / 1000, n->b);
		else if (n->kind == NOTE_SCREEN)
			say("%lld ms: screen %s", n->first / 1000, n->a ? "on" : "off");
		else if (n->kind == NOTE_SLEEP)
			say("%d ms: asleep: %d suspend steps, the last 0x%X%s; waking at %lld ms (0x%X)", n->c, n->a, n->b,
				n->b == SUSPEND_LAST_USUAL ? "" : " (not the usual last)", n->first / 1000, n->d);
		else if (n->kind == NOTE_RESUMED)
			say("%d ms: awake: %d resume steps to %d ms, the last 0x%X%s", n->c, n->a, n->d, n->b,
				n->b == RESUME_LAST_USUAL ? "" : " (not the usual last)");
		else if (n->kind == NOTE_HOLD)
			say("%lld ms: music: %s (0x%08X)", n->first / 1000,
				n->a == HOLD_START ? "screen off in place of the suspend" :
				n->a == HOLD_WAKE ? "power button: screen on again" :
				n->a == HOLD_SCREEN_BACK ? "screen back on: hold over" :
				n->a == HOLD_SLEEP_PASSED ? "the suspend asked for after the music stopped: going through" :
				n->a == HOLD_NO_SLEEP ? "no sleep after the music stopped: screen on" : "hold",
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

/* The wall clock, in microseconds (0 if it can't be read). */
static SceInt64 wall_us(void) {
	SceRtcTick t;
	if (ksceRtcGetCurrentTick(&t) < 0)
		return 0;
	return (SceInt64)t.tick;
}

static void say_clock(SceInt64 now, const char *what) {
	SceDateTime d;
	if (ksceRtcGetCurrentClockLocalTime(&d) < 0)
		return;
	say("%lld ms: %s at %02d:%02d:%02d, battery %d%%%s\n", now / 1000, what, d.hour, d.minute, d.second,
		kscePowerGetBatteryLifePercent(), kscePowerIsBatteryCharging() ? ", charging" : "");
}

/*
 * The kernel plugins loaded, and the memory each one's code and data take
 * (its segments): for a log sent in with a crash, what else was there. The
 * module manager's kernel library has another NID on 3.60 than on 3.63 and
 * up, so both are tried. Kernel memory isn't SceShell's: SceShell's own
 * plugins are listed by Engram in its log.
 */
int module_get_export_func(SceUID pid, const char *modname, uint32_t libnid, uint32_t funcnid, uintptr_t *func);
typedef int (*ModuleListFn)(SceUID pid, int flags1, int flags2, SceUID *modids, SceSize *num);
typedef int (*ModuleInfoFn)(SceUID pid, SceUID modid, SceKernelModuleInfo *info);
#define MODULES_MAX 128
static SceUID module_ids[MODULES_MAX];
static SceKernelModuleInfo module_info;

static int starts_with(const char *s, const char *head) {
	while (*head)
		if (*s++ != *head++)
			return 0;
	return 1;
}

static void log_kernel_modules(void) {
	uintptr_t list_fn = 0, info_fn = 0;
	if (module_get_export_func(KERNEL_PID, "SceKernelModulemgr", 0xC445FA63, 0x97CF7B4E, &list_fn) < 0 ||
	    module_get_export_func(KERNEL_PID, "SceKernelModulemgr", 0xC445FA63, 0xD269F915, &info_fn) < 0) {
		list_fn = info_fn = 0;
		if (module_get_export_func(KERNEL_PID, "SceKernelModulemgr", 0x92C9FFC2, 0xB72C75A4, &list_fn) < 0 ||
		    module_get_export_func(KERNEL_PID, "SceKernelModulemgr", 0x92C9FFC2, 0xDAA90093, &info_fn) < 0) {
			say("kernel plugins: the module list isn't to be had\n");
			return;
		}
	}
	SceSize count = MODULES_MAX;
	int rc = ((ModuleListFn)list_fn)(KERNEL_PID, 0x7FFFFFFF, 1, module_ids, &count);
	if (rc < 0) {
		say("kernel plugins: module list 0x%08X\n", rc);
		return;
	}
	unsigned system_n = 0, system_kb = 0, plugin_n = 0, plugin_kb = 0;
	for (SceSize i = 0; i < count && i < MODULES_MAX; i++) {
		memset(&module_info, 0, sizeof(module_info));
		module_info.size = sizeof(module_info);
		if (((ModuleInfoFn)info_fn)(KERNEL_PID, module_ids[i], &module_info) < 0)
			continue;
		unsigned bytes = 0;
		for (int k = 0; k < 4; k++)
			bytes += module_info.segments[k].memsz;
		const char *path = module_info.path;
		if (!path[0] || starts_with(path, "os0:") || starts_with(path, "vs0:") || starts_with(path, "bootfs:") ||
		    starts_with(path, "sd0:")) {
			system_n++;
			system_kb += (bytes + 1023) / 1024;
			continue;
		}
		plugin_n++;
		plugin_kb += (bytes + 1023) / 1024;
		say("kernel plugin: %s, %u KB (%s)\n", module_info.module_name, (bytes + 1023) / 1024, path);
	}
	say("kernel plugins: %u, %u KB in all; and %u system modules, %u KB\n", plugin_n, plugin_kb, system_n, system_kb);
}

static int kernel_thread(SceSize args, void *argp) {
	(void)args; (void)argp;
	ksceKernelDelayThread(20 * 1000 * 1000);

	ksceIoMkdir("ur0:data/engram", 0777);
	ksceIoRemove(OLD_REPORT);
	/* The last boot's log is kept beside it, so a boot after a crash (or a
	 * flat battery) still has the log of what went before. */
	ksceIoRemove(PREV_REPORT);
	ksceIoRename(REPORT, PREV_REPORT);
	if (logging_on()) { /* a fresh log each boot */
		SceUID fd = ksceIoOpen(REPORT, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		if (fd >= 0)
			ksceIoClose(fd);
	}

	say("engram_kernel, firmware 0x%08X\n", ksceKernelSysrootGetSystemSwVersion());
	say_clock(ksceKernelGetSystemTimeWide(), "boot");
	log_kernel_modules();
	say("music: hooks in only while Engram says the music plays\n");
	find_bright();
	say("screen: %s\n", bright_fn ? "the brightness reader tells it's off with the hooks out" : "no brightness reader (no screen?): taken as on");
	say("keyboard: open hook 0x%08X, %s\n", keys_uid,
		keys_on ? "serving " KEYS_RCO : "no " KEYS_RCO ": the system's keys");

	/* Write what was noted, every 2 s. */
	SceInt64 wrote_at = 0, dark_said_at = 0;
	SceInt64 sys_was = ksceKernelGetSystemTimeWide(), wall_was = wall_us();
	for (;;) {
		ksceKernelDelayThread(250 * 1000);
		if (suspending)
			continue; /* the clocks as they were: the jump is seen on the way back */
		SceInt64 now = ksceKernelGetSystemTimeWide(), wall = wall_us();
		/* The wall clock ran on past the system's time: the console slept
		 * (the system's time stands still while it sleeps). */
		if (wall_was && wall && (wall - wall_was) - (now - sys_was) > 3 * 1000 * 1000) {
			write_notes(); /* what came before the sleep, first */
			if (woke_at < now - 2 * 1000 * 1000) {
				woke_at = now;
				wakes++;
			}
			say("%lld ms: slept for %lld s by the wall clock\n", now / 1000,
				((wall - wall_was) - (now - sys_was)) / 1000000);
			say_clock(now, "woke");
		}
		sys_was = now;
		wall_was = wall;
		check_hold();
		arm_hooks(now);
		panel_dark = screen_dark() && !power_hooked;
		if (resume_steps && (resume_last_id == RESUME_LAST_USUAL || now - resume_last_at > 15 * 1000 * 1000)) {
			note4(NOTE_RESUMED, resume_steps, resume_last_id, resume_from_ms, (int)(resume_last_at / 1000));
			resume_steps = 0;
		}
		if (screen_off && !holding && now - dark_said_at >= 60 * 1000 * 1000 &&
		    now - screen_off_since >= 60 * 1000 * 1000) {
			dark_said_at = now;
			say("%lld ms: awake with the screen off %lld s (music report %d)\n", now / 1000,
				(now - screen_off_since) / 1000000, music_report);
			say_clock(now, "still dark");
		}
		if (now - wrote_at < 2 * 1000 * 1000)
			continue;
		wrote_at = now;
		write_notes();
		if (!quiet())
			write_dark_lines();
	}
	return 0;
}

int _start(SceSize, void *) __attribute__((weak, alias("module_start")));
int module_start(SceSize args, void *argp) {
	(void)args; (void)argp;
	hook_keys(); /* now, not in the thread: SceShell loads the keyboard as it starts */
	SceUID thid = ksceKernelCreateThread("EngramKernel", kernel_thread, 0x3C, 0x2000, 0, 0, NULL);
	if (thid >= 0)
		ksceKernelStartThread(thid, 0, NULL);
	return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize args, void *argp) {
	(void)args; (void)argp;
	return SCE_KERNEL_STOP_SUCCESS;
}
