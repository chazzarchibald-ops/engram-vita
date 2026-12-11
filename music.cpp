// Lock Screen > Music Player.
//
// Background music plays inside SceShell, in its music core, and SceShell
// reaches it through its shell service (SceShellSvc's sceShellSvcGetSvcObj,
// whose object's invokeSyncMethod is at 0x14 in its vtable). The method ids
// and buffer layouts are the ones GrapheneCt's libShellAudio uses
// (sceMusicPlayerService*): status 0x30007 (state at 0x10, position in ms at
// 0x2C), track info 0x3001B (length in ms at 8, then title, album and artist,
// 0x400 bytes each, UTF-8). The probe build (2026-12-02) read all of them while
// the Music app played: state 1 while playing.
//
// A thread of Engram's own asks the service, twice a second and only while the
// lock screen is up: never SceShell's UI thread, which may be the one that
// answers. The UI thread (music_frame, from on_frame) builds the player in the
// lock screen's page (power_manage_plugin, page 0xA3C0A317) and moves the
// clock to the right half. SceShell makes that page anew each time the lock
// screen opens, and Engram's widgets go with it.
//
// The title, artist and album, the song's progress and controls, and a
// coverflow of the songs either side (see update_flow), swiped to change song.

#include <limits> // paf/std/vector uses it without including it

#define private public
#define protected public
#include <paf.h>
#undef private
#undef protected

#include <psp2/appmgr.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/touch.h>
#include <taihen.h>

#include "engram.h"

using namespace paf;

#define LIB_SCESHELLSVC 0x773242C7
#define NID_GETSVCOBJ 0xB31E7F1C // sceShellSvcGetSvcObj
#define M_STATUS 0x30007
#define M_TRACK_INFO 0x3001B
#define STATE_PLAYING 1
#define STATE_PAUSED_GUESS 2 // shown at once on a tap, till the next read says what a pause is

// The lock screen (vs0:vsh/shell/power_manage_plugin.rco).
#define LOCK_PLUGIN "power_manage_plugin"
#define LOCK_PAGE 0xA3C0A317
#define LOCK_CLOCK 0xDE1F6BE8 // the clock and date's group, bottom left
// Its styles, by the hashes of their ids: the .rco's id-hash table holds
// (offset, hash) pairs, and rco_dump.py prints the offset (topmenu_plugin's
// plain plane, dumped as 0x29D0, is 0x03C69492, which shell.cpp uses).
#define STYLE_TITLE 0x5628B4F8  // text: 32, bold, centred (0x2574 in the dump)
#define STYLE_ARTIST 0x43865A58 // text: 28, bold, centred, word wrap (0x262C)
#define STYLE_SMALL 0x6CF649B5  // text: 20, 80% white, word wrap (0x2454)
#define STYLE_PANEL 0x5337D99C  // plane: white at 12% (0x1B60)
#define STYLE_LINE 0xE5AFF5EA   // plane: white at 24% (0x1BD8)

// Engram's own widget ids ("EGM" and a letter).
#define ID_HOLDER 0x45474D48
#define ID_PANEL 0x45474D50
#define ID_TITLE 0x45474D54
#define ID_ARTIST 0x45474D41
#define ID_ALBUM 0x45474D42
#define ID_BAR 0x45474D52
#define ID_FILL 0x45474D46
#define ID_TIME 0x45474D43
#define ID_COVER_BACK 0x45474D4B
#define ID_COVER 0x45474D56
#define ID_BUTTON 0x45474D60 // and the next two
#define ID_SIGN 0x45474D70   // and the next two
#define ID_LABEL 0x45474DC0 // past the colour pieces (the covers use 4B to 4F)

// The lock screen's card (the page with the peeled corner) runs from about
// (34, 66) to (927, 510) on screen (a screenshot, 2026-12-02). The panel sits
// in its left half, 20 px in from its left, top and bottom edges. Paf's
// positions are from the middle of the screen, y up.
#define PANEL_W 420.0f
#define PANEL_H 404.0f
#define PANEL_X -216.0f // screen x 54 to 474
#define PANEL_Y -16.0f  // screen y 86 to 490
#define BAR_W 360.0f
#define CLOCK_SHIFT 470.0f // the clock's group, left to right half
// Top to bottom in the panel (y from its middle, up): the "Engram Player"
// label, the cover, the title, artist and album, the progress bar and time,
// then the buttons.
#define Y_LABEL 186.0f
#define COVER_SIZE 160.0f
#define COVER_Y 86.0f
#define Y_TITLE -18.0f
#define Y_ARTIST -50.0f
#define Y_ALBUM -74.0f
#define Y_BAR -94.0f
#define Y_TIME -117.0f
#define Y_BUTTONS -166.0f
#define BUTTON_GAP 110.0f // between the buttons' middles
#define BUTTON_W 88.0f // the quick menu's plates are 106 x 46
#define BUTTON_H 38.0f
#define COVER_PIXELS_MAX (1440 * 1440) // a bigger cover isn't risked on SceShell's graphics memory

#define TEXT_MAX 128

extern "C" int paf_text_set_string(ui::Widget *self, const void *wstr, int obj)
	asm("_ZN3paf2ui4Text9SetStringERKNS_12basic_stringIwNS_11char_traitsIwEENS_9allocatorIwEEEEi");

// ---- the service, on Engram's thread ----

typedef void *(*GetSvcObjFn)(void);
struct SvcArgs {
	const void *p[4][2]; // pointer, size
};
typedef int (*InvokeFn)(void *obj, int method, SvcArgs *in, int in_count, int *result, SvcArgs *out, int out_count);
struct Client {
	int unk, a, b;
};
static const Client MUSIC_PLAYER = {0, 1, 8};
static GetSvcObjFn get_svc_obj;

static int ask(int method, void *out_buf, uint32_t out_size) {
	void *obj = get_svc_obj ? get_svc_obj() : NULL;
	if (!obj)
		return -1;
	InvokeFn invoke = (*(InvokeFn *const *)obj)[5];
	SvcArgs in, out;
	sceClibMemset(&in, 0, sizeof(in));
	sceClibMemset(&out, 0, sizeof(out));
	in.p[0][0] = &MUSIC_PLAYER;
	in.p[0][1] = (const void *)sizeof(MUSIC_PLAYER);
	out.p[0][0] = out_buf;
	out.p[0][1] = (const void *)(uintptr_t)out_size;
	int result = 0;
	int ret = invoke(obj, method, &in, 1, &result, &out, 1);
	return ret ? ret : result;
}

// The Music app's controls (method 0x30006): the event and a 0, then the
// client. Stop pauses, keeping the song and its place.
#define M_EVENT 0x30006
#define EVENT_PLAY 1
#define EVENT_STOP 2
#define EVENT_NEXT 3
#define EVENT_PREV 4
#define EVENT_PREV_TRACK 100 // Engram's own, from a swipe: the song before, not the start of this one

static int send_event(int event) {
	void *obj = get_svc_obj ? get_svc_obj() : NULL;
	if (!obj)
		return -1;
	InvokeFn invoke = (*(InvokeFn *const *)obj)[5];
	const int command[2] = {event, 0};
	SvcArgs in;
	sceClibMemset(&in, 0, sizeof(in));
	in.p[0][0] = command;
	in.p[0][1] = (const void *)sizeof(command);
	in.p[1][0] = &MUSIC_PLAYER;
	in.p[1][1] = (const void *)sizeof(MUSIC_PLAYER);
	int result = 0;
	int ret = invoke(obj, M_EVENT, &in, 2, &result, NULL, 0);
	return ret ? ret : result;
}

static volatile int pending_event; // set by the UI thread when a button's tapped

// A seek, as libShellAudio's sceMusicPlayerServiceSetSeekTime and its seek
// event do it (method and event ids from vita-shell-companion's notes): where
// to (0x3000B, the place in ms and the client), then the seek event (0x11).
#define M_SEEK_TIME 0x3000B
#define EVENT_SEEK 0x11

static int send_seek(uint32_t ms) {
	void *obj = get_svc_obj ? get_svc_obj() : NULL;
	if (!obj)
		return -1;
	InvokeFn invoke = (*(InvokeFn *const *)obj)[5];
	SvcArgs in;
	sceClibMemset(&in, 0, sizeof(in));
	in.p[0][0] = &ms;
	in.p[0][1] = (const void *)sizeof(ms);
	in.p[1][0] = &MUSIC_PLAYER;
	in.p[1][1] = (const void *)sizeof(MUSIC_PLAYER);
	int result = 0;
	int ret = invoke(obj, M_SEEK_TIME, &in, 2, &result, NULL, 0);
	int rc = ret ? ret : result;
	int rc_event = send_event(EVENT_SEEK);
	log_line("music player: seek to %u ms: time 0x%08X, event 0x%08X\n", (unsigned)ms, rc, rc_event);
	return rc ? rc : rc_event;
}

static volatile int pending_seek_ms = -1; // set by the UI thread when the knob's let go

// What's playing, as the thread last read it. The thread fills `latest` and
// bumps `seq`; the UI thread copies it when `seq` has moved and `writing` is 0.
struct NowPlaying {
	int state;            // 1 playing, 0 nothing; other values seen around pauses
	uint32_t position_ms; // when it was read
	uint32_t length_ms;
	uint64_t read_at;     // sceKernelGetProcessTimeWide when it was read
	bool has_track;
	char title[TEXT_MAX], artist[TEXT_MAX], album[TEXT_MAX];
};
static NowPlaying latest;
static volatile int writing, seq;
static volatile int lock_up; // set by the UI thread while the lock screen is up
static int qm_up_now(void); // the quick menu wants the song too (Quick Menu, at the end)
static volatile int running;
static SceUID music_thread = -1;
static uint8_t status_buf[0x70], info_buf[0x1810];

static void copy_field(char *dst, const uint8_t *src) {
	int n = 0;
	while (n < TEXT_MAX - 1 && n < 0x400 && src[n])
		dst[n] = (char)src[n], n++;
	dst[n] = 0;
}

// ---- the cover, on the same thread ----
//
// The Music app keeps its songs in ux0:music, a folder each (ux0:music/ef/...).
// The service says the title and artist of what's playing but not its file, so
// the thread finds the file whose ID3 title and artist match, and in it the
// cover (the APIC frame's picture). SceShell's SQLite would say it from the
// Music app's library, but it only has a library of its own (SceSqliteVsh,
// 0x4943BF26, functions unnamed), not the public sqlite3 API (tried
// 2026-12-02: "no SQLite"). MP3 only for now; MP4 (AAC) songs go without.
//
// Reads are small (frame headers and text frames); the picture itself is read
// by the UI thread, in Paf's memory, when it makes the texture.

#define MUSIC_ROOT "ux0:music"
#define COVER_FILE_MAX (8 * 1024 * 1024)
// The cover, copied out of the song: Paf decodes it from a file of its own
// (Surface::Load from a LocalFile, as vita-shell-companion and ElevenMPV-A
// load theirs). From bytes in memory it refused it (0x80AF2200).
#define COVER_JPG "ur0:data/engram/cover.jpg"
#define COVER_PNG "ur0:data/engram/cover.png"
#define KCOVER_PNG 0x10000 // to engram_kernel_cover: the cover copied out is COVER_PNG
extern "C" int engram_kernel_cover(int request);
static bool kernel_present(void);
#define FRAME_TEXT_MAX 512

// Where a song's cover is: a file, and a part of it.
struct CoverPlace {
	char path[256];
	uint32_t offset, size;
};

// The songs in ux0:music, from their tags (scan_songs), in Paf's heap: about
// 75 KB for SONGS_MAX, which SceShell's own memory hasn't to spare (it's all
// in use from boot: free main memory read -2 MB, 2026-12-04).
#define SONGS_MAX 256
struct Song {
	char title[96], artist[48], album[48];
	char path[96];
	uint32_t art_offset, art_size; // the cover's bytes in the file, 0 for none
	uint16_t track;
	// The songs the Music app was seen to play after and before this one
	// (a skip, or the song ending), -1 till seen: they win over Engram's
	// guessed order, which on a 3.60 Vita wasn't the Music app's (2026-12-07).
	int16_t next_seen, prev_seen;
};
extern "C" void *sce_paf_malloc(size_t size);
extern "C" void sce_paf_free(void *ptr);

// Big buffers, from Paf's heap. Not memory blocks: SceShell has none to give
// once it's up (0x80024302, 2026-12-04), and one taken at boot is memory the
// FTP server and the screenshots needed.
struct BigBuf {
	SceUID block;
	void *base;
};
static void *big_alloc(BigBuf *b, uint32_t size) {
	b->block = -1;
	b->base = size ? sce_paf_malloc(size) : NULL;
	if (b->base)
		b->block = -2;
	else if (size)
		log_line("music player: no %u bytes in Paf's heap\n", (unsigned)size);
	return b->base;
}
static void big_free(BigBuf *b) {
	if (b->block == -2 && b->base)
		sce_paf_free(b->base);
	b->block = -1;
	b->base = NULL;
}


// SceShell's free main memory, logged as it changes, with where it was seen:
// all of it went (20 MB at boot, -2 MB 15 s into a song, 2026-12-04), and
// this finds the step that takes it.
static volatile int mem_seen_kb = -999999;
static void mem_watch(const char *where) {
	SceKernelFreeMemorySizeInfo mem;
	sceClibMemset(&mem, 0, sizeof(mem));
	mem.size = sizeof(mem);
	if (sceKernelGetFreeMemorySize(&mem) < 0)
		return;
	int kb = mem.size_user / 1024, was = mem_seen_kb;
	if (kb == was)
		return;
	mem_seen_kb = kb;
	log_line("memory: main %d KB (was %d), video %d KB, contiguous %d KB, at %s\n", kb, was,
	         mem.size_cdram / 1024, mem.size_phycont / 1024, where);
}

static BigBuf songs_buf = {-1, NULL};
static Song *songs;
static int song_count;
static uint64_t scanned_at;
static int16_t order[SONGS_MAX]; // the songs the Music app plays, in its order (as far as Engram can tell)
static int order_count;
static char order_sql[256];      // the Music app's SQL that order came from
#define M_TRACK_LIST 0x30003

// What the coverflow shows, from the thread to the UI thread: the songs two
// before to two after the one playing (songs' indexes, -1 for none), and
// the cover slot each one's cover is in (-1 for none yet).
#define CARDS 5
#define SLOTS 5
#define KCOVER_SLOT_SHIFT 20 // to engram_kernel_cover: the slot to write
static volatile int flow_song[CARDS] = {-1, -1, -1, -1, -1};
static volatile int flow_slot[CARDS] = {-1, -1, -1, -1, -1};
static volatile int flow_seq, flow_writing;
static int flow_want[CARDS];
static char flow_key[TEXT_MAX * 2 + 2]; // the title and artist it was made for
static int slot_song[SLOTS] = {-1, -1, -1, -1, -1};
static volatile bool slot_made[SLOTS];
static volatile int slot_ver[SLOTS];

static uint32_t be32(const uint8_t *p) {
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t syncsafe(const uint8_t *p) {
	return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14) | ((uint32_t)(p[2] & 0x7F) << 7) |
	       (p[3] & 0x7F);
}

static int put_utf8(char *out, int n, int max, uint32_t c) {
	if (c < 0x80 && n + 1 < max) {
		out[n++] = (char)c;
	} else if (c < 0x800 && n + 2 < max) {
		out[n++] = (char)(0xC0 | (c >> 6));
		out[n++] = (char)(0x80 | (c & 0x3F));
	} else if (c < 0x10000 && n + 3 < max) {
		out[n++] = (char)(0xE0 | (c >> 12));
		out[n++] = (char)(0x80 | ((c >> 6) & 0x3F));
		out[n++] = (char)(0x80 | (c & 0x3F));
	} else if (n + 4 < max) {
		out[n++] = (char)(0xF0 | (c >> 18));
		out[n++] = (char)(0x80 | ((c >> 12) & 0x3F));
		out[n++] = (char)(0x80 | ((c >> 6) & 0x3F));
		out[n++] = (char)(0x80 | (c & 0x3F));
	}
	return n;
}

// A text frame's first string as UTF-8: encoding byte, then Latin-1, UTF-16
// with a byte-order mark, UTF-16 big-endian or UTF-8.
static void frame_text(const uint8_t *d, int len, char *out, int max) {
	int n = 0;
	if (len > 0) {
		uint8_t enc = d[0];
		int i = 1;
		if (enc == 1 || enc == 2) {
			bool big = enc == 2;
			if (enc == 1 && i + 1 < len) {
				big = d[i] == 0xFE && d[i + 1] == 0xFF;
				if ((d[i] == 0xFF && d[i + 1] == 0xFE) || big)
					i += 2;
			}
			while (i + 1 < len) {
				uint32_t c = big ? (d[i] << 8) | d[i + 1] : d[i] | (d[i + 1] << 8);
				i += 2;
				if (!c)
					break;
				if (c >= 0xD800 && c < 0xDC00 && i + 1 < len) {
					uint32_t lo = big ? (d[i] << 8) | d[i + 1] : d[i] | (d[i + 1] << 8);
					i += 2;
					c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
				}
				n = put_utf8(out, n, max, c);
			}
		} else {
			for (; i < len && d[i]; i++)
				n = enc == 3 ? (n + 1 < max ? (out[n] = (char)d[i], n + 1) : n) : put_utf8(out, n, max, d[i]);
		}
	}
	out[n] = 0;
}

// One file's ID3v2.3 or v2.4 tag: its title, artist, album and track number,
// and where its cover is (the front cover if it has several pictures, else
// the first).
static bool read_tag(SceUID fd, Song *s) {
	uint8_t h[10];
	s->title[0] = s->artist[0] = s->album[0] = 0;
	s->track = 0;
	s->art_offset = s->art_size = 0;
	if (sceIoRead(fd, h, 10) != 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3' || h[3] < 3 || h[3] > 4)
		return false;
	bool v4 = h[3] == 4;
	uint32_t end = 10 + syncsafe(h + 6), at = 10;
	bool front = false;
	if (h[5] & 0x40) { // an extended header: skip it
		uint8_t x[4];
		if (sceIoRead(fd, x, 4) != 4)
			return false;
		at += v4 ? syncsafe(x) : 4 + be32(x);
	}
	static uint8_t data[FRAME_TEXT_MAX];
	static char number[16];
	while (at + 10 <= end) {
		if (sceIoLseek(fd, at, SCE_SEEK_SET) != at || sceIoRead(fd, h, 10) != 10 || !h[0])
			break;
		uint32_t size = v4 ? syncsafe(h + 4) : be32(h + 4);
		uint32_t body = at + 10;
		if (!size || body + size > end)
			break;
		char *text = !sceClibMemcmp(h, "TIT2", 4)   ? s->title
		             : !sceClibMemcmp(h, "TPE1", 4) ? s->artist
		             : !sceClibMemcmp(h, "TALB", 4) ? s->album
		             : !sceClibMemcmp(h, "TRCK", 4) ? number
		                                            : NULL;
		int text_max = text == s->title ? (int)sizeof(s->title)
		               : text == s->artist ? (int)sizeof(s->artist)
		               : text == s->album  ? (int)sizeof(s->album)
		                                   : (int)sizeof(number);
		bool is_pic = !sceClibMemcmp(h, "APIC", 4);
		if (text || (is_pic && !front)) {
			int want = size < FRAME_TEXT_MAX ? size : FRAME_TEXT_MAX;
			int got = sceIoRead(fd, data, want);
			if (got > 0 && text) {
				frame_text(data, got, text, text_max);
				if (text == number) { // "3" or "3/12"
					int n = 0;
					for (int i = 0; number[i] >= '0' && number[i] <= '9' && i < 5; i++)
						n = n * 10 + number[i] - '0';
					s->track = (uint16_t)n;
				}
			} else if (got > 1 && is_pic) {
				// encoding, MIME type, picture type, description, then the picture
				uint8_t enc = data[0];
				int i = 1;
				while (i < got && data[i])
					i++;
				i++;
				uint8_t type = i < got ? data[i] : 0;
				i++;
				if (enc == 1 || enc == 2) {
					while (i + 1 < got && (data[i] || data[i + 1]))
						i += 2;
					i += 2;
				} else {
					while (i < got && data[i])
						i++;
					i++;
				}
				if (i < got && (uint32_t)i < size && (!s->art_size || type == 3)) {
					s->art_offset = body + i;
					s->art_size = size - i;
					front = type == 3;
				}
			}
		}
		at = body + size;
	}
	return s->title[0] != 0;
}

static bool ends_with_mp3(const char *name) {
	int n = sceClibStrnlen(name, 256);
	return n > 4 && name[n - 4] == '.' && (name[n - 3] | 0x20) == 'm' && (name[n - 2] | 0x20) == 'p' &&
	       name[n - 1] == '3';
}

// Copies the cover out of the song into COVER_JPG or COVER_PNG (by its first
// bytes), and makes place say that file.
static bool extract_cover(CoverPlace *place) {
	static uint8_t chunk[16 * 1024];
	if (place->size > COVER_FILE_MAX)
		return false;
	SceUID in = sceIoOpen(place->path, SCE_O_RDONLY, 0);
	if (in < 0)
		return false;
	bool ok = sceIoLseek(in, place->offset, SCE_SEEK_SET) == (SceOff)place->offset;
	int got = ok ? sceIoRead(in, chunk, place->size < sizeof(chunk) ? place->size : sizeof(chunk)) : -1;
	const char *out_path = got >= 4 && chunk[0] == 0x89 && chunk[1] == 'P' ? COVER_PNG : COVER_JPG;
	SceUID out = got > 0 ? sceIoOpen(out_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666) : -1;
	uint32_t left = place->size;
	while (out >= 0 && got > 0) {
		if (sceIoWrite(out, chunk, got) != got)
			break;
		left -= got;
		if (!left)
			break;
		got = sceIoRead(in, chunk, left < sizeof(chunk) ? left : sizeof(chunk));
	}
	sceIoClose(in);
	if (out >= 0)
		sceIoClose(out);
	if (out < 0 || left) {
		log_line("music player: copying the cover to %s: 0x%08X, %u bytes left\n", out_path, out, (unsigned)left);
		return false;
	}
	sceClibStrncpy(place->path, out_path, sizeof(place->path) - 1);
	place->offset = 0;
	return true;
}

// ---- The songs, in the Music app's order ----
//
// The coverflow shows the songs before and after the one playing. The
// service says only what's playing; its track list (0x30003) says the SQL the
// Music app chose its songs with ("SELECT mrid FROM tbl_Music WHERE
// license_type = 0 ORDER BY title_for_sort", probe 2026-12-02). So Engram
// lists the songs in ux0:music itself, from their tags, and orders them as
// the SQL says, as far as it can: by title, album, artist or track number,
// and when the SQL picks an album or an artist, only the playing song's.

static void scan_songs(void) {
	if (!songs)
		songs = (Song *)big_alloc(&songs_buf, sizeof(Song) * SONGS_MAX);
	if (!songs) {
		log_line("music player: no %u bytes for the song list\n", (unsigned)(sizeof(Song) * SONGS_MAX));
		return;
	}
	song_count = 0;
	SceUID top = sceIoDopen(MUSIC_ROOT);
	if (top < 0) {
		log_line("music player: opening %s 0x%08X\n", MUSIC_ROOT, top);
		return;
	}
	SceIoDirent dir;
	while (running && song_count < SONGS_MAX && sceIoDread(top, &dir) > 0) {
		if (!SCE_S_ISDIR(dir.d_stat.st_mode) || dir.d_name[0] == '.')
			continue;
		char folder[128];
		sceClibSnprintf(folder, sizeof(folder), MUSIC_ROOT "/%s", dir.d_name);
		SceUID sub = sceIoDopen(folder);
		if (sub < 0)
			continue;
		SceIoDirent ent;
		while (running && song_count < SONGS_MAX && sceIoDread(sub, &ent) > 0) {
			if (SCE_S_ISDIR(ent.d_stat.st_mode) || !ends_with_mp3(ent.d_name))
				continue;
			Song *s = &songs[song_count];
			int n = sceClibSnprintf(s->path, sizeof(s->path), "%s/%s", folder, ent.d_name);
			if (n <= 0 || n >= (int)sizeof(s->path))
				continue; // too long a name for the list
			SceUID fd = sceIoOpen(s->path, SCE_O_RDONLY, 0);
			if (fd < 0)
				continue;
			if (read_tag(fd, s)) {
				s->next_seen = s->prev_seen = -1;
				song_count++;
			}
			sceIoClose(fd);
		}
		sceIoDclose(sub);
	}
	sceIoDclose(top);
	scanned_at = sceKernelGetProcessTimeWide();
	log_line("music player: %d songs in %s\n", song_count, MUSIC_ROOT);
	mem_watch("the song list");
}

static char lower_ascii(char c) {
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

// A character's place in the Music app's order: letters (either case) before
// digits. Its Songs list has "Dark0 - ...", "Habstrakt & ...", then "01 -
// Heimanu ..." and "03 Trigga Happy" (a 3.60 Vita, 2026-12-07); plain byte
// order put the two starting with digits first, so the coverflow showed a
// song before the first that the Music app has none of. Spaces and marks
// stay below both.
static int sort_rank(char c) {
	unsigned char u = (unsigned char)lower_ascii(c);
	if (u >= 'a' && u <= 'z')
		return 0x200 + u;
	if (u >= '0' && u <= '9')
		return 0x300 + u;
	return u;
}

static int compare_text(const char *a, const char *b) {
	for (;; a++, b++) {
		int x = sort_rank(*a), y = sort_rank(*b);
		if (x != y || !*a)
			return x - y;
	}
}

static bool contains(const char *hay, const char *needle) {
	int n = sceClibStrnlen(needle, 64);
	for (; *hay; hay++)
		if (!sceClibStrncmp(hay, needle, n))
			return true;
	return false;
}

enum { KEY_TITLE = 1, KEY_ALBUM, KEY_ARTIST, KEY_TRACK };
enum { PICK_ALL, PICK_ALBUM, PICK_ARTIST };
static int sort_keys[4], sort_key_count, pick;

// What the SQL says, lower-cased: which songs (the WHERE) and in what order
// (the ORDER BY's columns, by what's in their names).
static void read_sql(const char *sql) {
	static char low[sizeof(order_sql)];
	int n = 0;
	for (; sql[n] && n < (int)sizeof(low) - 1; n++)
		low[n] = lower_ascii(sql[n]);
	low[n] = 0;
	char *by = NULL;
	for (char *p = low; *p; p++)
		if (!sceClibStrncmp(p, "order by", 8)) {
			by = p + 8;
			*p = 0; // low is now up to the ORDER BY: the WHERE
			break;
		}
	pick = contains(low, "where") && contains(low, "album") ? PICK_ALBUM
	       : contains(low, "where") && contains(low, "artist") ? PICK_ARTIST
	                                                            : PICK_ALL;
	sort_key_count = 0;
	while (by && *by && sort_key_count < 4) {
		char *comma = by;
		while (*comma && *comma != ',')
			comma++;
		char saved = *comma;
		*comma = 0;
		int key = contains(by, "track") ? KEY_TRACK
		          : contains(by, "album") ? KEY_ALBUM
		          : contains(by, "artist") ? KEY_ARTIST
		          : contains(by, "title") ? KEY_TITLE
		                                  : 0;
		if (key)
			sort_keys[sort_key_count++] = key;
		*comma = saved;
		by = saved ? comma + 1 : NULL;
	}
	if (!sort_key_count)
		sort_keys[sort_key_count++] = KEY_TITLE;
}

static int compare_songs(const Song *a, const Song *b) {
	// The Music app's own order is by title (its SQL's title_for_sort) when
	// its SQL can't be had: without this the songs went in their files'
	// order, not the one they play in (2026-12-03).
	if (!sort_key_count)
		return compare_text(a->title, b->title);
	for (int k = 0; k < sort_key_count; k++) {
		int c = sort_keys[k] == KEY_TITLE    ? compare_text(a->title, b->title)
		        : sort_keys[k] == KEY_ALBUM  ? compare_text(a->album, b->album)
		        : sort_keys[k] == KEY_ARTIST ? compare_text(a->artist, b->artist)
		                                     : (int)a->track - (int)b->track;
		if (c)
			return c;
	}
	return sceClibStrcmp(a->path, b->path);
}

static bool same_song(const Song *s, const char *title, const char *artist) {
	return !sceClibStrncmp(s->title, title, sizeof(s->title) - 1) &&
	       (!artist[0] || !s->artist[0] || !sceClibStrncmp(s->artist, artist, sizeof(s->artist) - 1));
}

// The songs the SQL picks, in its order, around `cur` (an index in songs).
static void make_order(int cur) {
	order_count = 0;
	for (int i = 0; i < song_count; i++) {
		if (pick == PICK_ALBUM && compare_text(songs[i].album, songs[cur].album))
			continue;
		if (pick == PICK_ARTIST && compare_text(songs[i].artist, songs[cur].artist))
			continue;
		int at = order_count++;
		while (at > 0 && compare_songs(&songs[order[at - 1]], &songs[i]) > 0) {
			order[at] = order[at - 1];
			at--;
		}
		order[at] = (int16_t)i;
	}
}

// ---- Covers for the coverflow: five files, made by the kernel plugin ----
//
// Each of the songs shown gets a slot: its cover, copied out of the song and
// made a 160 px PNG by engram_kernel.skprx (Paf in SceShell refuses JPEGs),
// in ur0:data/engram/cover_k<slot>.png. The UI thread loads a slot's file when
// its version moves. Without the kernel plugin, only PNG covers show, copied
// out as they are.

static void slot_path(char *out, int size, int slot) {
	sceClibSnprintf(out, size, "ur0:data/engram/cover_k%d.png", slot);
}

// ---- The cover cache (Music Player > Cache Covers) ----
//
// With it on, each song's slot file, once made, is kept in COVER_CACHE_DIR,
// named from the song's path and where its cover is in it (a cover changed
// in the file is another name), and a song with one there gets it copied
// into its slot: no copying out and no decoding by the kernel plugin, which
// took a moment for each song after every boot (2026-12-03). Settings'
// Clear Cover Cache empties the folder.

static volatile bool cache_on; // set by music_frame from the config

static void cache_path(char *out, int size, const Song *s) {
	uint32_t h = 2166136261u; // FNV-1a of the path
	for (const char *p = s->path; *p; p++)
		h = (h ^ (uint8_t)*p) * 16777619u;
	sceClibSnprintf(out, size, COVER_CACHE_DIR "/%08X_%X_%X.png", (unsigned)h, (unsigned)s->art_offset,
	                (unsigned)s->art_size);
}

// A PNG copied from one file to another, through a temporary name so a
// half-written one is never taken.
static bool copy_png(const char *from, const char *to) {
	static uint8_t buf[4 * 1024]; // small: Engram's static memory must stay under 0x24000 (fluid.cpp)
	SceUID in = sceIoOpen(from, SCE_O_RDONLY, 0);
	if (in < 0)
		return false;
	int got = sceIoRead(in, buf, sizeof(buf));
	if (got < 8 || buf[0] != 0x89 || buf[1] != 'P' || buf[2] != 'N' || buf[3] != 'G') {
		sceIoClose(in);
		return false;
	}
	char tmp[96];
	sceClibSnprintf(tmp, sizeof(tmp), "%s.tmp", to);
	SceUID out = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	bool ok = out >= 0;
	while (ok && got > 0) {
		ok = sceIoWrite(out, buf, got) == got;
		got = ok ? sceIoRead(in, buf, sizeof(buf)) : -1;
	}
	ok = ok && got == 0;
	sceIoClose(in);
	if (out >= 0)
		sceIoClose(out);
	if (ok) {
		sceIoRemove(to);
		ok = sceIoRename(tmp, to) >= 0;
	}
	if (!ok)
		sceIoRemove(tmp);
	return ok;
}

static bool make_slot_fresh(int slot, int song);

static bool make_slot(int slot, int song) {
	const Song *s = &songs[song];
	if (!s->art_size)
		return false;
	if (!cache_on)
		return make_slot_fresh(slot, song);
	char cached[96], out[64];
	cache_path(cached, sizeof(cached), s);
	slot_path(out, sizeof(out), slot);
	if (copy_png(cached, out)) {
		log_line("music player: cover for \"%s\" from the cache\n", s->title);
		return true;
	}
	if (!make_slot_fresh(slot, song))
		return false;
	sceIoMkdir(COVER_CACHE_DIR, 0777);
	bool kept = copy_png(out, cached);
	log_line("music player: cover for \"%s\" %s\n", s->title, kept ? "cached" : "not cached");
	return true;
}

static bool make_slot_fresh(int slot, int song) {
	const Song *s = &songs[song];
	CoverPlace place;
	sceClibStrncpy(place.path, s->path, sizeof(place.path) - 1);
	place.path[sizeof(place.path) - 1] = 0;
	place.offset = s->art_offset;
	place.size = s->art_size;
	if (!extract_cover(&place))
		return false;
	bool png = !sceClibStrcmp(place.path, COVER_PNG);
	char out[64];
	slot_path(out, sizeof(out), slot);
	if (kernel_present()) {
		int rc = engram_kernel_cover((int)COVER_SIZE | (png ? KCOVER_PNG : 0) | (slot << KCOVER_SLOT_SHIFT));
		if (rc <= 0)
			log_line("music player: the kernel's cover for \"%s\": 0x%08X\n", s->title, rc);
		return rc > 0;
	}
	if (!png)
		return false;
	sceIoRemove(out);
	return sceIoRename(COVER_PNG, out) >= 0;
}

static void publish_flow(void) {
	flow_writing = 1;
	__sync_synchronize();
	for (int o = 0; o < CARDS; o++) {
		flow_song[o] = flow_want[o];
		int k = -1;
		for (int j = 0; j < SLOTS; j++)
			if (flow_want[o] >= 0 && slot_song[j] == flow_want[o] && slot_made[j])
				k = j;
		flow_slot[o] = k;
	}
	__sync_synchronize();
	flow_writing = 0;
	flow_seq = flow_seq + 1;
}

// Where song i is in the order made last, or order_count if it isn't.
static int order_pos(int i) {
	int at = 0;
	while (at < order_count && order[at] != i)
		at++;
	return at;
}

static int flow_cur = -1;                   // the song in the middle, last read
static uint32_t flow_had_pos, flow_had_len; // where it had got to
static uint64_t flow_had_at;                // and when that was read
static volatile int flow_skip_dir;          // the thread's last skip: 1 next, -1 previous

// On each read: when the song changes, what's either side of it, and their
// covers, the playing one's first.
static void update_flow(const NowPlaying *now) {
	if (!now->has_track)
		return;
	char key[sizeof(flow_key)];
	sceClibSnprintf(key, sizeof(key), "%s\n%s", now->title, now->artist);
	if (!sceClibStrcmp(key, flow_key)) {
		flow_had_pos = now->position_ms;
		flow_had_len = now->length_ms;
		flow_had_at = now->read_at;
		flow_skip_dir = 0; // a skip that didn't change the song
		return;
	}
	sceClibStrncpy(flow_key, key, sizeof(flow_key) - 1);

	static char sql[0x400];
	sceClibMemset(sql, 0, sizeof(sql));
	int rc = ask(M_TRACK_LIST, sql, sizeof(sql));
	sql[sizeof(sql) - 1] = 0;
	static int sql_logs;
	if ((rc != 0 || !sql[0]) && sql_logs < 4) {
		sql_logs++;
		log_line("music player: the Music app's song list 0x%08X \"%.80s\"\n", rc, sql);
	}
	bool sql_changed = rc == 0 && sceClibStrncmp(sql, order_sql, sizeof(order_sql) - 1);
	if (sql_changed) {
		sceClibStrncpy(order_sql, sql, sizeof(order_sql) - 1);
		read_sql(order_sql);
		log_line("music player: the Music app's songs: \"%s\" (%d keys, pick %d)\n", order_sql, sort_key_count, pick);
	}
	int cur = -1;
	for (int i = 0; i < song_count && cur < 0; i++)
		if (same_song(&songs[i], now->title, now->artist))
			cur = i;
	int had = flow_cur; // the song before, as an index in this scan
	if (cur < 0 && (!songs || sceKernelGetProcessTimeWide() - scanned_at > 30 * 1000 * 1000ULL)) {
		had = -1; // a new scan: the indices change
		scan_songs(); // songs added since, or the first time
		for (int i = 0; i < song_count && cur < 0; i++)
			if (same_song(&songs[i], now->title, now->artist))
				cur = i;
	}
	for (int o = 0; o < CARDS; o++)
		flow_want[o] = -1;
	// What came after what: a skip says which way; else a song that had
	// nearly ended when last read, a moment ago.
	int dir = flow_skip_dir;
	flow_skip_dir = 0;
	if (!dir && had >= 0 && flow_had_len && flow_had_pos + 4000 >= flow_had_len &&
	    now->read_at - flow_had_at < 3000 * 1000ULL)
		dir = 1;
	if (dir && had >= 0 && cur >= 0 && had != cur) {
		int from = dir > 0 ? had : cur, to = dir > 0 ? cur : had;
		if (songs[from].next_seen != to) {
			make_order(from);
			int g = order_pos(from) + 1;
			log_line("music player: after \"%s\" the Music app plays \"%s\" (Engram's order said \"%s\")\n",
			         songs[from].title, songs[to].title, g < order_count ? songs[order[g]].title : "nothing");
		}
		songs[from].next_seen = (int16_t)to;
		songs[to].prev_seen = (int16_t)from;
	}
	flow_cur = cur;
	if (cur >= 0) {
		make_order(cur);
		int at = order_pos(cur);
		flow_want[CARDS / 2] = cur;
		// Out from the middle: each side follows the songs seen next to each
		// other, and Engram's order where none has been seen.
		for (int side = -1; side <= 1; side += 2) {
			int s = cur;
			for (int o = CARDS / 2 + side; o >= 0 && o < CARDS && s >= 0; o += side) {
				int seen = side > 0 ? songs[s].next_seen : songs[s].prev_seen;
				int p = order_pos(s), i = p < order_count ? p + side : -1;
				s = seen >= 0 ? seen : i >= 0 && i < order_count ? order[i] : -1;
				for (int k = 0; k < CARDS && s >= 0; k++)
					if (flow_want[k] == s)
						s = -1; // round the list already: not twice
				flow_want[o] = s;
			}
		}
		log_line("music player: \"%s\" is %d of %d\n", now->title, at + 1, order_count);
	} else {
		log_line("music player: \"%s\" isn't in %s's %d songs\n", now->title, MUSIC_ROOT, song_count);
	}
	publish_flow(); // the songs at once, the covers as they come

	// The middle first, then either side, then the far ones.
	static const int by_need[CARDS] = {2, 3, 1, 4, 0};
	for (int n = 0; n < CARDS && running; n++) {
		if (pending_event) {
			flow_key[0] = 0; // a tap waits for no cover: the rest next read
			break;
		}
		int song = flow_want[by_need[n]];
		if (song < 0)
			continue;
		int have = -1;
		for (int j = 0; j < SLOTS; j++)
			if (slot_song[j] == song)
				have = j;
		if (have >= 0)
			continue;
		int spare = -1; // a slot whose song isn't wanted now
		for (int j = 0; j < SLOTS && spare < 0; j++) {
			bool wanted = false;
			for (int o = 0; o < CARDS; o++)
				wanted = wanted || (slot_song[j] >= 0 && slot_song[j] == flow_want[o]);
			if (!wanted)
				spare = j;
		}
		if (spare < 0)
			break;
		slot_song[spare] = song;
		slot_made[spare] = make_slot(spare, song);
		slot_ver[spare] = slot_ver[spare] + 1;
		publish_flow();
	}
}

// ---- Keep Playing When Screen Off, on the same thread ----
//
// SceShell stops its music 0.1 to 0.4 s after the power button turns the
// screen off (the state goes from 1 to 10 with nothing of Engram's sent, log
// 2026-12-02), as vita-shell-companion found too; it plays it again, every
// 0.6 s till it plays, since one play isn't always enough. So does Engram:
// when music that was playing stops before its end, while the screen is off
// (SceShell's UI thread, which calls music_frame, has stopped drawing) or the
// lock screen has just come up, and not because Engram's pause was tapped.
// The thread reads the status only while the lock screen is up (see
// thread_entry).

// With engram_kernel.skprx installed the system no longer stops the music
// (the screen only goes off), so none of this plays it again: it would undo a
// pause from the headphones.
static bool kernel_present(void);

static volatile int keep_on;   // the setting, from music_frame
static volatile int ui_frames; // bumped by music_frame
static int seen_frames = -1;
static uint64_t frames_moved_at, lock_rose_at, user_stop_at, next_play_at;
static int prev_state = -1, replay_tries, replay_count, tick_logs;
static uint64_t last_tick_at;
#define REPLAY_TRIES 8
#define REPLAY_EVERY_US (600 * 1000)

static void ask_play(const char *why, int tries) {
	int rc = send_event(EVENT_PLAY);
	replay_tries = tries;
	next_play_at = sceKernelGetProcessTimeWide() + REPLAY_EVERY_US;
	log_line("music player: play (%s) 0x%08X\n", why, rc);
}

static void keep_playing(const NowPlaying *now) {
	uint64_t t = sceKernelGetProcessTimeWide();
	if (ui_frames != seen_frames) {
		seen_frames = ui_frames;
		frames_moved_at = t;
	}
	bool screen_off = t - frames_moved_at > 400 * 1000;
	int state = now->state;
	// The Vita goes to sleep a while after the screen goes off, and its music
	// stops with it (a quick off and on kept playing, 2026-12-02). While a
	// song plays, its auto suspend is held off, as an app does for itself;
	// paused or stopped, it sleeps as it would.
	if (keep_on && state == STATE_PLAYING && t - last_tick_at > 4000 * 1000) {
		int rc = sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
		last_tick_at = t;
		if (tick_logs < 3) {
			tick_logs++;
			log_line("music player: holding off sleep while it plays 0x%08X\n", rc);
		}
	}
	if (replay_tries) {
		if (state == STATE_PLAYING) {
			log_line("music player: playing again, %d tries left\n", replay_tries);
			replay_tries = 0;
		} else if (t >= next_play_at) {
			int rc = send_event(EVENT_PLAY);
			replay_tries--;
			next_play_at = t + REPLAY_EVERY_US;
			if (replay_count++ < 40)
				log_line("music player: play again (state %d) 0x%08X, %d tries left\n", state, rc, replay_tries);
		}
	} else if (keep_on && !kernel_present() && prev_state == STATE_PLAYING && state != STATE_PLAYING && now->has_track &&
	           t - user_stop_at > 2000 * 1000 && now->position_ms + 2000 < now->length_ms &&
	           (screen_off || t - lock_rose_at < 3000 * 1000)) {
		log_line("music player: stopped at %u ms (state %d, screen %s, lock screen up %u ms)\n",
		         (unsigned)now->position_ms, state, screen_off ? "off" : "on",
		         (unsigned)((t - lock_rose_at) / 1000));
		ask_play("the system stopped it", REPLAY_TRIES);
	}
	prev_state = state;
}

// ---- engram_kernel.skprx, when installed ----
//
// The power button doesn't turn the screen off: SceShell asks for a suspend,
// and the music stops with the console (kernel probe, 2026-12-02). The kernel
// plugin turns that suspend into a screen off while music plays, and Engram
// tells it whether music plays: it can't read the music service itself.
extern "C" int engram_kernel_music(int state);
extern "C" int engram_kernel_cover(int request);
extern "C" int engram_kernel_level(int request);
enum { KMUSIC_OFF = -1, KMUSIC_STOPPED = 0, KMUSIC_PLAYING = 1, KMUSIC_UNKNOWN = 2, KMUSIC_PAUSED = 3 };
// With SceShell's own play state read (shell_state_entry, 3.65): the report
// is KMUSIC_KNOWN | the state, or KMUSIC_KNOWN | KMUSIC_NO_HOLD for music
// playing with Keep Playing When Screen Off off; the kernel plugin's hooks
// are then in only while the music plays.
#define KMUSIC_KNOWN 0x10
#define KMUSIC_NO_HOLD 4
static volatile uint32_t shell_state_at; // the play state's address in this SceShell; 0: not read

#define UNRESOLVED_STUB 0x00010008 // the stub's first word till the loader links it

// Listed in taiHEN's config and its stub linked: both, before any call.
static bool kernel_present(void) {
	static int known = -1;
	if (known < 0) {
		const volatile uint32_t *stub = (const volatile uint32_t *)(uintptr_t)&engram_kernel_music;
		uint32_t w0 = stub[0], w1 = stub[1];
		bool listed = tai_lists_kernel_plugin();
		known = listed && w0 != UNRESOLVED_STUB;
		log_line("music player: kernel plugin %s in taiHEN's config, stub %08X %08X: %s\n", listed ? "is" : "isn't",
		         (unsigned)w0, (unsigned)w1, known ? "using it" : "not using it");
	}
	return known;
}

// The music's loudness from the kernel plugin, 0 to 32767; -1 with no music
// coming out, or a kernel plugin without it (older than the pulse).
enum { KLEVEL_LOUD, KLEVEL_BASS, KLEVEL_HIGH }; // engram_kernel_level's requests
static int kernel_level(int request) {
	static int known = -1;
	if (known < 0) {
		known = kernel_present() &&
		        *(const volatile uint32_t *)(uintptr_t)&engram_kernel_level != UNRESOLVED_STUB;
		log_line("music player: the kernel plugin %s the music's loudness\n", known ? "reads" : "doesn't read");
	}
	return known ? engram_kernel_level(request) : -1;
}

// engram_kernel_music's return, from a kernel plugin newer than 2.0's: the
// screen's off for the music, and the music's stopped, so the suspend the
// power button asked for is due. It's asked for here, from SceShell, the way
// SceShell asked: asked for by the kernel plugin's own thread, in 2.0, the
// console didn't sleep, and ran on in the dark till the battery was flat.
#define KHOLD_HOLDING    1
#define KHOLD_SLEEP      2
#define KHOLD_SCREEN_OFF 4 // a kernel plugin newer than 2.0's: the screen's off

volatile int engram_dark;
static volatile int kmusic_sent = -2; // the last report sent (-2: none yet)

static void kernel_music(int state) {
	static int logged = -2;
	static bool asked;
	if (!kernel_present())
		return; // no kernel plugin
	kmusic_sent = state;
	int rc = engram_kernel_music(state);
	if (state != logged) {
		logged = state;
		log_line("music player: told the kernel plugin %d: 0x%08X\n", state, rc);
	}
	int dark = rc >= 0 && (rc & KHOLD_SCREEN_OFF) ? 1 : 0;
	if (dark != engram_dark) {
		engram_dark = dark;
		log_line(dark ? "screen off: Engram's drawing rests\n" : "screen on: Engram's drawing is back\n");
	}
	if (rc >= 0 && (rc & KHOLD_SLEEP)) {
		if (!asked) {
			asked = true;
			int r = scePowerRequestSuspend();
			log_line("music player: the music's stopped with the screen off: suspend 0x%08X\n", r);
		}
	} else {
		asked = false;
	}
}

// While Engram rests in the dark, SceShell's frame asks the kernel plugin
// whether the screen's back, every other frame, with the music report the
// thread last sent (sent again, it changes nothing). Left to the music
// thread, it was known 6.4 s after the screen came back from a sleep: the
// thread's reads of the music service waited for the console's resume to
// finish, and the lock screen showed the Live Area's font till then, as its
// texts weren't moved to its own (the user, 2026-12-10: every wake).
void kernel_dark_poll(void) {
	static unsigned calls;
	int state = kmusic_sent;
	if (!engram_dark || state == -2 || (++calls & 1) || !kernel_present())
		return;
	int rc = engram_kernel_music(state);
	if (rc >= 0 && !(rc & KHOLD_SCREEN_OFF) && engram_dark) {
		engram_dark = 0;
		log_line("screen on: Engram's drawing is back (seen at SceShell's frame)\n");
	}
}

static bool find_service(void) {
	if (get_svc_obj)
		return true;
	uintptr_t fn = 0;
	int rc = taiGetModuleExportFunc("SceShellSvc", LIB_SCESHELLSVC, NID_GETSVCOBJ, &fn);
	if (rc < 0)
		rc = taiGetModuleExportFunc("SceShellUtil", LIB_SCESHELLSVC, NID_GETSVCOBJ, &fn);
	log_line("music player: sceShellSvcGetSvcObj 0x%08X at %08X\n", rc, (unsigned)fn);
	if (rc < 0) {
		running = 0; // no service: the player stays off this boot
		return false;
	}
	get_svc_obj = (GetSvcObjFn)fn;
	return true;
}

// Whether the Music app (NPXS10009) is running: the player shows only while
// it is. After a boot the service still has the last song, though no app is
// open (2026-12-03). SceShell's own app manager calls, which Engram can make
// from inside SceShell. -1 till it's known, or if they fail.
#define MUSIC_APP_TITLE "NPXS10009"
static volatile int music_app_open = -1;

// The app manager's running-app list holds only the app in front: the Music
// app (0x00011004) while it's used, and nothing on the lock screen, though it
// still plays behind it (2026-12-03). So its id is remembered when it's seen
// in front, and asked after by that id (its process) from then on, which
// holds while it runs behind the lock screen. The list is looked at while the
// lock screen is down too, once a second, to see it in front.
static SceInt32 music_app_id; // 0 till it's been seen

static bool is_music_app(SceInt32 id, SceUID *pid_out) {
	SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(id);
	char name[32];
	sceClibMemset(name, 0, sizeof(name));
	int rc = pid >= 0 ? sceAppMgrGetNameById(pid, name) : pid;
	if (pid_out)
		*pid_out = pid;
	return rc == 0 && !sceClibStrncmp(name, MUSIC_APP_TITLE, 9);
}

// A game or app running (in front, or behind the lock screen or the home
// screen): Lock Screen > Fluid rests while there is one, so its cores and
// memory are the game's. Any title but the system's own (NPXS...) counts. Seen
// the same way as the Music app: in the running-app list while it's in front,
// then asked after by its id till its process has gone.
static SceInt32 game_app_id; // 0: none
static volatile int game_running;

static void check_game_app(const SceInt32 *ids, int n) {
	for (int i = 0; i < n && i < 16; i++) {
		if (!ids[i] || ids[i] == game_app_id)
			continue;
		SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(ids[i]);
		char name[32];
		sceClibMemset(name, 0, sizeof(name));
		if (pid < 0 || sceAppMgrGetNameById(pid, name) != 0 || !name[0] || !sceClibStrncmp(name, "NPXS", 4))
			continue;
		log_line("fluid: %s (0x%08X) is running: the lock screen's smoke rests till it closes\n", name, ids[i]);
		game_app_id = ids[i];
	}
	if (game_app_id && sceAppMgrGetProcessIdByAppIdForShell(game_app_id) < 0) {
		log_line("fluid: the game or app (0x%08X) has closed\n", game_app_id);
		game_app_id = 0;
	}
	game_running = game_app_id != 0;
}

static int find_music_app(void) {
	SceInt32 ids[16];
	sceClibMemset(ids, 0, sizeof(ids));
	int n = sceAppMgrGetRunningAppIdListForShell(ids, 16); // asked for 32, it gave 0 with music playing
	check_game_app(ids, n);
	for (int i = 0; i < n && i < 16; i++)
		if (ids[i] && ids[i] != music_app_id && is_music_app(ids[i], NULL)) {
			log_line("music player: the Music app's id is 0x%08X\n", ids[i]);
			music_app_id = ids[i];
		}
	if (music_app_id) {
		SceUID pid;
		if (is_music_app(music_app_id, &pid))
			return 1;
		log_line("music player: the Music app (0x%08X) has closed: 0x%08X\n", music_app_id, pid);
		music_app_id = 0;
	}
	return n < 0 ? -1 : 0;
}

static void check_music_app(void) {
	int open = find_music_app();
	if (open != music_app_open)
		log_line("music player: the Music app is %s\n", open > 0 ? "open" : open == 0 ? "not open" : "unknown (the app list failed)");
	music_app_open = open;
}

// After a next or previous: polls the service till the title isn't `was`
// any more (SKIP_CHANGED), up to SKIP_WAIT_US. With `restart_counts`, the
// same song back near its start, from past PREV_RESTART_MS in, is the song
// starting over (SKIP_RESTARTED). The last state read goes in *state.
enum { SKIP_TIMED_OUT, SKIP_CHANGED, SKIP_RESTARTED };
#define SKIP_WAIT_US (2000 * 1000)
#define SKIP_POLL_US (100 * 1000)
#define PREV_RESTART_MS 3000

static int wait_for_skip(const char *was, uint32_t was_ms, bool restart_counts, int *state) {
	uint64_t until = sceKernelGetProcessTimeWide() + SKIP_WAIT_US;
	*state = 0;
	while (running) {
		sceKernelDelayThread(SKIP_POLL_US);
		sceClibMemset(status_buf, 0, sizeof(status_buf));
		sceClibMemset(info_buf, 0, sizeof(info_buf));
		int r1 = ask(M_STATUS, status_buf, sizeof(status_buf));
		int r2 = ask(M_TRACK_INFO, info_buf, sizeof(info_buf));
		if (r1 == 0)
			*state = ((const int32_t *)status_buf)[0x10 / 4];
		if (r2 == 0) {
			char now[TEXT_MAX];
			copy_field(now, info_buf + 0xC);
			if (now[0] && sceClibStrcmp(now, was))
				return SKIP_CHANGED;
			uint32_t ms = ((const uint32_t *)status_buf)[0x2C / 4];
			if (restart_counts && r1 == 0 && now[0] && was_ms > PREV_RESTART_MS && ms + 1500 < was_ms && ms < 1500)
				return SKIP_RESTARTED;
		}
		if (sceKernelGetProcessTimeWide() >= until)
			break;
	}
	return SKIP_TIMED_OUT;
}

static int thread_entry(SceSize, void *) {
	int logs = 0;
	bool was_up = false;
	log_line("music player: thread running\n");
	while (running) {
		// Nothing's asked of the service while the lock screen is down: asking
		// for the status from the home screen crashed SceShell a few seconds
		// after boot, three boots running (2026-12-02). The lock screen comes
		// up as the screen goes off, and its first read still sees the music
		// playing (state 1, then 10 a second later, in the log).
		if (!lock_up && !qm_up_now()) {
			// The Music app's looked for in front, once a second (see
			// find_music_app): the app manager, not the music service.
			static int idle_ticks;
			if (++idle_ticks >= 4) {
				idle_ticks = 0;
				check_music_app();
			}
			if (!shell_state_at)
				kernel_music(keep_on ? KMUSIC_UNKNOWN : KMUSIC_OFF);
			was_up = false;
			prev_state = -1;
			sceKernelDelayThread(250 * 1000);
			continue;
		}
		if (!was_up) {
			was_up = true;
			lock_rose_at = sceKernelGetProcessTimeWide();
		}
		if (!find_service())
			break;
		check_music_app();
		int seek_ms = pending_seek_ms;
		if (seek_ms >= 0) {
			pending_seek_ms = -1;
			send_seek((uint32_t)seek_ms);
			sceKernelDelayThread(150 * 1000); // so the status read next shows it
		}
		int event = pending_event;
		if (event) {
			pending_event = 0;
			if (event == EVENT_PLAY) {
				ask_play("tapped", REPLAY_TRIES); // again till it plays, as above
			} else {
				if (event == EVENT_STOP) {
					user_stop_at = sceKernelGetProcessTimeWide();
					replay_tries = 0;
				}
				bool skip = event == EVENT_NEXT || event == EVENT_PREV || event == EVENT_PREV_TRACK;
				char was[TEXT_MAX];
				sceClibStrncpy(was, latest.title, TEXT_MAX - 1);
				was[TEXT_MAX - 1] = 0;
				uint32_t was_ms = latest.position_ms;
				int rc = send_event(event == EVENT_PREV_TRACK ? EVENT_PREV : event);
				log_line("music player: event %d 0x%08X\n", event, rc);
				if (skip) {
					flow_skip_dir = event == EVENT_NEXT ? 1 : -1;
					// Waits for the song to change, rather than a set time:
					// on a 3.60 Vita the skip took longer, and the play sent
					// 150 ms after it, or a second previous sent 300 ms
					// after the first, undid it or skipped two (2026-12-07).
					int state = 0;
					int got = wait_for_skip(was, was_ms, event == EVENT_PREV_TRACK, &state);
					// Previous goes back to the start of the song first, past
					// its first seconds: a swipe means the song before.
					if (got == SKIP_RESTARTED) {
						rc = send_event(EVENT_PREV);
						log_line("music player: the song started over: previous again 0x%08X\n", rc);
						got = wait_for_skip(was, 0, false, &state);
					}
					log_line("music player: skip %s, state %d\n",
					         got == SKIP_CHANGED ? "changed the song" : "didn't change the song in time", state);
					// The song skipped to stayed stopped at 0 ms on 3.65 (state
					// 10, log 2026-12-02): it's played, again till it plays.
					if (state != STATE_PLAYING)
						ask_play("after a skip", REPLAY_TRIES);
				}
			}
			sceKernelDelayThread(150 * 1000); // so the status read next shows it
		}
		sceClibMemset(status_buf, 0, sizeof(status_buf));
		sceClibMemset(info_buf, 0, sizeof(info_buf));
		int r1 = ask(M_STATUS, status_buf, sizeof(status_buf));
		int r2 = ask(M_TRACK_INFO, info_buf, sizeof(info_buf));
		writing = 1;
		__sync_synchronize();
		latest.state = r1 == 0 ? ((const int32_t *)status_buf)[0x10 / 4] : 0;
		latest.position_ms = ((const uint32_t *)status_buf)[0x2C / 4];
		latest.length_ms = r2 == 0 ? ((const uint32_t *)info_buf)[2] : 0;
		copy_field(latest.title, info_buf + 0xC);
		copy_field(latest.album, info_buf + 0x80C);
		copy_field(latest.artist, info_buf + 0x100C);
		latest.has_track = r2 == 0 && latest.length_ms > 0 && latest.length_ms < 0x7FFFFFFF && latest.title[0];
		latest.read_at = sceKernelGetProcessTimeWide();
		__sync_synchronize();
		writing = 0;
		seq = seq + 1;
		if (!engram_dark)
			mem_watch("the music thread, after reading the service");
		keep_playing(&latest);
		// Only playing holds the screen off (the kernel plugin also hears the
		// music itself); paused or stopped, the console sleeps as it would.
		// (SceShell's own play state, when it's read, is reported by
		// shell_state_entry instead, from any screen.)
		if (!shell_state_at)
			kernel_music(!keep_on ? KMUSIC_OFF
			             : latest.state == STATE_PLAYING || replay_tries ? KMUSIC_PLAYING
			             : latest.has_track && latest.state != 0         ? KMUSIC_PAUSED
			                                                             : KMUSIC_STOPPED);
		// The next song's cover, its colours, its neighbours: made as the
		// screen comes back, not in the dark (the song key it's compared with
		// isn't moved on, so the change is still seen then).
		if (!engram_dark)
			update_flow(&latest);
		if ((r1 || r2) && logs < 4) {
			logs++;
			log_line("music player: status 0x%08X, track info 0x%08X\n", r1, r2);
		}
		// Half a second to the next read (a tenth while playing again), cut
		// short by a tapped button.
		for (int i = 0; i < (replay_tries ? 2 : 10) && !pending_event && running; i++)
			sceKernelDelayThread(50 * 1000);
	}
	return 0;
}

// ---- SceShell's own play state ----
//
// SceShell plays the music itself (its SceShellMusicCore threads); the Music
// app is only a remote. Its play state is a word in its own memory, read
// here four times a second from any screen, the screen off included, and
// told to the kernel plugin, which keeps its hooks in only while the music
// plays (the user, 2026-12-10: paused, stopped or no music, the console
// sleeps as if Engram weren't there). A plain read: nothing's asked of the
// music service, which waited ~6 s through a wake.
//
// The word (3.65's dump, 0x816296DC), its low byte: 3 playing, 2 paused,
// 0 stopped (6 s after a pause at the end of the list), 1 nothing played
// since boot. It followed every play and pause from the Music app, the
// quick menu and the lock screen, and with the screen off (memory probe,
// 2026-12-10). 3.60's is the same code with its data 0x520 lower: the
// code that reads it (3.65 0x8122C5A0: the table at 0x816296BC, its byte
// at +0x20) matched once in 3.60's dump, at 0x8123ED58, building 0x8162919C,
// and ten more of its neighbours moved by the same 0x520. Read only from a
// SceShell with one of these NIDs and its data segment that size; any
// other, and the music's reported as before.
struct ShellState {
	uint32_t nid, data_size, offset; // the play state's offset in the data segment
	const char *fw;
};
static const ShellState shell_states[] = {
    {0x5549BF1Fu, 0x93FBCu, 0x816296DCu - 0x81600D80u, "3.65"}, // dumps/shell_dump
    {0x0552F692u, 0x93FACu, 0x816291BCu - 0x81600870u, "3.60"}, // dumps/shell_dump_360
};
#define SS_EVERY_US (250 * 1000)

static int shell_state_entry(SceSize, void *) {
	int logged = -2;
	while (running) {
		uint32_t word = *(volatile uint32_t *)shell_state_at;
		int low = (int)(word & 0xFF);
		int play = low == 3 ? KMUSIC_PLAYING : low == 2 ? KMUSIC_PAUSED : KMUSIC_STOPPED;
		if (play != logged) {
			logged = play;
			log_line("shell music: %s (0x%08X)%s\n",
			         play == KMUSIC_PLAYING ? "playing" : play == KMUSIC_PAUSED ? "paused" : "stopped",
			         (unsigned)word, engram_dark ? ", screen off" : "");
		}
		kernel_music(keep_on ? KMUSIC_KNOWN | play
		             : play == KMUSIC_PLAYING ? KMUSIC_KNOWN | KMUSIC_NO_HOLD : KMUSIC_OFF);
		sceKernelDelayThread(SS_EVERY_US);
	}
	return 0;
}

static void shell_state_start(void) {
	tai_module_info_t tinfo;
	tinfo.size = sizeof(tinfo);
	SceKernelModuleInfo info;
	info.size = sizeof(info);
	const ShellState *known = NULL;
	if (taiGetModuleInfo("SceShell", &tinfo) >= 0 && sceKernelGetModuleInfo(tinfo.modid, &info) >= 0)
		for (unsigned i = 0; i < sizeof(shell_states) / sizeof(shell_states[0]); i++)
			if (tinfo.module_nid == shell_states[i].nid && info.segments[1].memsz == shell_states[i].data_size)
				known = &shell_states[i];
	if (!known) {
		log_line("shell music: SceShell 0x%08X isn't one Engram knows: the music's read from the lock screen\n",
		         (unsigned)tinfo.module_nid);
		return;
	}
	log_line("shell music: %s's SceShell\n", known->fw);
	shell_state_at = (uint32_t)info.segments[1].vaddr + known->offset;
	SceUID th = sceKernelCreateThread("engram_shell_music", shell_state_entry, 0xBF, 0x2000, 0, 0, NULL);
	log_line("shell music: play state at 0x%08X, thread 0x%08X\n", (unsigned)shell_state_at, th);
	if (th >= 0)
		sceKernelStartThread(th, 0, NULL);
	else
		shell_state_at = 0;
}

void music_start(void) {
	running = 1;
	sceIoRemove("ur0:data/engram/cover_k.png"); // an older build's single cover, unused since the five slots
	music_thread = sceKernelCreateThread("engram_music", thread_entry, 0xBC, 0x8000, 0, 0, NULL);
	log_line("music player thread: 0x%08X\n", music_thread);
	if (music_thread >= 0)
		sceKernelStartThread(music_thread, 0, NULL);
	shell_state_start();
}

void music_stop(void) {
	running = 0;
	if (music_thread >= 0) {
		sceKernelWaitThreadEnd(music_thread, NULL, NULL);
		sceKernelDeleteThread(music_thread);
		music_thread = -1;
	}
}

// ---- the player, on SceShell's UI thread ----

static bool looks_like_object(const void *ptr) {
	uintptr_t value = (uintptr_t)ptr;
	return value >= 0x80000000 && value < 0xF0000000 && (value & 3) == 0;
}

static uint32_t id_of(ui::Widget *w) {
	return w->GetName().GetIDHash();
}

// More children than this is taken for a bad pointer. It was 64 until the
// eighth test build: with music playing as the lock screen came up, the
// visualizer had put 156 planes in it first, the clock layer wasn't found
// under them, and the lock screen's Fluid never made its plane.
#define MAX_CHILDREN 1024

static ui::Widget *find_widget(ui::Widget *w, uint32_t id, int depth) {
	if (!looks_like_object(w) || depth > 16)
		return NULL;
	if (id_of(w) == id)
		return w;
	int children = w->GetChildrenNum();
	if (children < 0 || children > MAX_CHILDREN)
		return NULL;
	for (int i = 0; i < children; i++) {
		ui::Widget *found = find_widget(w->GetChild(i), id, depth + 1);
		if (found)
			return found;
	}
	return NULL;
}

static ui::Scene *lock_scene(Plugin *plugin) {
	const uint32_t *words = (const uint32_t *)&plugin->draw_order;
	DrawOrderElement *pages = (DrawOrderElement *)words[0];
	uint32_t count = words[1];
	if (!looks_like_object(pages) || count > 64)
		return NULL;
	for (uint32_t i = 0; i < count; i++) {
		ui::Scene *scene = pages[i].page;
		if (looks_like_object(scene) && id_of(scene) == LOCK_PAGE)
			return scene;
	}
	return NULL;
}

struct IdHolder {
	uint32_t raw[(sizeof(IDParam) + 3) / 4];
};
static char empty_id[1];

static const IDParam &make_id(IdHolder *holder, uint32_t hash) {
	sceClibMemset(holder, 0, sizeof(*holder));
	IDParam *id = (IDParam *)holder;
	id->m_id.ptr = empty_id;
	id->m_id.count = 0;
	id->m_idhash = hash;
	return *id;
}

static ui::Widget *make(Plugin *plugin, ui::Widget *parent, const char *type, uint32_t id, uint32_t style, float x,
                        float y, float w, float h) {
	IdHolder name, look;
	ui::Widget *widget = plugin->CreateWidget(parent, type, make_id(&name, id), make_id(&look, style));
	if (!looks_like_object(widget)) {
		log_line("music player: couldn't make %s %08X\n", type, (unsigned)id);
		return NULL;
	}
	widget->SetSize(math::v4(w, h, 0.0f, 0.0f));
	widget->SetPos(math::v4(x, y, 0.0f, 0.0f));
	return widget;
}

// A paf::wstring by hand (pointer, length, allocator), over Engram's own
// buffer: its constructor would import Paf's shared empty string. SetString
// only reads it.
struct WStr {
	const wchar_t *ptr;
	size_t count;
	uint32_t alloc;
};
static wchar_t wide[TEXT_MAX * 2];

static void set_text(ui::Widget *w, const char *utf8) {
	if (!w)
		return;
	int n = 0;
	const uint8_t *s = (const uint8_t *)utf8;
	while (*s && n < TEXT_MAX * 2 - 2) {
		uint32_t c = *s++;
		int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
		if (more)
			c &= 0x3F >> more;
		while (more-- > 0 && (*s & 0xC0) == 0x80)
			c = (c << 6) | (*s++ & 0x3F);
		if (c >= 0x10000) {
			c -= 0x10000;
			wide[n++] = (wchar_t)(0xD800 + (c >> 10));
			wide[n++] = (wchar_t)(0xDC00 + (c & 0x3FF));
		} else {
			wide[n++] = (wchar_t)c;
		}
	}
	wide[n] = 0;
	WStr str = {wide, (size_t)n, 0};
	paf_text_set_string(w, &str, 0);
}

static void format_time(char *dst, uint32_t ms) {
	uint32_t s = ms / 1000;
	sceClibSnprintf(dst, 16, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

// The cover's texture. Paf decodes it, as it does the app icons in the lock
// screen's notifications (SceShell imports the same Surface::Load): the file's
// bytes go in Paf's heap and the texture in a surface pool, never SceShell's
// own memory, which had no 256 KB to spare for a cover (stage 2's first try,
// 0x80024302). Engram keeps one reference to the current cover, so it lasts
// from one lock screen page to the next, and gives it back for the next song.
struct SurfaceRef {
	graph::Surface *ptr;
};
extern "C" void paf_surface_load(SurfaceRef *out, graph::SurfacePool *pool, void *buf, long long size, void *option)
	asm("_ZN3paf5graph7Surface4LoadEPNS0_11SurfacePoolEPvxPNS1_10LoadOptionE");
extern "C" int paf_surface_release(graph::Surface *self) asm("_ZN3paf5graph7Surface7ReleaseEv");
extern "C" graph::SurfacePool *paf_default_surface_pool(void) asm("_ZN3paf5gutil21GetDefaultSurfacePoolEv");
extern "C" int paf_plane_set_texture(ui::Widget *self, const SurfaceRef *surf, int obj, unsigned index)
	asm("_ZN3paf2ui5Plane10SetTextureERKNS_13intrusive_ptrINS_5graph7SurfaceEEEij");
extern "C" void *sce_paf_malloc(size_t size);
extern "C" void sce_paf_free(void *ptr);

// graph::Surface::LoadOption, by its offsets in ScePaf-RE's surface.h: all
// zero (Paf's own heaps, no callbacks) but for these two, as its constructor
// sets them. Its constructor isn't called: it would import Paf's memset.
#define LOAD_OPTION_SIZE 0x98
#define LOAD_OPTION_UNK_68 0x68 // bool, true
#define LOAD_OPTION_RESIZE 0x6C // image::ImageResizeType, NearestNeighbor (1)
#define LOAD_OPTION_ORDER 0x84  // ImageOrder, NONE (-1): left 0, Paf refuses the image

// The option as SceShell builds it to load an app's icon for a notification
// (ur0:appmeta/<title>/icon0.png, LocalFile::Open then Surface::Load with this
// on its stack, at 0x813F7200 in 3.65's SceShell): all zero but these three.
// Without image_order's -1, Paf refused Engram's covers (0x80AF2200).
static void make_load_option(uint8_t *opt) {
	sceClibMemset(opt, 0, LOAD_OPTION_SIZE);
	opt[LOAD_OPTION_UNK_68] = 1;
	*(int32_t *)(opt + LOAD_OPTION_RESIZE) = 1;
	*(int32_t *)(opt + LOAD_OPTION_ORDER) = -1;
}

// A JPEG's or PNG's size, from its header, so a huge one is left out.
static bool image_size(const uint8_t *d, uint32_t n, int *w, int *h) {
	if (n >= 24 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') {
		*w = (d[16] << 24) | (d[17] << 16) | (d[18] << 8) | d[19];
		*h = (d[20] << 24) | (d[21] << 16) | (d[22] << 8) | d[23];
		return true;
	}
	if (n < 4 || d[0] != 0xFF || d[1] != 0xD8)
		return false;
	uint32_t i = 2;
	while (i + 9 < n) {
		if (d[i] != 0xFF)
			return false;
		uint8_t m = d[i + 1];
		if (m == 0xFF) {
			i++;
			continue;
		}
		uint32_t len = (d[i + 2] << 8) | d[i + 3];
		if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
			*h = (d[i + 5] << 8) | d[i + 6];
			*w = (d[i + 7] << 8) | d[i + 8];
			return true;
		}
		i += 2 + len;
	}
	return false;
}

// A picture file as a texture, with one reference: Engram's. Surface::Load
// wants a SharedPtr<File>, which Paf's SharedPtr won't make of a
// SharedPtr<LocalFile>: the same two words are copied into one that's never
// destroyed, so the file's count is the one `file` holds, and the file closes
// when `file` goes. The texture is built where it's kept, so no destructor
// takes its reference away.
static graph::Surface *load_file_texture(const char *path, graph::SurfacePool *pool) {
	int32_t err = 0;
	common::SharedPtr<LocalFile> file = LocalFile::Open(path, SCE_O_RDONLY, 0, &err);
	if (err < 0 || !file.get()) {
		log_line("music player: Paf opening %s 0x%08X\n", path, err);
		return NULL;
	}
	union AsFile {
		common::SharedPtr<File> ptr;
		AsFile() {}
		~AsFile() {}
	} as_file;
	static_assert(sizeof(as_file) == sizeof(file), "a SharedPtr is a SharedPtr");
	sceClibMemcpy(&as_file, &file, sizeof(as_file));
	static uint8_t option[LOAD_OPTION_SIZE] __attribute__((aligned(8)));
	make_load_option(option);
	union Loaded {
		intrusive_ptr<graph::Surface> ptr;
		Loaded(graph::SurfacePool *p, common::SharedPtr<File> &f, void *o)
			: ptr(graph::Surface::Load(p, f, (graph::Surface::LoadOption *)o)) {}
		~Loaded() {}
	} loaded(pool, as_file.ptr, option);
	graph::Surface *tex = loaded.ptr.get();
	if (!looks_like_object(tex))
		log_line("music player: Paf loading %s: error 0x%08X\n", path, ((const int32_t *)option)[3]);
	return looks_like_object(tex) ? tex : NULL;
}

// A texture made by Engram, as shell.cpp makes its shadows': no decoder, so
// no memory but the texture's own. Paf's PNG decoder ran its pools out by the
// fourth cover (0x80AF2200 from both, 2026-12-03).
extern "C" void *paf_surface_ctor(void *self, graph::SurfacePool *pool, int width, int height, int mode, int order,
                                  int num_page, int num_level, bool unk)
	asm("_ZN3paf5graph7SurfaceC1EPNS0_11SurfacePoolEii9ImageMode10ImageOrderiib");
extern "C" int paf_surface_copy(void *self, int page, const void *src, int order, int line_bytes, int level)
	asm("_ZN3paf5graph7Surface4CopyEiPKv10ImageOrderii");
extern "C" int paf_surface_add_ref(void *self) asm("_ZN3paf5graph7Surface6AddRefEv");
extern "C" void *paf_new(unsigned size) asm("_Znwj");
#define SURFACE_ALLOC 0x400 // more than a Surface needs (shell.cpp)

// The pixels of a PNG as engram_kernel.skprx writes them: 8-bit RGB, no
// interlace, zlib in stored blocks, every row's filter 0. Anything else
// (a PNG copied out of a song without the kernel plugin) is left to Paf.
static bool stored_png_pixels(const uint8_t *d, uint32_t n, int w, int h, uint8_t *rgba) {
	if (n < 33 + 8 || d[24] != 8 || d[25] != 2 || d[28] != 0)
		return false;
	uint32_t p = 33; // past the signature and IHDR
	uint32_t row = 1 + (uint32_t)w * 3, raw = row * (uint32_t)h, done = 0;
	while (p + 8 <= n) {
		uint32_t len = be32(d + p);
		const uint8_t *type = d + p + 4;
		if (p + 12 + len > n)
			return false;
		if (type[0] == 'I' && type[1] == 'D' && type[2] == 'A' && type[3] == 'T') {
			const uint8_t *z = d + p + 8, *end = z + len;
			if (len < 2 || (z[0] & 0x0F) != 8)
				return false;
			z += 2;
			bool last = false;
			while (!last && z + 5 <= end) {
				last = z[0] & 1;
				if ((z[0] >> 1) & 3)
					return false; // compressed: Paf's job
				uint32_t blen = z[1] | (z[2] << 8);
				z += 5;
				if (z + blen > end || done + blen > raw)
					return false;
				for (uint32_t i = 0; i < blen; i++, done++) {
					uint32_t y = done / row, x = done % row;
					if (x == 0) {
						if (z[i] != 0)
							return false; // a filter
						continue;
					}
					uint32_t px = (x - 1) / 3, c = (x - 1) % 3;
					uint8_t *o = rgba + (y * (uint32_t)w + px) * 4;
					o[c] = z[i];
					o[3] = 0xFF;
				}
				z += blen;
			}
			return done == raw;
		}
		p += 12 + len;
	}
	return false;
}

static graph::Surface *surface_texture(const void *pixels, int w, int h, graph::SurfacePool *pool, ImageMode mode,
                                       int line_bytes) {
	void *mem = paf_new(SURFACE_ALLOC);
	if (!looks_like_object(mem))
		return NULL;
	sceClibMemset(mem, 0, SURFACE_ALLOC);
	// Paf's named values, not numbers by hand: ImageOrder_Linear is 1, and a 0
	// passed for it crashed the GPU on the first cover (2026-12-03).
	paf_surface_ctor(mem, pool, w, h, mode, ImageOrder_Linear, 1, 1, false);
	paf_surface_add_ref(mem); // Engram's, given back with paf_surface_release
	int ret = paf_surface_copy(mem, 0, pixels, ImageOrder_Linear, line_bytes, 0);
	if (ret < 0) {
		log_line("music player: cover texture %dx%d in pool %p: copy 0x%08X\n", w, h, pool, ret);
		paf_surface_release((graph::Surface *)mem);
		return NULL;
	}
	return (graph::Surface *)mem;
}

static graph::Surface *pixels_texture(const uint8_t *rgba, int w, int h, graph::SurfacePool *pool) {
	return surface_texture(rgba, w, h, pool, ImageMode_RGBA8888, w * 4);
}

// A cover's pixels made 16 bits each, in place: half the memory of RGBA.
// With three covers in view and one coming in, SceShell's pools often hadn't
// room for the fourth at 100 KB each (0x80AF2200, 2026-12-03). Covers are
// opaque (a card fades by its colour, not the texture's alpha), so no alpha
// is lost. Blue in the top 5 bits, red in the bottom 5, as
// ImageMode_XBGR0565's name says.
static void pack_565(uint8_t *rgba, int w, int h) {
	uint16_t *out = (uint16_t *)rgba;
	for (int i = 0, n = w * h; i < n; i++) {
		const uint8_t *p = rgba + i * 4; // read before out[i], which is never past it, is written
		out[i] = (uint16_t)(((p[2] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[0] >> 3));
	}
}

static graph::Surface *cover_texture(const uint8_t *packed, int w, int h, graph::SurfacePool *pool) {
	return surface_texture(packed, w, h, pool, ImageMode_XBGR0565, w * 2);
}

// Paf's decoder, from the file, into the lock screen's (power_manage_plugin's)
// pool, as vita-shell-companion loads its covers, or Paf's own if that's
// full. A PNG: Paf in SceShell refuses JPEGs (0x80AF2200, 2026-12-02), which
// the kernel plugin makes PNGs of.
static graph::Surface *load_file_texture_any(const char *path, int w, int h) {
	Plugin *lock = Plugin::Find(LOCK_PLUGIN);
	graph::SurfacePool *pool = looks_like_object(lock) ? lock->surface_pool : NULL;
	if (!looks_like_object(pool))
		pool = paf_default_surface_pool();
	graph::Surface *tex = looks_like_object(pool) ? load_file_texture(path, pool) : NULL;
	graph::SurfacePool *fallback = paf_default_surface_pool();
	if (!tex && looks_like_object(fallback) && fallback != pool)
		tex = load_file_texture(path, fallback);
	if (!tex)
		log_line("music player: cover %dx%d from %s into pool %p: no texture\n", w, h, path, pool);
	return tex;
}

// ---- colours from the cover, for the colour flow ----
//
// ColorFlow (David Goldman's iOS tweak) colours the lock screen from the
// song's cover; how it picks them isn't published. This is iTunes 11's way, as
// Panic's ColorArt does it: the background is the colour most of the cover's
// edge is, and the text colours the commonest in the cover that stand out
// from it (by contrast ratio), else white or black.
struct Palette {
	float bg[3], fg[3], fg2[3]; // 0 to 1
};

#define PAL_BINS 512 // 3 bits a channel
struct PalBin {
	uint32_t n, r, g, b;
};

static void bin_add(PalBin *bins, const uint8_t *p) {
	PalBin *b = &bins[((p[0] >> 5) << 6) | ((p[1] >> 5) << 3) | (p[2] >> 5)];
	b->n++;
	b->r += p[0];
	b->g += p[1];
	b->b += p[2];
}

static void bin_color(const PalBin *b, float *out) {
	out[0] = (float)b->r / b->n / 255.0f;
	out[1] = (float)b->g / b->n / 255.0f;
	out[2] = (float)b->b / b->n / 255.0f;
}

// Relative luminance, with gamma taken as 2.
static float luminance(const float *c) {
	return 0.2126f * c[0] * c[0] + 0.7152f * c[1] * c[1] + 0.0722f * c[2] * c[2];
}

static float contrast(const float *a, const float *b) {
	float la = luminance(a) + 0.05f, lb = luminance(b) + 0.05f;
	return la > lb ? la / lb : lb / la;
}

static float distance(const float *a, const float *b) {
	float d = 0;
	for (int i = 0; i < 3; i++)
		d += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
	return d;
}

static bool pick_palette(const uint8_t *rgba, int w, int h, Palette *pal) {
	static PalBin edge[PAL_BINS], all[PAL_BINS];
	sceClibMemset(edge, 0, sizeof(edge));
	sceClibMemset(all, 0, sizeof(all));
	const int border = 4;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const uint8_t *p = rgba + (y * w + x) * 4;
			bin_add(all, p);
			if (x < border || y < border || x >= w - border || y >= h - border)
				bin_add(edge, p);
		}
	int best = -1;
	for (int i = 0; i < PAL_BINS; i++)
		if (edge[i].n && (best < 0 || edge[i].n > edge[best].n))
			best = i;
	if (best < 0)
		return false;
	bin_color(&edge[best], pal->bg);
	// The text colours: the commonest that read against the background.
	int order_[PAL_BINS], count = 0;
	uint32_t enough = (uint32_t)(w * h) / 200; // half a percent of the cover
	for (int i = 0; i < PAL_BINS; i++)
		if (all[i].n >= enough)
			order_[count++] = i;
	for (int i = 1; i < count; i++) // most first
		for (int j = i; j > 0 && all[order_[j]].n > all[order_[j - 1]].n; j--) {
			int t = order_[j];
			order_[j] = order_[j - 1];
			order_[j - 1] = t;
		}
	bool have_fg = false, have_fg2 = false;
	for (int i = 0; i < count && !have_fg2; i++) {
		float c[3];
		bin_color(&all[order_[i]], c);
		if (!have_fg) {
			if (contrast(c, pal->bg) >= 3.0f) {
				sceClibMemcpy(pal->fg, c, sizeof(c));
				have_fg = true;
			}
		} else if (contrast(c, pal->bg) >= 2.2f && distance(c, pal->fg) > 0.35f) {
			sceClibMemcpy(pal->fg2, c, sizeof(c));
			have_fg2 = true;
		}
	}
	bool dark = luminance(pal->bg) < 0.25f;
	if (!have_fg)
		for (int i = 0; i < 3; i++)
			pal->fg[i] = dark ? 0.96f : 0.08f;
	if (!have_fg2) // the main one, part way to the background
		for (int i = 0; i < 3; i++)
			pal->fg2[i] = pal->fg[i] * 0.7f + pal->bg[i] * 0.3f;
	return true;
}

static graph::Surface *load_cover(const CoverPlace *place, Palette *pal, bool *pal_ok) {
	SceUID fd = sceIoOpen(place->path, SCE_O_RDONLY, 0);
	if (fd < 0) {
		log_line("music player: opening %s 0x%08X\n", place->path, fd);
		return NULL;
	}
	uint32_t size = place->size;
	if (!size) {
		SceOff end = sceIoLseek(fd, 0, SCE_SEEK_END);
		size = end > 0 && end <= COVER_FILE_MAX ? (uint32_t)end : 0;
	}
	BigBuf data_buf = {-1, NULL}, rgba_buf = {-1, NULL};
	void *data = size && size <= COVER_FILE_MAX ? big_alloc(&data_buf, size) : NULL;
	int got = -1;
	if (data && sceIoLseek(fd, place->offset, SCE_SEEK_SET) == (SceOff)place->offset)
		got = sceIoRead(fd, data, size);
	sceIoClose(fd);
	graph::Surface *tex = NULL;
	int w = 0, h = 0;
	if (got != (int)size) {
		log_line("music player: reading the cover (%u bytes, buffer %p) 0x%08X\n", (unsigned)size, data, got);
	} else if (!image_size((const uint8_t *)data, size, &w, &h) || w <= 0 || h <= 0) {
		log_line("music player: the cover isn't a JPEG or PNG\n");
	} else if ((long long)w * h > COVER_PIXELS_MAX) {
		log_line("music player: the cover is %dx%d, too big\n", w, h);
	} else if (w <= 512 && h <= 512 && ((const uint8_t *)data)[0] == 0x89) {
		// Most likely the kernel plugin's: its pixels straight into a texture.
		uint8_t *rgba = (uint8_t *)big_alloc(&rgba_buf, (uint32_t)w * h * 4);
		bool ok = rgba && stored_png_pixels((const uint8_t *)data, size, w, h, rgba);
		if (ok && pal && pal_ok)
			*pal_ok = pick_palette(rgba, w, h, pal);
		big_free(&data_buf);
		data = NULL;
		if (ok) {
			pack_565(rgba, w, h);
			Plugin *lock = Plugin::Find(LOCK_PLUGIN);
			graph::SurfacePool *pool = looks_like_object(lock) ? lock->surface_pool : NULL;
			if (looks_like_object(pool))
				tex = cover_texture(rgba, w, h, pool);
			graph::SurfacePool *fallback = paf_default_surface_pool();
			if (!tex && looks_like_object(fallback) && fallback != pool)
				tex = cover_texture(rgba, w, h, fallback);
		}
		big_free(&rgba_buf);
		if (ok && !tex)
			log_line("music player: no room for a %dx%d cover texture\n", w, h);
		if (!ok)
			tex = load_file_texture_any(place->path, w, h);
	} else {
		big_free(&data_buf);
		data = NULL;
		tex = load_file_texture_any(place->path, w, h);
	}
	big_free(&data_buf);
	return tex;
}

static NowPlaying mp_now;
static int seen_seq = -1;
static ui::Scene *built_for;   // the lock screen page the player was built in
static ui::Widget *mp_label, *mp_knob;
static ui::Widget *mp_holder, *mp_panel, *mp_title, *mp_artist, *mp_album, *mp_bar, *mp_fill, *mp_time_text;
// The coverflow: a card for each of flow_song's songs, a 24% square with the
// cover over it. Card o sits at o - 2 + flow_shift: 0 is the middle, 1 the
// next song, -1 the one before. A song change sets flow_shift to where the
// cards were and eases it back to 0, so they slide; a finger drags it.
static ui::Widget *mp_card_back[CARDS], *mp_card[CARDS];
static graph::Surface *card_tex[CARDS];  // what each card shows
static float card_drawn[CARDS];           // the place each card was last put at
static graph::Surface *slot_tex[SLOTS];   // the slots' covers, Engram's references, kept from page to page
static int slot_loaded[SLOTS] = {-1, -1, -1, -1, -1}; // the slot_ver each was loaded at
static Palette slot_pal[SLOTS];  // the colours of each slot's cover, picked as it loads
static bool slot_pal_ok[SLOTS];
static int ui_song[CARDS] = {-1, -1, -1, -1, -1}, ui_slot[CARDS] = {-1, -1, -1, -1, -1};
static int seen_flow = -1;
static float flow_shift;
static uint64_t flow_frame_at;
static int flow_rank = -1;               // the cards' drawing order, front to back, last set
static int expect_song = -1;             // after a swipe: the song the middle should become
static int expect_from = -1;             // and the one it was
static uint64_t expect_until;
static bool dragging;
static float drag_x0, drag_base;
// The player's alpha while shown: 1, less while a finger peels the lock screen
// away (see peel_fade).
static float player_fade = 1.0f, player_alpha_set = -1.0f;
static bool peeling;
#define FLOW_STEP 125.0f      // the next card's distance from the middle
#define FLOW_FAR_STEP 45.0f   // and each card's after that
// The side cards' turns, in radians, and the next card's distance, left and
// right. Paf draws in perspective from the middle of the screen, about 1000 px
// away, and the player is left of it: turned alike, the left card came out
// wider and against the cover, the right one narrower with a gap (a
// screenshot, 2026-12-03). These, fitted to that, put both 6 px from the
// cover and 78 px wide.
#define FLOW_TILT_L 1.18f
#define FLOW_TILT_R 0.71f
#define FLOW_STEP_L 123.0f
#define FLOW_STEP_R 123.5f
#define FLOW_EASE 0.12f       // seconds
#define SWIPE_X 264.0f        // the cover's middle on screen (480 + PANEL_X, 272 - PANEL_Y - COVER_Y)
#define SWIPE_Y (272.0f - PANEL_Y - COVER_Y)
extern "C" int paf_widget_set_forward_most(ui::Widget *self) asm("_ZN3paf2ui6Widget19SetForwardMost_coreEv");
static ui::Widget *mp_button[3], *mp_sign[3]; // previous, play or pause, next
static bool mp_icons;     // the signs are the quick menu's icons, not text
static int shown_paused;  // what the middle button shows: 1 play, 0 pause, -1 not set yet
static int pressed = -1;  // the button a finger came down on
static int last_hit = -1; // the button under the finger when it was last seen
static bool touching;
static bool played_since_boot;
static int logged_state = -1;

// The quick menu's (impose_plugin's) music buttons: its button plate and
// icons, by their textures' ids in impose_plugin.rco. Engram keeps a
// reference to each for good once it has them.
#define IMPOSE_PLUGIN "impose_plugin"
enum { ICON_PLATE, ICON_PREV, ICON_PLAY, ICON_PAUSE, ICON_NEXT, ICON_COUNT };
static const uint32_t ICON_IDS[ICON_COUNT] = {0x74319925, 0xCC20A8B7, 0x5407D026, 0x1EBF9722, 0xC6573AA8};
#define ICON_SIZE 52.0f // the quick menu's are 64 on a 106 x 46 plate
static graph::Surface *icon_tex[ICON_COUNT];
static int icon_logs;

static bool load_icons(void) {
	bool all = true;
	Plugin *impose = Plugin::Find(IMPOSE_PLUGIN);
	for (int i = 0; i < ICON_COUNT; i++) {
		if (icon_tex[i])
			continue;
		if (looks_like_object(impose)) {
			IdHolder id;
			intrusive_ptr<graph::Surface> tex = impose->GetTexture(make_id(&id, ICON_IDS[i]));
			if (looks_like_object(tex.get())) {
				icon_tex[i] = tex.get();
				icon_tex[i]->AddRef(); // Engram's own; tex's goes when it does
			}
		}
		all = all && icon_tex[i];
	}
	if (icon_logs < 3) {
		icon_logs++;
		log_line("music player: %s %p, icons %p %p %p %p %p\n", IMPOSE_PLUGIN, impose, icon_tex[0], icon_tex[1],
		         icon_tex[2], icon_tex[3], icon_tex[4]);
	}
	return all;
}

static void put_texture(ui::Widget *w, graph::Surface *tex) {
	if (!w || !tex)
		return;
	SurfaceRef ref = {tex};
	paf_plane_set_texture(w, &ref, 0, 0);
	w->SetColor(math::v4(1.0f, 1.0f, 1.0f, 1.0f)); // the texture's own colours, not the style's 24%
}
static ui::Widget *clock_group;
static float clock_home[4];    // where the clock was before Engram moved it
static bool clock_moved, shown;
static char shown_title[TEXT_MAX], shown_artist[TEXT_MAX], shown_album[TEXT_MAX], shown_time[TEXT_MAX];
static int fill_px = -1;

// The seek knob: a green ball with a glow, at the end of the fill, which is
// green too, as in the Music app. Its texture is white, shaded, tinted green
// by its colour, or the cover's with Color Flow on. Touched on
// the bar, it follows the finger, and the song's taken there when it's let go.
#define ID_KNOB 0x45474DC1
#define KNOB_PX 28
#define KNOB_HIT_Y 22.0f // how far above and below the bar a finger takes it
static bool scrubbing;
static uint32_t scrub_ms, seek_target_ms;
static uint64_t seek_at; // when the last seek was sent: the place shown is its, for a moment
#define SEEK_SHOW_US (1500 * 1000ULL)
static graph::Surface *knob_tex; // kept for good
static const float SEEK_GREEN[3] = {0.62f, 0.93f, 0.20f}; // the Music app's knob (a screenshot)

static graph::Surface *knob_texture(void) {
	if (knob_tex)
		return knob_tex;
	static uint8_t px[KNOB_PX * KNOB_PX * 4];
	const float c = KNOB_PX / 2.0f, core = 8.5f, glow = KNOB_PX / 2.0f;
	for (int y = 0; y < KNOB_PX; y++)
		for (int x = 0; x < KNOB_PX; x++) {
			float r = 0, g = 0, b = 0, a = 0;
			for (int j = 0; j < 4; j++) // 4 x 4 samples a pixel, for smooth edges
				for (int i = 0; i < 4; i++) {
					float dx = x + (i + 0.5f) / 4 - c, dy = y + (j + 0.5f) / 4 - c;
					float d2 = dx * dx + dy * dy;
					if (d2 <= core * core) {
						// The ball: lighter up and to the left, darker at its rim.
						float hx = dx + 3.0f, hy = dy + 3.0f;
						float lit = 1.0f - (hx * hx + hy * hy) / (core * core * 1.6f);
						if (lit < 0)
							lit = 0;
						float rim = d2 / (core * core);
						float v = 0.72f + 0.28f * lit - 0.14f * rim;
						r += v;
						g += v;
						b += v;
						a += 1.0f;
					} else if (d2 < glow * glow) {
						// The glow round it, fading out.
						float t = 1.0f - (d2 - core * core) / (glow * glow - core * core); // no libm: by the square
						float ga = 0.6f * t * t;
						r += ga;
						g += ga;
						b += ga;
						a += ga;
					}
				}
			uint8_t *o = px + (y * KNOB_PX + x) * 4;
			// Straight alpha: the colour is the samples' average over the covered part.
			float cov = a / 16.0f;
			float k = a > 0 ? 1.0f / a : 0;
			float rr = r * k, gg = g * k, bb = b * k;
			o[0] = (uint8_t)(255.0f * (rr > 1 ? 1 : rr));
			o[1] = (uint8_t)(255.0f * (gg > 1 ? 1 : gg));
			o[2] = (uint8_t)(255.0f * (bb > 1 ? 1 : bb));
			o[3] = (uint8_t)(255.0f * (cov > 1 ? 1 : cov));
		}
	graph::SurfacePool *pool = paf_default_surface_pool();
	if (looks_like_object(pool))
		knob_tex = pixels_texture(px, KNOB_PX, KNOB_PX, pool);
	return knob_tex;
}

static void forget_colors(void);

static void forget(void) {
	built_for = NULL;
	mp_label = mp_knob = NULL;
	scrubbing = false;
	mp_holder = mp_panel = mp_title = mp_artist = mp_album = mp_bar = mp_fill = mp_time_text = NULL;
	for (int o = 0; o < CARDS; o++) {
		mp_card_back[o] = mp_card[o] = NULL;
		card_tex[o] = NULL;
		card_drawn[o] = 99.0f;
	}
	flow_rank = -1;
	dragging = false;
	peeling = false;
	player_fade = 1.0f;
	player_alpha_set = -1.0f;
	// The page is gone, its cards with it: no covers kept till the next.
	for (int j = 0; j < SLOTS; j++) {
		if (slot_tex[j])
			paf_surface_release(slot_tex[j]);
		slot_tex[j] = NULL;
		slot_loaded[j] = -1;
	}
	for (int i = 0; i < 3; i++)
		mp_button[i] = mp_sign[i] = NULL;
	pressed = -1;
	clock_group = NULL;
	clock_moved = shown = false;
	forget_colors();
	shown_title[0] = shown_artist[0] = shown_album[0] = shown_time[0] = 0;
	fill_px = -1;
}

// ---- the coverflow, on the UI thread ----

// Only the covers in view are in memory, streamed as the cards move: a card
// out of view (where it's faded out) gives its cover back, and one coming
// into view loads it, the nearest first, one a frame. While the player's not
// shown, none are kept.
#define FLOW_IN_VIEW 1.95f // a card farther out than this has faded out

// A tiny clear texture, which a card that's lost its cover is given, so the
// cover's texture isn't kept for it. Made once, kept for good.
static graph::Surface *blank_tex;

static graph::Surface *blank_texture(void) {
	if (!blank_tex) {
		static uint8_t clear[8 * 8 * 4];
		graph::SurfacePool *pool = paf_default_surface_pool();
		if (looks_like_object(pool))
			blank_tex = pixels_texture(clear, 8, 8, pool);
	}
	return blank_tex;
}

static void drop_slot(int j) {
	if (slot_tex[j])
		paf_surface_release(slot_tex[j]); // cards showing it still hold theirs till they're given another
	slot_tex[j] = NULL;
	slot_loaded[j] = -1; // loaded again when it's wanted
}

// Every cover given back, the cards' too: the player is hidden.
static void drop_covers(void) {
	graph::Surface *blank = blank_texture();
	for (int o = 0; o < CARDS; o++) {
		if (!card_tex[o])
			continue;
		if (mp_card[o] && blank) {
			SurfaceRef ref = {blank};
			paf_plane_set_texture(mp_card[o], &ref, 0, 0);
		}
		if (mp_card[o])
			mp_card[o]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
		card_tex[o] = NULL;
		card_drawn[o] = 99.0f;
	}
	for (int j = 0; j < SLOTS; j++)
		if (slot_tex[j])
			drop_slot(j);
}

static void load_slots(void) {
	// Which slots the cards in view show, the nearest card's first.
	int want[SLOTS], wants = 0;
	bool wanted[SLOTS] = {false, false, false, false, false};
	for (int k = 0; k < CARDS; k++) {
		static const int near_first[CARDS] = {2, 3, 1, 4, 0};
		int o = near_first[k];
		float p = (float)(o - CARDS / 2) + flow_shift;
		if (p < 0)
			p = -p;
		int j = ui_slot[o];
		if (p < FLOW_IN_VIEW && j >= 0 && j < SLOTS && !wanted[j]) {
			wanted[j] = true;
			want[wants++] = j;
		}
	}
	for (int j = 0; j < SLOTS; j++)
		if (!wanted[j] && slot_tex[j])
			drop_slot(j);

	// A cover Paf refuses (0x80AF2200: its texture pools full for the moment,
	// 2026-12-03) is tried again, half a second on and then every 2 s, for as
	// long as its card's in view, the others loading meanwhile. Marked loaded
	// with no texture after three tries, the 4th song's cover stayed blank till
	// the lock screen was made again (going into the Music app and back).
	static int tries[SLOTS], tried_ver[SLOTS] = {-1, -1, -1, -1, -1};
	static uint32_t calls, retry_at[SLOTS];
	calls++;
	for (int k = 0; k < wants; k++) {
		int j = want[k];
		int ver = slot_ver[j];
		__sync_synchronize();
		if (ver == slot_loaded[j])
			continue;
		if (ver != tried_ver[j]) { // another song in the slot: its own tries
			tried_ver[j] = ver;
			tries[j] = 0;
			retry_at[j] = 0;
		}
		if (tries[j] && (int32_t)(calls - retry_at[j]) < 0)
			continue;
		graph::Surface *tex = NULL;
		int song = slot_song[j];
		const char *title = songs && song >= 0 && song < song_count ? songs[song].title : "?";
		if (slot_made[j]) {
			CoverPlace place;
			slot_path(place.path, sizeof(place.path), j);
			place.offset = 0;
			place.size = 0; // the whole file
			slot_pal_ok[j] = false;
			tex = load_cover(&place, &slot_pal[j], &slot_pal_ok[j]);
			if (!tex) {
				tries[j]++;
				retry_at[j] = calls + (tries[j] < 3 ? 30 : 120);
				if (tries[j] <= 3 || tries[j] % 10 == 0)
					log_line("music player: cover %d (\"%s\") not loaded, try %d\n", j, title, tries[j]);
				return; // one load a frame
			}
			log_line("music player: cover %d (\"%s\") loaded%s\n", j, title, tries[j] ? " after all" : "");
		}
		tries[j] = 0;
		// Cards showing the old one hold their own references (SetTexture
		// takes one).
		if (slot_tex[j])
			paf_surface_release(slot_tex[j]);
		slot_tex[j] = tex;
		slot_loaded[j] = ver;
		return;
	}
}

// The thread's songs and slots, when they've moved. A new middle song that
// was a card beside the middle slides there from where it was.
static void read_flow(void) {
	if (flow_seq == seen_flow || flow_writing)
		return;
	int s = flow_seq;
	__sync_synchronize();
	int song[CARDS], slot[CARDS];
	for (int o = 0; o < CARDS; o++) {
		song[o] = flow_song[o];
		slot[o] = flow_slot[o];
	}
	__sync_synchronize();
	if (flow_writing || s != flow_seq)
		return;
	// After a swipe the cards were moved at once; till the Music app has
	// changed song, the thread's still show the old one. Any other song
	// counts as the change: the Music app's next isn't always the one
	// Engram's order guessed, and waiting out the time for that one showed
	// the guessed cover over the playing song's title, while the thread gave
	// the cards' slots to other covers (2026-12-07).
	if (expect_song >= 0) {
		int now_mid = song[CARDS / 2];
		if ((now_mid == expect_from || now_mid < 0) && now_mid != expect_song &&
		    sceKernelGetProcessTimeWide() < expect_until)
			return; // looked at again next frame
		expect_song = -1;
	}
	seen_flow = s;
	int mid = song[CARDS / 2];
	float d = 0.0f;
	if (mid >= 0 && mid != ui_song[CARDS / 2])
		for (int o = 0; o < CARDS; o++)
			if (o != CARDS / 2 && ui_song[o] == mid)
				d = (float)(o - CARDS / 2);
	flow_shift += d;
	drag_base += d;
	if (flow_shift > 2.5f)
		flow_shift = 2.5f;
	if (flow_shift < -2.5f)
		flow_shift = -2.5f;
	for (int o = 0; o < CARDS; o++) {
		ui_song[o] = song[o];
		ui_slot[o] = slot[o];
	}
}

// The cards moved by one at once, for a swipe: by = 1 to the next song.
static void step_cards(int by) {
	expect_from = ui_song[CARDS / 2];
	for (int k = 0; k < CARDS; k++) {
		int o = by > 0 ? k : CARDS - 1 - k;
		int from = o + by;
		bool in = from >= 0 && from < CARDS;
		ui_song[o] = in ? ui_song[from] : -1;
		ui_slot[o] = in ? ui_slot[from] : -1;
	}
	flow_shift += (float)by;
	drag_base += (float)by;
	expect_song = ui_song[CARDS / 2];
	expect_until = sceKernelGetProcessTimeWide() + 4000 * 1000; // the thread waits up to 2 s for the skip
}

static void place_cards(void) {
	uint64_t t = sceKernelGetProcessTimeWide();
	float dt = flow_frame_at ? (float)(t - flow_frame_at) / 1000000.0f : 0.0f;
	flow_frame_at = t;
	if (dt > 0.1f)
		dt = 0.1f;
	if (!dragging && flow_shift != 0.0f) {
		float k = dt / FLOW_EASE;
		flow_shift /= 1.0f + k + k * k / 2; // about e^-k
		if (flow_shift < 0.002f && flow_shift > -0.002f)
			flow_shift = 0.0f;
	}
	int by_far[CARDS]; // the cards, farthest from the middle first
	float dist[CARDS];
	for (int o = 0; o < CARDS; o++) {
		ui::Widget *back = mp_card_back[o], *front = mp_card[o];
		float p = (float)(o - CARDS / 2) + flow_shift;
		float ap = p < 0 ? -p : p, s = p < 0 ? -1.0f : 1.0f;
		dist[o] = ap;
		by_far[o] = o;
		if (!back || !front)
			continue;
		graph::Surface *tex = ui_slot[o] >= 0 ? slot_tex[ui_slot[o]] : NULL;
		bool changed = tex != card_tex[o];
		if (changed) {
			// No cover now: the blank one, so the card lets go of the old.
			graph::Surface *put = tex ? tex : blank_texture();
			if (put) {
				SurfaceRef ref = {put};
				paf_plane_set_texture(front, &ref, 0, 0);
			}
		}
		card_tex[o] = tex;
		if (!changed && p == card_drawn[o])
			continue;
		card_drawn[o] = p;
		// The middle song's card shows, cover or not; the others only for a song.
		bool there = ui_song[o] >= 0 || o == CARDS / 2;
		float step = s < 0 ? FLOW_STEP_L : FLOW_STEP_R;
		float x = s * (ap <= 1.0f ? step * ap : step + FLOW_FAR_STEP * (ap - 1.0f));
		float scale = ap <= 1.0f ? 1.0f - 0.3f * ap : 0.7f - 0.1f * (ap - 1.0f);
		float turn = -s * (s < 0 ? FLOW_TILT_L : FLOW_TILT_R) * (ap < 1.0f ? ap : 1.0f);
		float alpha = !there ? 0.0f : ap <= 1.0f ? 1.0f - 0.35f * ap : ap < 2.0f ? 0.65f * (2.0f - ap) : 0.0f;
		for (int w = 0; w < 2; w++) {
			ui::Widget *it = w ? front : back;
			it->SetPos(math::v4(x, COVER_Y, 0.0f, 0.0f));
			it->SetScale(math::v4(scale, scale, 1.0f, 1.0f));
			it->SetRot(math::v4(0.0f, turn, 0.0f, 0.0f));
		}
		back->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.24f * alpha));
		front->SetColor(math::v4(1.0f, 1.0f, 1.0f, tex ? alpha : 0.0f));
	}
	// Nearer cards drawn over farther ones.
	for (int i = 1; i < CARDS; i++)
		for (int j = i; j > 0 && dist[by_far[j]] > dist[by_far[j - 1]]; j--) {
			int k = by_far[j];
			by_far[j] = by_far[j - 1];
			by_far[j - 1] = k;
		}
	int rank = 0;
	for (int i = 0; i < CARDS; i++)
		rank = rank * CARDS + by_far[i];
	if (rank != flow_rank) {
		flow_rank = rank;
		for (int i = 0; i < CARDS; i++) {
			int o = by_far[i];
			if (mp_card_back[o])
				paf_widget_set_forward_most(mp_card_back[o]);
			if (mp_card[o])
				paf_widget_set_forward_most(mp_card[o]);
		}
	}
}

// A finger on the cover drags the cards; let go past a third of a card, the
// song beside the middle plays.
static void swipe(bool down, float tx, float ty, bool began) {
	if (began) {
		dragging = tx > SWIPE_X - 200.0f && tx < SWIPE_X + 200.0f && ty > SWIPE_Y - 90.0f && ty < SWIPE_Y + 90.0f;
		drag_x0 = tx;
		drag_base = flow_shift;
	}
	if (!dragging)
		return;
	if (down) {
		float s = drag_base + (tx - drag_x0) / FLOW_STEP;
		bool next = ui_song[CARDS / 2 + 1] >= 0, prev = ui_song[CARDS / 2 - 1] >= 0;
		if ((s < 0 && !next) || (s > 0 && !prev))
			s *= 0.25f; // nothing that side: it gives a little
		if (s > 1.5f)
			s = 1.5f;
		if (s < -1.5f)
			s = -1.5f;
		flow_shift = s;
		return;
	}
	dragging = false;
	if (flow_shift < -0.35f && ui_song[CARDS / 2 + 1] >= 0) {
		pending_event = EVENT_NEXT;
		step_cards(1);
		log_line("music player: swiped to the next song\n");
	} else if (flow_shift > 0.35f && ui_song[CARDS / 2 - 1] >= 0) {
		pending_event = EVENT_PREV_TRACK;
		step_cards(-1);
		log_line("music player: swiped to the song before\n");
	}
}

// ---- the panel, with round corners ----
//
// A rounded panel as one texture would be 420 x 404 (660 KB): instead it's
// pieced together of 12% planes that don't overlap, a strip down the middle,
// one either side, and a corner in each, whose texture is a quarter circle
// (white, its edge smoothed). The style's 12% tints the textures as it does
// the plain planes, so it's all one colour.
#define PANEL_RADIUS 20
#define CARD_RADIUS 16 // the lock screen card's own corners (a screenshot)
#define ID_PANEL_PIECE 0x45474D80 // and the next six
#define ID_TINT_PIECE 0x45474D90  // the colour over the lock screen card, and the next seven
#define ROUND_PIECES 7            // a middle strip, two side strips, four corners
static const int RADII[3] = {PANEL_RADIUS, CARD_RADIUS, CARD_RADIUS}; // the third the second turned inside out
static graph::Surface *corner_tex[3][4]; // by radius; top left, top right, bottom left, bottom right; kept for good

static graph::Surface *corner_texture(int radius_index, int k) {
	if (corner_tex[radius_index][k])
		return corner_tex[radius_index][k];
	const int r = RADII[radius_index];
	static uint8_t px[PANEL_RADIUS * PANEL_RADIUS * 4]; // the larger radius
	// The circle's middle, in eighths of a pixel, at the tile's inner corner.
	int cx = (k == 0 || k == 2) ? r * 8 : 0, cy = k < 2 ? r * 8 : 0;
	int rr = r * 8 * r * 8;
	for (int y = 0; y < r; y++) // top row first
		for (int x = 0; x < r; x++) {
			int in = 0;
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 4; i++) {
					int dx = x * 8 + i * 2 + 1 - cx, dy = y * 8 + j * 2 + 1 - cy;
					in += dx * dx + dy * dy <= rr;
				}
			uint8_t *o = px + (y * r + x) * 4;
			if (radius_index == 2)
				in = 16 - in; // outside the circle: round the outside of the card's corners
			o[0] = o[1] = o[2] = 0xFF;
			o[3] = (uint8_t)(in * 255 / 16);
		}
	graph::SurfacePool *pool = paf_default_surface_pool();
	if (looks_like_object(pool))
		corner_tex[radius_index][k] = pixels_texture(px, r, r, pool);
	return corner_tex[radius_index][k];
}

// A rounded rectangle of `style` planes, its middle at (x, y): pieces[0] is
// the middle strip, then the sides, then the corners (any may be NULL).
static void make_rounded(Plugin *plugin, ui::Widget *parent, uint32_t id_base, uint32_t style, float x, float y,
                         float w, float h, int radius_index, ui::Widget **pieces) {
	const float r = (float)RADII[radius_index], hw = w / 2, hh = h / 2;
	pieces[0] = make(plugin, parent, "plane", id_base, style, x, y, w - 2 * r, h);
	for (int side = 0; side < 2; side++)
		pieces[1 + side] = make(plugin, parent, "plane", id_base + 1 + side, style, x + (side ? hw - r / 2 : -(hw - r / 2)),
		                        y, r, h - 2 * r);
	for (int k = 0; k < 4; k++) {
		float cx = (k == 0 || k == 2) ? -(hw - r / 2) : hw - r / 2;
		float cy = k < 2 ? hh - r / 2 : -(hh - r / 2); // y up
		ui::Widget *corner = make(plugin, parent, "plane", id_base + 3 + k, style, x + cx, y + cy, r, r);
		graph::Surface *tex = corner_texture(radius_index, k);
		if (corner && tex) {
			SurfaceRef ref = {tex};
			paf_plane_set_texture(corner, &ref, 0, 0);
		}
		pieces[3 + k] = corner;
	}
}

static ui::Widget *mp_panel_piece[ROUND_PIECES];

// Returns the middle strip, the panel's main piece.
static ui::Widget *make_rounded_panel(Plugin *plugin, ui::Widget *parent) {
	make_rounded(plugin, parent, ID_PANEL_PIECE, STYLE_PANEL, 0.0f, 0.0f, PANEL_W, PANEL_H, 0, mp_panel_piece);
	return mp_panel_piece[0];
}

// ---- Music Pulse's glow ----
//
// A soft band round a rounded rectangle's outline, GLOW_OUT px out and
// GLOW_IN px in, brightest on the line: four strips, their textures a
// gradient across them (stretched along), and four corners, each a quarter
// ring. Coloured and faded with SetColor; nothing shows at alpha 0.
#define GLOW_OUT 16
#define GLOW_IN 8
#define GLOW_PIECES 8
// The strips' textures along their length. 8, not 4: a 4 px texture is
// padded to 8 with nothing, and the strip faded into that over its last 50 px,
// a cut before each corner (screenshots, 2026-12-03).
#define GLOW_LEN 8
#define ID_LOCK_GLOW 0x45474DD0   // and the next seven
#define ID_PLAYER_GLOW 0x45474DD8 // and the next seven
static graph::Surface *glow_strip_tex[4];      // top, bottom, left, right; kept for good
static graph::Surface *glow_corner_tex[2][4];  // card radius, panel radius; kept for good
static ui::Widget *lock_glow[GLOW_PIECES], *player_glow[GLOW_PIECES];
static ui::Widget *vis_lock_anchor; // the lock screen's clock layer: the visualizer goes behind it

// d px from the line, out positive: 1 on the line, falling off to 0.
static uint8_t glow_alpha(float d) {
	float g = d > 0.0f ? (float)GLOW_OUT : (float)GLOW_IN;
	float a = d < 0.0f ? -d : d;
	if (a <= 1.0f)
		return 255;
	float t = (a - 1.0f) / (g - 1.0f);
	if (t >= 1.0f)
		return 0;
	t = 1.0f - t;
	return (uint8_t)(t * t * 255.0f);
}

static graph::Surface *glow_strip_texture(int k) {
	if (glow_strip_tex[k])
		return glow_strip_tex[k];
	const int t = GLOW_OUT + GLOW_IN;
	static uint8_t px[(GLOW_OUT + GLOW_IN) * GLOW_LEN * 4];
	int w = k < 2 ? GLOW_LEN : t, h = k < 2 ? t : GLOW_LEN;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			float c = (k < 2 ? y : x) + 0.5f;
			float d = (k == 0 || k == 2) ? GLOW_OUT - c : c - GLOW_IN;
			uint8_t *o = px + (y * w + x) * 4;
			o[0] = o[1] = o[2] = 0xFF;
			o[3] = glow_alpha(d);
		}
	graph::SurfacePool *pool = paf_default_surface_pool();
	if (looks_like_object(pool))
		glow_strip_tex[k] = pixels_texture(px, w, h, pool);
	return glow_strip_tex[k];
}

static graph::Surface *glow_corner_texture(int which, int k) {
	if (glow_corner_tex[which][k])
		return glow_corner_tex[which][k];
	const int r = which ? PANEL_RADIUS : CARD_RADIUS, s = GLOW_OUT + r;
	static uint8_t px[(GLOW_OUT + PANEL_RADIUS) * (GLOW_OUT + PANEL_RADIUS) * 4];
	for (int y = 0; y < s; y++)
		for (int x = 0; x < s; x++) {
			// The top left's, mirrored for the others: the circle's middle at (s, s).
			float ux = x + 0.5f, uy = y + 0.5f;
			if (k == 1 || k == 3)
				ux = s - ux;
			if (k >= 2)
				uy = s - uy;
			float dx = s - ux, dy = s - uy;
			uint8_t *o = px + (y * s + x) * 4;
			o[0] = o[1] = o[2] = 0xFF;
			o[3] = glow_alpha(__builtin_sqrtf(dx * dx + dy * dy) - r);
		}
	graph::SurfacePool *pool = paf_default_surface_pool();
	if (looks_like_object(pool))
		glow_corner_tex[which][k] = pixels_texture(px, s, s, pool);
	return glow_corner_tex[which][k];
}

static void glow_texture(ui::Widget *w, graph::Surface *tex) {
	if (w && tex) {
		SurfaceRef ref = {tex};
		paf_plane_set_texture(w, &ref, 0, 0);
	}
}

// The glow round the rectangle w x h with its middle at (x, y), in Paf's
// terms (y up), its corners rounded as the card's (which 0) or the panel's (1).
static void make_glow(Plugin *plugin, ui::Widget *parent, uint32_t id, float x, float y, float w, float h, int which,
                      ui::Widget **pieces) {
	const float r = (float)(which ? PANEL_RADIUS : CARD_RADIUS), t = (float)(GLOW_OUT + GLOW_IN);
	const float s = (float)GLOW_OUT + r, shift = (GLOW_OUT - GLOW_IN) / 2.0f;
	const float left = x - w / 2, right = x + w / 2, top = y + h / 2, bottom = y - h / 2;
	pieces[0] = make(plugin, parent, "plane", id, STYLE_PANEL, x, top + shift, w - 2 * r, t);
	pieces[1] = make(plugin, parent, "plane", id + 1, STYLE_PANEL, x, bottom - shift, w - 2 * r, t);
	pieces[2] = make(plugin, parent, "plane", id + 2, STYLE_PANEL, left - shift, y, t, h - 2 * r);
	pieces[3] = make(plugin, parent, "plane", id + 3, STYLE_PANEL, right + shift, y, t, h - 2 * r);
	for (int k = 0; k < 4; k++)
		glow_texture(pieces[k], glow_strip_texture(k));
	for (int k = 0; k < 4; k++) {
		float cx = (k == 0 || k == 2) ? left - GLOW_OUT + s / 2 : right + GLOW_OUT - s / 2;
		float cy = k < 2 ? top + GLOW_OUT - s / 2 : bottom - GLOW_OUT + s / 2;
		pieces[4 + k] = make(plugin, parent, "plane", id + 4 + k, STYLE_PANEL, cx, cy, s, s);
		glow_texture(pieces[4 + k], glow_corner_texture(which, k));
	}
	for (int i = 0; i < GLOW_PIECES; i++)
		if (pieces[i])
			pieces[i]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
}

static void color_glow(ui::Widget **pieces, const float *c, float a) {
	for (int i = 0; i < GLOW_PIECES; i++)
		if (looks_like_object(pieces[i]))
			pieces[i]->SetColor(math::v4(c[0], c[1], c[2], a));
}

// ---- the colour flow: the lock screen in the cover's colours ----
//
// The lock screen page (power_manage_plugin.rco, page 0xA3C0A317) holds, back
// to front: a group (0xE741A1DC) the peel shows behind the card, which
// Fruitpeel draws its picture in and which is left alone; the card, a
// peelable widget that takes no colour (shell.cpp found the same on the
// LiveArea's); the clock and date (group 0xCDB7FA69); the notifications
// (group 0xF8423B8D); then Engram's player. So the card's colour is a rounded
// plane of Engram's of the cover's background colour, put just behind the
// clock, over the card; it fades with the player as a finger peels, so the
// group behind the card shows as it would. The clock, the notifications'
// panels and the player take the cover's text colours.
#define LOCK_CLOCK_LAYER 0xCDB7FA69
#define LOCK_NOTICE_PANEL 0x162D2A4E // plane, 24% (style 0x1C50)
#define LOCK_NOTICE_LIST 0xAA713A89
#define LOCK_NOTICE_BACK 0xD5558737 // each notification's plane, 12%
#define LOCK_NOTICE_LINE 0xA9FCABDC // and its line, 24%
static const uint32_t CLOCK_TEXT_IDS[] = {0xC8692D70, 0x30FEE548, 0xC88F03E2, 0x20990D54,
                                          0x162ACD9F, 0xFD7D0988, 0xAD9A1BEE};
#define CLOCK_TEXTS (int)(sizeof(CLOCK_TEXT_IDS) / sizeof(CLOCK_TEXT_IDS[0]))
// The card, on screen (34, 66) to (927, 510): its middle in Paf's terms.
#define CARD_X 0.0f
#define CARD_Y -16.0f
#define CARD_W 894.0f
#define CARD_H 444.0f
#define TINT_ALPHA 0.85f   // the colour over the card; the picture shows a little through
#define COLOR_EASE_S 0.35f // song to song

extern "C" int paf_widget_set_behind(ui::Widget *self, ui::Widget *target) asm("_ZN3paf2ui6Widget14SetBehind_coreEPS1_");

#define TINT_PIECES 8
static ui::Widget *tint_piece[TINT_PIECES];

// Round the card, out to the screen's edges: the cover's background colour,
// darker, so the card stands out on it. Four planes around the card, and its
// corners rounded from outside. Only outside the card, so none of it is what
// the peel shows behind the card. The card with its outline, on screen: x 32
// to 928, y 64 to 512.
#define ID_FRAME_PIECE 0x45474DA0 // and the next seven
#define FRAME_PIECES 8
#define FRAME_SHADE 0.6f // of the background colour
#define OUT_L 32
#define OUT_R 928
#define OUT_T 64
#define OUT_B 512
static ui::Widget *frame_piece[FRAME_PIECES];

// A plane over the screen rectangle (x0, y0) to (x1, y1), in pixels from the top left.
static ui::Widget *screen_rect(Plugin *plugin, ui::Widget *parent, uint32_t id, float x0, float y0, float x1, float y1) {
	return make(plugin, parent, "plane", id, STYLE_PANEL, (x0 + x1) / 2 - 480.0f, 272.0f - (y0 + y1) / 2, x1 - x0, y1 - y0);
}

// The card's outline, between the colour over the card and the frame round
// it: on screen 1 px at the sides (x 32, x 927), 2 px at the top (y 64-65)
// and bottom (y 510-511), measured from a screenshot (2026-12-03). It lets the
// picture behind show through, so it's coloured too. Its corners are each a
// crescent: inside the frame's rounding, outside the card colour's.
#define ID_EDGE_PIECE 0x45474DB0 // and the next seven
#define EDGE_PIECES 8
static ui::Widget *edge_piece[EDGE_PIECES];
static graph::Surface *edge_corner_tex[4]; // kept for good

static graph::Surface *edge_corner_texture(int k) {
	if (edge_corner_tex[k])
		return edge_corner_tex[k];
	const int r = CARD_RADIUS;
	static uint8_t px[CARD_RADIUS * CARD_RADIUS * 4];
	// Top left, in eighths of a pixel from the tile's top left (screen 32, 64):
	// the frame's circle has its middle at (16, 16), the card colour's at (17, 18).
	const int rr = r * 8 * r * 8;
	for (int y = 0; y < r; y++) // top row first
		for (int x = 0; x < r; x++) {
			int in = 0;
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 4; i++) {
					int ux = x * 8 + i * 2 + 1, uy = y * 8 + j * 2 + 1;
					if (k == 1 || k == 3)
						ux = r * 8 - ux; // mirrored for the right
					if (k >= 2)
						uy = r * 8 - uy; // and the bottom
					int ox = ux - 16 * 8, oy = uy - 16 * 8, ix = ux - 17 * 8, iy = uy - 18 * 8;
					in += ox * ox + oy * oy <= rr && ix * ix + iy * iy > rr;
				}
			uint8_t *o = px + (y * r + x) * 4;
			o[0] = o[1] = o[2] = 0xFF;
			o[3] = (uint8_t)(in * 255 / 16);
		}
	graph::SurfacePool *pool = paf_default_surface_pool();
	if (looks_like_object(pool))
		edge_corner_tex[k] = pixels_texture(px, r, r, pool);
	return edge_corner_tex[k];
}

static void make_edge(Plugin *plugin, ui::Widget *parent) {
	uint32_t id = ID_EDGE_PIECE;
	const int r = CARD_RADIUS;
	edge_piece[0] = screen_rect(plugin, parent, id++, OUT_L + r, OUT_T, OUT_R - r, OUT_T + 2);
	edge_piece[1] = screen_rect(plugin, parent, id++, OUT_L + r, OUT_B - 2, OUT_R - r, OUT_B);
	edge_piece[2] = screen_rect(plugin, parent, id++, OUT_L, OUT_T + r, OUT_L + 1, OUT_B - r);
	edge_piece[3] = screen_rect(plugin, parent, id++, OUT_R - 1, OUT_T + r, OUT_R, OUT_B - r);
	for (int k = 0; k < 4; k++) {
		float x0 = (k == 0 || k == 2) ? OUT_L : OUT_R - r, y0 = k < 2 ? OUT_T : OUT_B - r;
		ui::Widget *c = screen_rect(plugin, parent, id++, x0, y0, x0 + r, y0 + r);
		graph::Surface *tex = edge_corner_texture(k);
		if (c && tex) {
			SurfaceRef ref = {tex};
			paf_plane_set_texture(c, &ref, 0, 0);
		}
		edge_piece[4 + k] = c;
	}
}

static void make_frame(Plugin *plugin, ui::Widget *parent) {
	uint32_t id = ID_FRAME_PIECE;
	frame_piece[0] = screen_rect(plugin, parent, id++, 0, 0, 960, OUT_T);
	frame_piece[1] = screen_rect(plugin, parent, id++, 0, OUT_B, 960, 544);
	frame_piece[2] = screen_rect(plugin, parent, id++, 0, OUT_T, OUT_L, OUT_B);
	frame_piece[3] = screen_rect(plugin, parent, id++, OUT_R, OUT_T, 960, OUT_B);
	const float r = (float)CARD_RADIUS;
	for (int k = 0; k < 4; k++) {
		float x0 = (k == 0 || k == 2) ? OUT_L : OUT_R - r, y0 = k < 2 ? OUT_T : OUT_B - r;
		ui::Widget *c = screen_rect(plugin, parent, id++, x0, y0, x0 + r, y0 + r);
		graph::Surface *tex = corner_texture(2, k);
		if (c && tex) {
			SurfaceRef ref = {tex};
			paf_plane_set_texture(c, &ref, 0, 0);
		}
		frame_piece[4 + k] = c;
	}
}

// The card's colour: a rounded rectangle over the whole card, the peel's
// corner too (its flap and the black behind it read as card).
static void make_card_wash(Plugin *plugin, ui::Widget *parent) {
	make_rounded(plugin, parent, ID_TINT_PIECE, STYLE_PANEL, CARD_X, CARD_Y, CARD_W, CARD_H, 1, tint_piece);
	tint_piece[ROUND_PIECES] = NULL;
}
static ui::Widget *clock_text[CLOCK_TEXTS];
static ui::Widget *notice_panel, *notice_list;
static Palette cur_pal;
static float cur_s;               // how much of the cover's colours shows, 0 to 1
static float applied_fade = -1.0f;
// Music Pulse: the card's outline brightens with the music, 0 to 1. The
// level's measured against the song's own recent loudness, so quiet songs
// pulse too: its peak (falling slowly) and its average.
static int pulse_mode, applied_pulse_mode = -1; // enum MusicPulse
static int pulse_source, measured_source = -1;  // enum PulseSource
static float pulse, applied_pulse = -1.0f, level_peak, level_avg;
#define PULSE_ATTACK_S  0.03f
#define PULSE_RELEASE_S 0.22f
#define PEAK_FALL_S     4.0f
#define AVG_S           0.6f
#define PEAK_MIN        150.0f // the highs are quiet beside the rest
// How far toward white the outline goes at the top of a pulse, and the glow
// round it: a little, so they stay the outline's colour (0.75 and 0.7 looked
// mostly white, 2026-12-03).
#define PULSE_WHITE     0.3f
#define GLOW_WHITE      0.15f
#define GLOW_GAIN       1.4f  // the glow's alpha to the pulse: full a little before the pulse's top
// How much of the cover's colours each part shows, 0 to 1: the lock screen
// (the card, round it, the clock, the notifications) and the player. Each
// follows the colour flow setting, eased, so a change fades.
static float lock_m, player_m;
static float applied_lock, applied_player; // 0: as the system left them
static float solid_m, applied_tint_a; // Transparent Background off: solid_m 1, the colour solid
static float applied_panel_q;
static Palette applied_pal;
static uint64_t color_frame_at;
static int notice_ticks;

static void build_colors(Plugin *plugin, ui::Scene *scene) {
	ui::Widget *clock_layer = find_widget(scene, LOCK_CLOCK_LAYER, 0);
	for (int i = 0; i < CLOCK_TEXTS; i++)
		clock_text[i] = clock_group ? find_widget(clock_group, CLOCK_TEXT_IDS[i], 0) : NULL;
	notice_panel = find_widget(scene, LOCK_NOTICE_PANEL, 0);
	notice_list = find_widget(scene, LOCK_NOTICE_LIST, 0);
	if (!clock_layer) {
		log_line("music player: no clock layer: the card isn't coloured\n");
		for (int i = 0; i < TINT_PIECES; i++)
			tint_piece[i] = NULL;
		for (int i = 0; i < FRAME_PIECES; i++)
			frame_piece[i] = NULL;
		for (int i = 0; i < EDGE_PIECES; i++)
			edge_piece[i] = NULL;
		for (int i = 0; i < GLOW_PIECES; i++)
			lock_glow[i] = NULL;
		return;
	}
	make_card_wash(plugin, scene);
	make_frame(plugin, scene);
	make_edge(plugin, scene);
	for (int i = 0; i < EDGE_PIECES; i++)
		if (edge_piece[i]) {
			edge_piece[i]->SetColor(math::v4(0.0f, 0.0f, 0.0f, 0.0f));
			paf_widget_set_behind(edge_piece[i], clock_layer);
		}
	for (int i = 0; i < FRAME_PIECES; i++)
		if (frame_piece[i]) {
			frame_piece[i]->SetColor(math::v4(0.0f, 0.0f, 0.0f, 0.0f));
			paf_widget_set_behind(frame_piece[i], clock_layer);
		}
	for (int i = 0; i < TINT_PIECES; i++)
		if (tint_piece[i]) {
			tint_piece[i]->SetColor(math::v4(0.0f, 0.0f, 0.0f, 0.0f));
			paf_widget_set_behind(tint_piece[i], clock_layer); // over the card, under the clock
		}
	// Music Pulse's glow round the card's outline, put behind the clock last:
	// in front of the card's colour and the frame. Put there before them, the
	// solid colour (Transparent Background off) hid it (2026-12-03).
	make_glow(plugin, scene, ID_LOCK_GLOW, (OUT_L + OUT_R) / 2.0f - 480.0f, 272.0f - (OUT_T + OUT_B) / 2.0f,
	          (float)(OUT_R - OUT_L), (float)(OUT_B - OUT_T), 0, lock_glow);
	for (int i = 0; i < GLOW_PIECES; i++)
		if (lock_glow[i])
			paf_widget_set_behind(lock_glow[i], clock_layer);
	vis_lock_anchor = clock_layer; // the visualizer's made when it's first wanted
	applied_lock = applied_player = 0.0f; // new widgets, as the system made them
	applied_fade = applied_pulse = -1.0f;
	log_line("music player: colour flow: clock layer %p, %d clock texts, notifications %p %p\n", clock_layer,
	         (int)(clock_text[0] != NULL) + (int)(clock_text[2] != NULL) + (int)(clock_text[4] != NULL), notice_panel,
	         notice_list);
}

// ---- the visualizer (Lock Screen > Music Player > Visualizer) ----
//
// After the iOS tweak Mitsuha (c0ldra1n; Mitsuha Infinity by Nepeta; Mitsuha
// Forever by ConorTheDev and Ryan Nair), its options the same: a wave, bars,
// a line, dots or Siri's three waves moving with the music, across the
// bottom of the lock screen's card or behind the cover in the player. Written
// for Engram from its option list; none of its code.
//
// engram_kernel.skprx hands over the last buffer the music sent (1024 samples,
// mono, about 23 ms). Each point is a band of a 1024 point FFT, log-spaced
// from about 43 Hz to 5 kHz: bass on the left, treble on the right. A band's
// height is two things together: how loud it is against the song's loudest
// band (in dB), and how far it jumps over its own last half second, so a
// steady loud bass doesn't sit at the top and every hit moves.
//
// The wave is water: still at its level when the music is quiet, rippling up
// and down from it, its ends held at the level. As Mitsuha's (its MIT
// library, libmitsuhaforever, read for how it moves): two waves, the second
// the first's shape a quarter second late, behind it and fainter, so they
// ripple apart and back. Each point is a spring, pulled to its band's level,
// tugged by its neighbours and a little bouncy, so it wobbles like water.
//
// Paf draws only rectangles (textured), so the wave is columns side by side,
// each a rectangle and a stretched triangle on top for its slope; the line
// short turned pieces end to end; a bar's round top a stretched half disc.
// All are planes from one pool per place, made as they're first wanted, in
// order: a plane is in front of those before it.
extern "C" int engram_kernel_samples(void *buf, int max);
float fsin(float x);
float fcos(float x);

#define VIS_N 1024           // samples, and the FFT's size
#define VIS_MAX_POINTS 32
#define VIS_FPS 15.0f        // readings a second; the drawing eases between them every frame
#define VIS_POOL_MAX 160     // planes in a place (each a little of Paf's heap, which screenshots need)
#define VIS_TEX 32           // the textures' size
#define VIS_WAVES 3          // Siri's
#define ID_VIS 0x45470000    // | place << 12 | index
enum { VIS_WAVE, VIS_BAR, VIS_LINE, VIS_DOT, VIS_SIRI };
enum { VIS_COLOR_DYNAMIC, VIS_COLOR_SIRI, VIS_COLOR_CUSTOM };
enum { VIS_PLACE_OFF, VIS_PLACE_LOCK, VIS_PLACE_PLAYER };
enum { VP_LOCK, VP_PLAYER, VPLACES };
// VT_EASE_*: Siri's rounded slopes (a half cosine, flat at both ends), rising
// or falling, over the middle (UP) or under it (DOWN).
enum {
	VT_SOLID, VT_RISE, VT_FALL, VT_CAP, VT_DISC, VT_CORNER_L, VT_CORNER_R,
	VT_EASE_RISE_UP, VT_EASE_FALL_UP, VT_EASE_RISE_DOWN, VT_EASE_FALL_DOWN, VTEXES,
	VT_NONE = 0xFF
};
// Siri: a wave's columns run from each bump's foot to its peak and on to the
// next foot (at most this many), each a middle and a rounded slope above and
// below it (3 planes).
#define VIS_SIRI_COLS 14

// Each setting's list index to its value (settings.cpp has the names).
static const int VIS_POINTS_V[] = {4, 6, 8, 12, 16, 24, 32};
static const float VIS_PX_V[] = {1, 2, 3, 5, 7, 10};
static const float VIS_RADIUS_V[] = {0, 2, 5, 10, 20, 30};
static const float VIS_ALPHA_V[] = {0.1f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f};
static const float VIS_WATER_V[] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.75f}; // of the height
static const float VIS_GAIN_V[] = {0.25f, 0.5f, 0.75f, 1, 1.5f, 2, 3};
static const float VIS_CUSTOM_V[][3] = {{1, 1, 1},          {0, 0, 0},       {0.95f, 0.2f, 0.2f}, {1, 0.55f, 0.1f},
                                        {1, 0.9f, 0.2f},    {0.25f, 0.85f, 0.35f}, {0.2f, 0.9f, 0.95f},
                                        {0.25f, 0.45f, 1},  {0.65f, 0.35f, 0.95f}, {1, 0.4f, 0.7f}};
static const float VIS_SIRI_RGB[3][3] = {{1.0f, 0.27f, 0.58f}, {0.2f, 0.6f, 1.0f}, {0.3f, 0.95f, 0.6f}};

// A place's area, in its parent's terms (y up): left, width, floor, top.
static inline float vis_sqrt(float x);

// Wall to wall, its bottom corners rounded as the card's or the panel's (r).
struct VisArea {
	float x0, wd, yb, top, r;
	int cols, pieces;
};
static const VisArea VIS_AREA[VPLACES] = {
	// The lock screen's card: its colour's rounded rectangle (make_card_wash),
	// inside the outline (x 33 to 926, y 66 to 509 on screen).
	{CARD_X - CARD_W / 2, CARD_W, CARD_Y - CARD_H / 2, CARD_Y + CARD_H / 2, (float)CARD_RADIUS, 38, 56},
	// The player's panel (make_rounded_panel), top to bottom.
	{-PANEL_W / 2, PANEL_W, -PANEL_H / 2, PANEL_H / 2, (float)PANEL_RADIUS, 24, 40},
};

// How far up the rounded corners lift the floor, x from the area's left.
static float vis_corner_lift(const VisArea &ar, float x) {
	float dx = x - ar.x0, dr = ar.x0 + ar.wd - x;
	if (dr < dx)
		dx = dr;
	if (dx < 0.0f)
		dx = 0.0f;
	if (dx >= ar.r)
		return 0.0f;
	float k = ar.r - dx;
	float q = ar.r * ar.r - k * k;
	return ar.r - (q > 0.0f ? vis_sqrt(q) : 0.0f);
}

static ui::Widget *vis_w[VPLACES][VIS_POOL_MAX];
static uint8_t vis_tex_of[VPLACES][VIS_POOL_MAX];
static bool vis_turned[VPLACES][VIS_POOL_MAX];
static int vis_count[VPLACES]; // made
static int vis_used[VPLACES];  // shown at the last draw: the rest are hidden
static graph::Surface *vis_tex[VTEXES]; // kept for good
// Its big buffers (about 34 KB), in Paf's heap, made the first time it's on:
// as statics they were SceShell's own memory, which it hasn't to spare.
struct VisWork {
	int16_t samples[VIS_N];
	float re[VIS_N], im[VIS_N], window[VIS_N], cos[VIS_N / 2], sin[VIS_N / 2];
	float hist[64][VIS_MAX_POINTS];
	uint8_t px[VIS_TEX * VIS_TEX * 4];
};
static VisWork *vis_work;
#define vis_samples (vis_work->samples)
#define vis_re (vis_work->re)
#define vis_im (vis_work->im)
#define vis_window (vis_work->window)
#define vis_cos (vis_work->cos)
#define vis_sin (vis_work->sin)
#define vis_hist (vis_work->hist)
static bool vis_tables;
// vis_target: the last reading, 0 to 1 (gain in); vis_v: eased to it each frame.
static float vis_target[VIS_MAX_POINTS], vis_v[VIS_MAX_POINTS], vis_avg_db[VIS_MAX_POINTS];
static float vis_peak_db = 60.0f;
static float vis_siri[VIS_WAVES], vis_phase[VIS_WAVES];
// Drift (2026-12-04, kept 2026-12-05): each of Siri's waves slides on its
// own. When its music jumps it picks a new spot, left or right at random, and
// goes there the faster the louder it is; in quiet it eases home. Build with
// SIRI_DRIFT 0 for waves that stay in place.
#ifndef SIRI_DRIFT
#define SIRI_DRIFT 1
#endif
__attribute__((unused)) static float vis_drift[VIS_WAVES], vis_drift_to[VIS_WAVES], vis_drift_avg[VIS_WAVES], vis_drift_wait[VIS_WAVES];
static uint32_t vis_drift_seed = 0x2545F491u;
__attribute__((unused)) static float vis_drift_rand(void) { // -1 to 1
	vis_drift_seed = vis_drift_seed * 1664525u + 1013904223u;
	return (float)(vis_drift_seed >> 8) / 8388608.0f - 1.0f;
}
static float vis_show, vis_rgb[3] = {1, 1, 1};
// The water's springs, and its shapes a moment ago for the wave behind.
#define VIS_SPRING_K 140.0f   // pull to the level: about 1.9 bounces a second
#define VIS_SPRING_D 7.5f     // damping: a little overshoot, a wobble
#define VIS_SPRING_NEAR 70.0f // pull toward the neighbours: ripples spread
#define VIS_SUB_DELAY 0.25f   // the wave behind: this many seconds late
#define VIS_SUB_ALPHA 0.55f   // and this much as solid
#define VIS_HISTORY 64
static float vis_y[VIS_MAX_POINTS], vis_vel[VIS_MAX_POINTS];
static uint64_t vis_hist_at[VIS_HISTORY];
static int vis_hist_head;
static uint64_t vis_tick_at, vis_frame_at;
static float vis_drawn_fade = -1.0f;
static VisSettings vis_applied;
static bool vis_known, vis_have;
static int vis_logged = -2;

static void vis_forget(void) {
	for (int p = 0; p < VPLACES; p++) {
		for (int i = 0; i < VIS_POOL_MAX; i++) {
			vis_w[p][i] = NULL;
			vis_tex_of[p][i] = VT_NONE;
			vis_turned[p][i] = false;
		}
		vis_count[p] = vis_used[p] = 0;
	}
	vis_lock_anchor = NULL;
	vis_show = 0.0f;
	vis_drawn_fade = -1.0f;
}

// log2 and 2^x, close enough for dB and band edges.
static float vis_log2(float x) {
	union {
		float f;
		uint32_t i;
	} u = {x};
	float e = (float)(int)((u.i >> 23) & 255) - 128.0f;
	u.i = (u.i & 0x007FFFFF) | 0x3F800000;
	return e + (-0.34484843f * u.f + 2.02466578f) * u.f - 0.67487759f;
}

static float vis_exp2(float x) {
	int i = (int)x;
	if ((float)i > x)
		i--;
	float f = x - (float)i;
	union {
		float f;
		uint32_t i;
	} u;
	u.f = 1.0f + f * (0.6931472f + f * (0.2402265f + f * 0.0555041f));
	u.i += (uint32_t)i << 23;
	return u.f;
}

// The VFP's square root: __builtin_sqrtf calls libm's sqrtf for errno, which isn't linked.
static inline float vis_sqrt(float x) {
	float r;
	asm("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
	return r;
}

static float vis_atan2(float y, float x) {
	float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
	float mx = ax > ay ? ax : ay;
	if (mx < 1e-6f)
		return 0.0f;
	float a = (ax > ay ? ay : ax) / mx, s = a * a;
	float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
	if (ay > ax)
		r = 1.57079637f - r;
	if (x < 0)
		r = 3.14159274f - r;
	return y < 0 ? -r : r;
}

static inline float vis_clamp(float x, float lo, float hi) {
	return x < lo ? lo : x > hi ? hi : x;
}

static void vis_make_tables(void) {
	if (vis_tables)
		return;
	const float two_pi = 6.2831853f;
	for (int n = 0; n < VIS_N; n++)
		vis_window[n] = 0.5f - 0.5f * fcos(two_pi * n / VIS_N);
	for (int k = 0; k < VIS_N / 2; k++) {
		vis_cos[k] = fcos(two_pi * k / VIS_N);
		vis_sin[k] = -fsin(two_pi * k / VIS_N);
	}
	vis_tables = true;
}

// In place, radix 2.
static void vis_fft(void) {
	for (int i = 1, j = 0; i < VIS_N; i++) {
		int bit = VIS_N >> 1;
		for (; j & bit; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if (i < j) {
			float t = vis_re[i];
			vis_re[i] = vis_re[j];
			vis_re[j] = t;
			t = vis_im[i];
			vis_im[i] = vis_im[j];
			vis_im[j] = t;
		}
	}
	for (int len = 2; len <= VIS_N; len <<= 1) {
		int step = VIS_N / len, half = len >> 1;
		for (int i = 0; i < VIS_N; i += len)
			for (int k = 0; k < half; k++) {
				float wr = vis_cos[k * step], wi = vis_sin[k * step];
				int a = i + k, b = a + half;
				float xr = vis_re[b] * wr - vis_im[b] * wi, xi = vis_re[b] * wi + vis_im[b] * wr;
				vis_re[b] = vis_re[a] - xr;
				vis_im[b] = vis_im[a] - xi;
				vis_re[a] += xr;
				vis_im[a] += xi;
			}
	}
}

// The textures, white, row 0 at the top: solid; a triangle filled under the
// line from bottom left to top right (rise) or top left to bottom right
// (fall); a disc's top half (a bar's cap); a disc.
static graph::Surface *vis_texture(int t) {
	if (t < 0 || t >= VTEXES)
		return NULL;
	if (vis_tex[t])
		return vis_tex[t];
	uint8_t *px = vis_work->px;
	const int w = t == VT_SOLID ? 8 : VIS_TEX, h = t == VT_SOLID ? 8 : t == VT_CAP ? VIS_TEX / 2 : VIS_TEX;
	const float r = VIS_TEX / 2.0f;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			int in = 0;
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 4; i++) {
					float sx = x + (i + 0.5f) / 4, sy = y + (j + 0.5f) / 4;
					if (t == VT_SOLID)
						in++;
					else if (t == VT_RISE)
						in += (h - sy) <= sx; // height over the bottom, under the line
					else if (t == VT_FALL)
						in += (h - sy) <= (w - sx);
					else if (t >= VT_EASE_RISE_UP && t <= VT_EASE_FALL_DOWN) {
						// How far out from the middle the edge is, 0 to 1 across.
						float ux = sx / w;
						if (t == VT_EASE_FALL_UP || t == VT_EASE_FALL_DOWN)
							ux = 1.0f - ux;
						float edge = 0.5f - 0.5f * fsin(3.14159265f * ux + 1.5707963f); // (1 - cos) / 2
						float out = t <= VT_EASE_FALL_UP ? (h - sy) / h : sy / h;      // UP: from the bottom
						in += out <= edge;
					}
					else if (t == VT_CORNER_L || t == VT_CORNER_R) {
						// A bottom corner: inside the circle round its top inner corner.
						float dx = t == VT_CORNER_L ? w - sx : sx, dy = sy;
						in += dx * dx + dy * dy <= (float)(w * w);
					}
					else {
						// The half disc's bottom row is the disc's middle: its flat side.
						float dx = sx - r, dy = sy - r;
						in += dx * dx + dy * dy <= r * r;
					}
				}
			uint8_t *o = px + (y * w + x) * 4;
			o[0] = o[1] = o[2] = 0xFF;
			o[3] = (uint8_t)(in * 255 / 16);
		}
	graph::SurfacePool *pool = paf_default_surface_pool();
	if (looks_like_object(pool))
		vis_tex[t] = pixels_texture(px, w, h, pool);
	return vis_tex[t];
}

// A place's pool, made up to `want` planes (as they're first wanted).
static int vis_grow(Plugin *plugin, int p, int want) {
	if (want > VIS_POOL_MAX)
		want = VIS_POOL_MAX;
	if (vis_count[p] >= want)
		return vis_count[p];
	ui::Widget *parent = p == VP_LOCK ? (ui::Widget *)built_for : mp_holder;
	ui::Widget *anchor = p == VP_LOCK ? vis_lock_anchor : mp_label;
	if (!looks_like_object(parent) || !looks_like_object(anchor))
		return vis_count[p];
	int from = vis_count[p];
	for (int i = from; i < want; i++) {
		ui::Widget *w = make(plugin, parent, "plane", ID_VIS | (p << 12) | i, STYLE_PANEL, 0.0f, 0.0f, 0.0f, 0.0f);
		if (!w)
			break;
		vis_w[p][i] = w;
		vis_tex_of[p][i] = VT_NONE;
		vis_turned[p][i] = false;
		w->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
		// Lock screen: under the clock (and so the player), over the card's
		// colour. Player: under its label and everything made after it (the
		// covers, the text, the buttons), over the panel. Each in front of the
		// last.
		paf_widget_set_behind(w, anchor);
		vis_count[p] = i + 1;
	}
	log_line("visualizer: %d planes in the %s\n", vis_count[p], p == VP_LOCK ? "lock screen" : "player");
	return vis_count[p];
}

// Plane i of place p: its texture, then where it goes (middle x, y), its size,
// colour and how solid.
static void vis_put(int p, int i, int tex, float x, float y, float wd, float ht, const float *rgb, float a) {
	if (i >= vis_count[p] || !vis_w[p][i])
		return;
	ui::Widget *w = vis_w[p][i];
	if (vis_tex_of[p][i] != tex) {
		graph::Surface *t = vis_texture(tex);
		if (t) {
			SurfaceRef ref = {t};
			paf_plane_set_texture(w, &ref, 0, 0);
			vis_tex_of[p][i] = (uint8_t)tex;
		}
	}
	if (vis_turned[p][i]) {
		w->SetRot(math::v4(0.0f, 0.0f, 0.0f, 0.0f));
		vis_turned[p][i] = false;
	}
	w->SetSize(math::v4(wd, ht, 0.0f, 0.0f));
	w->SetPos(math::v4(x, y, 0.0f, 0.0f));
	w->SetColor(math::v4(rgb[0], rgb[1], rgb[2], a));
}

// Across the visualizer, u 0 to 1: its colour.
static void vis_color_at(const VisSettings *s, float u, float *rgb) {
	if (s->color == VIS_COLOR_CUSTOM) {
		for (int i = 0; i < 3; i++)
			rgb[i] = VIS_CUSTOM_V[s->custom][i];
	} else if (s->color == VIS_COLOR_SIRI) {
		float t = u * 2.0f;
		int a = t < 1.0f ? 0 : 1;
		t -= a;
		for (int i = 0; i < 3; i++)
			rgb[i] = VIS_SIRI_RGB[a][i] + (VIS_SIRI_RGB[a + 1][i] - VIS_SIRI_RGB[a][i]) * t;
	} else {
		for (int i = 0; i < 3; i++)
			rgb[i] = vis_rgb[i];
	}
}

// The points as a smooth curve, u 0 to 1 across (Catmull-Rom).
enum { VC_SPREAD, VC_PINNED, VC_FLAT };
// VC_PINNED (the water): the two ends are points of their own at 0, at u 0
// and 1 exactly, the points evenly between, and it may dip under 0.
// VC_FLAT (the line): laid out the same, the ends at the first and last
// points' heights, so it meets the walls level. VC_SPREAD: each point in the
// middle of its share, the end points carrying on, 0 to 1.
static float vis_curve(const float *vv, int n, float u, int mode) {
	float q[4], t;
	const bool pinned = mode == VC_PINNED;
	if (mode != VC_SPREAD) {
		// Points 0 and n + 1 are the ends; point k + 1 is vv[k].
		float s = u * (n + 1);
		int i = (int)s;
		if (i > n)
			i = n;
		t = s - (float)i;
		for (int k = 0; k < 4; k++) {
			int j = i - 1 + k;
			if (pinned)
				q[k] = j <= 0 || j >= n + 1 ? 0.0f : vv[j - 1];
			else
				q[k] = j <= 0 ? vv[0] : j >= n + 1 ? vv[n - 1] : vv[j - 1];
		}
	} else {
		float s = u * n - 0.5f;
		int i = (int)(s + 1.0f) - 1; // floor, s >= -0.5
		t = s - (float)i;
		for (int k = 0; k < 4; k++) {
			int j = i - 1 + k;
			q[k] = j < 0 ? vv[0] : j >= n ? vv[n - 1] : vv[j];
		}
	}
	float v = 0.5f * (2.0f * q[1] + (q[2] - q[0]) * t + (2.0f * q[0] - 5.0f * q[1] + 4.0f * q[2] - q[3]) * t * t +
	                  (3.0f * q[1] - q[0] - 3.0f * q[2] + q[3]) * t * t * t);
	return pinned ? vis_clamp(v, -1.0f, 1.0f) : vis_clamp(v, 0.0f, 1.0f);
}

// One reading of the music: vis_target, 0 to 1 for each band.
static void vis_measure(const VisSettings *s, int n, float dt) {
	int got = vis_known ? engram_kernel_samples(vis_samples, VIS_N) : -1;
	int count = got > 0 ? (got & 0xFFFF) : 0;
	float rate = got > 0 ? (float)((got >> 16) * 100) : 44100.0f;
	if (rate < 8000.0f)
		rate = 44100.0f;
	if (got != vis_logged && (got < 0 || vis_logged < 0)) {
		log_line("visualizer: music samples %s (0x%08X)\n", got > 0 ? "coming" : "not coming", (unsigned)got);
		vis_logged = got;
	}
	vis_have = count >= 64;
	if (!vis_have) {
		for (int j = 0; j < VIS_MAX_POINTS; j++)
			vis_target[j] = 0.0f;
		return;
	}
	vis_make_tables();
	for (int i = 0; i < VIS_N; i++) {
		vis_re[i] = i < count ? vis_samples[i] * vis_window[i] : 0.0f;
		vis_im[i] = 0.0f;
	}
	vis_fft();
	// The bands' edges in bins: log-spaced from bin 1 (43 Hz) to 5 kHz, each
	// at least a bin wide.
	const float hi_bin = 5000.0f * VIS_N / rate, ratio_log2 = vis_log2(hi_bin);
	float db[VIS_MAX_POINTS], loudest = -100.0f;
	int b0 = 1;
	for (int j = 0; j < n; j++) {
		int b1 = (int)(vis_exp2(ratio_log2 * (j + 1) / n) + 0.5f);
		if (b1 <= b0)
			b1 = b0 + 1;
		if (b1 > VIS_N / 2)
			b1 = VIS_N / 2;
		float sum = 0.0f;
		for (int b = b0; b < b1; b++)
			sum += vis_re[b] * vis_re[b] + vis_im[b] * vis_im[b];
		float pw = b1 > b0 ? sum / (b1 - b0) : 1.0f;
		// dB (10 log10 = 3.01 log2), tilted up 2.5 dB an octave: music has
		// less in the highs, and they should move too.
		db[j] = 3.0103f * vis_log2(pw + 1.0f) + 2.5f * vis_log2((b0 + b1) * 0.5f);
		if (db[j] > loudest)
			loudest = db[j];
		b0 = b1;
	}
	// The song's loudest band, falling 4 dB a second when it's quieter.
	vis_peak_db -= 4.0f * dt;
	if (loudest > vis_peak_db)
		vis_peak_db = loudest;
	const float gain = VIS_GAIN_V[s->gain];
	float k_avg = dt / 0.5f;
	if (k_avg > 1.0f)
		k_avg = 1.0f;
	for (int j = 0; j < n; j++) {
		// Loud: against the loudest, 36 dB under it is nothing. Squared, so a
		// band at the top stays well under it until it jumps.
		float loud = vis_clamp((db[j] - (vis_peak_db - 36.0f)) / 36.0f, 0.0f, 1.0f);
		// Jump: over its own last half second, 9 dB is all the way.
		float jump = vis_clamp((db[j] - vis_avg_db[j]) / 9.0f, 0.0f, 1.0f);
		vis_avg_db[j] += (db[j] - vis_avg_db[j]) * k_avg;
		vis_target[j] = vis_clamp((0.55f * loud * loud + 0.45f * jump) * gain, 0.0f, 1.0f);
	}
	for (int j = n; j < VIS_MAX_POINTS; j++)
		vis_target[j] = 0.0f;
}

// Each frame: the points eased to the last reading (quick up, slower down),
// Siri's waves, and the water's springs (with its shape kept for the wave
// behind). Whether anything still moves.
static bool vis_step(const VisSettings *s, int n, float dt, uint64_t now) {
	bool moving = false;
	float up = vis_clamp(dt * 22.0f, 0.0f, 1.0f), down = vis_clamp(dt * 7.0f, 0.0f, 1.0f);
	for (int j = 0; j < VIS_MAX_POINTS; j++) {
		float x = j < n ? vis_target[j] : 0.0f, d = x - vis_v[j];
		vis_v[j] += d * (d > 0 ? up : down);
		if (d > 0.002f || d < -0.002f)
			moving = true;
	}
	if (s->style == VIS_SIRI) {
		for (int w = 0; w < VIS_WAVES; w++) {
			int a = n * w / VIS_WAVES, b = n * (w + 1) / VIS_WAVES;
			float sum = 0.0f, top = 0.0f;
			for (int j = a; j < b; j++) {
				sum += vis_v[j];
				if (vis_v[j] > top)
					top = vis_v[j];
			}
			// Half its loudest band: the average alone was too even to move
			// much (2026-12-04, "too slow").
			float x = b > a ? 0.5f * sum / (b - a) + 0.5f * top : 0.0f;
			vis_siri[w] += (x - vis_siri[w]) * vis_clamp(dt * (x > vis_siri[w] ? 24.0f : 12.0f), 0.0f, 1.0f);
			vis_phase[w] += dt * (4.5f + 1.5f * w);
			if (vis_phase[w] > 62.831853f)
				vis_phase[w] -= 62.831853f;
		}
#if SIRI_DRIFT
		for (int w = 0; w < VIS_WAVES; w++) {
			float lv = vis_siri[w];
			vis_drift_wait[w] -= dt;
			// A jump: over its own last second or so by enough.
			if (lv - vis_drift_avg[w] > 0.12f && vis_drift_wait[w] <= 0.0f) {
				vis_drift_seed ^= (uint32_t)now * (w + 1);
				float to = vis_drift_rand() * 3.4f;
				if ((to > vis_drift[w]) == (vis_drift_to[w] > vis_drift[w]) && vis_drift_rand() > 0.0f)
					to = -to; // often the other way, so it doesn't creep one way
				vis_drift_to[w] = to;
				vis_drift_wait[w] = 0.3f + 0.4f * (vis_drift_rand() + 1.0f) * 0.5f;
			}
			vis_drift_avg[w] += (lv - vis_drift_avg[w]) * vis_clamp(dt * 1.5f, 0.0f, 1.0f);
			if (lv < 0.08f) // quiet: home
				vis_drift_to[w] *= 1.0f - vis_clamp(dt * 0.8f, 0.0f, 1.0f);
			vis_drift[w] += (vis_drift_to[w] - vis_drift[w]) * vis_clamp(dt * (1.2f + 6.0f * lv), 0.0f, 1.0f);
		}
#endif
		moving = true;
	}
	if (s->style == VIS_WAVE) {
		// The water: each point pulled to its band's level, the bass the most
		// (Mitsuha's moves mostly with the bass), the ends held still.
		int steps = dt > 1.0f / 120 ? (int)(dt * 120.0f) + 1 : 1;
		float h = dt / steps, motion = 0.0f;
		for (int st = 0; st < steps; st++)
			for (int i = 0; i < n; i++) {
				float left = i > 0 ? vis_y[i - 1] : 0.0f, right = i + 1 < n ? vis_y[i + 1] : 0.0f;
				float u = n > 1 ? (float)i / (n - 1) : 0.0f;
				float target = vis_v[i] * (1.0f - 0.45f * u);
				float f = VIS_SPRING_K * (target - vis_y[i]) + VIS_SPRING_NEAR * (left + right - 2.0f * vis_y[i]) -
				          VIS_SPRING_D * vis_vel[i];
				vis_vel[i] += f * h;
				vis_y[i] += vis_vel[i] * h;
				if (vis_y[i] < -1.0f) {
					vis_y[i] = -1.0f;
					vis_vel[i] = 0.0f;
				}
			}
		for (int i = 0; i < n; i++)
			motion += (vis_vel[i] < 0 ? -vis_vel[i] : vis_vel[i]) + (vis_y[i] < 0 ? -vis_y[i] : vis_y[i]);
		for (int i = n; i < VIS_MAX_POINTS; i++)
			vis_y[i] = vis_vel[i] = 0.0f;
		vis_hist_head = (vis_hist_head + 1) % VIS_HISTORY;
		for (int i = 0; i < VIS_MAX_POINTS; i++)
			vis_hist[vis_hist_head][i] = vis_y[i];
		vis_hist_at[vis_hist_head] = now;
		if (motion > 0.002f)
			moving = true;
	}
	return moving;
}

// The water's shape `ago` seconds back (the oldest kept, if none so old).
static const float *vis_shape_ago(float ago, uint64_t now) {
	uint64_t want = now - (uint64_t)(ago * 1000000.0f);
	int best = vis_hist_head;
	for (int k = 0; k < VIS_HISTORY; k++) {
		int i = (vis_hist_head - k + VIS_HISTORY) % VIS_HISTORY;
		if (!vis_hist_at[i])
			break;
		best = i;
		if (vis_hist_at[i] <= want)
			break;
	}
	return vis_hist[best];
}

// The bars' widths and gaps, and how many at each side stand over a rounded
// corner.
static int vis_bar_geom(const VisArea &ar, const VisSettings *s, int n, float *bw, float *gap) {
	*gap = VIS_PX_V[s->bar_spacing];
	*bw = (ar.wd - *gap * (n - 1)) / n;
	if (*bw < 1.0f)
		*bw = 1.0f;
	int m = 0;
	while (m < n / 2 && (*bw + *gap) * m < ar.r)
		m++;
	return m;
}

// A rounded corner of radius r: how high its wall is t in from the side (and,
// as it's a circle, how far in it is t up from the floor).
static float vis_round(float r, float t) {
	if (t >= r)
		return 0.0f;
	if (t < 0.0f)
		t = 0.0f;
	float k = r - t, q = r * r - k * k;
	return r - (q > 0.0f ? vis_sqrt(q) : 0.0f);
}

static void vis_draw(Plugin *plugin, int p, const VisSettings *s, int n, float alpha) {
	const VisArea &ar = VIS_AREA[p];
	const float x0 = ar.x0, wd = ar.wd, yb = ar.yb;
	const float range = ar.top - yb; // the floor to the top
	const int cols = ar.cols;
	int want = 0;
	if (alpha > 0.002f) {
		if (s->style == VIS_WAVE)
			want = 2 * (2 * cols + 2); // behind: a rectangle and a triangle a column, two corners; in front
		else if (s->style == VIS_SIRI)
			want = VIS_WAVES * VIS_SIRI_COLS * 3;
		else if (s->style == VIS_BAR) {
			float bw, gap;
			want = 2 * n + 4 * vis_bar_geom(ar, s, n, &bw, &gap); // body, cap; corners
		} else if (s->style == VIS_LINE)
			want = ar.pieces;
		else
			want = n;
		want = vis_grow(plugin, p, want) < want ? vis_count[p] : want;
	}
	float rgb[3];
	if (s->style == VIS_WAVE && want) {
		uint64_t now = sceKernelGetProcessTimeWide();
		const float *shape[2] = {vis_shape_ago(VIS_SUB_DELAY, now), vis_y};
		// The still level; up from it to the top, down from it to the floor.
		const float level = range * VIS_WATER_V[s->water], up = range - level, down = level;
		// The end columns are the corners' width, each over a rounded corner
		// piece; the rest share what's between.
		const float r = ar.r, inner = (wd - 2 * r) / (cols - 2);
		for (int w = 0; w < 2; w++) {
			float a = w ? alpha : alpha * VIS_SUB_ALPHA;
			int base = w * (2 * cols + 2);
			float xl = x0, hl = level;
			for (int c = 0; c < cols; c++) {
				bool corner = c == 0 || c == cols - 1;
				float cwid = corner ? r : inner, xr = c == cols - 1 ? x0 + wd : xl + cwid, u = (xr - x0) / wd;
				float cv = c + 1 < cols ? vis_curve(shape[w], n, u, VC_PINNED) : 0.0f;
				float hr = level + cv * (cv > 0 ? up : down);
				float floor = corner ? r : 0.0f;
				float lo = hl < hr ? hl : hr, hi = hl < hr ? hr : hl;
				if (lo < floor)
					lo = floor;
				if (hi < floor)
					hi = floor;
				float um = (xl + xr) * 0.5f - x0;
				um /= wd;
				vis_color_at(s, s->color == VIS_COLOR_SIRI ? (w ? um : 1.0f - um) : um, rgb);
				int i = base + 2 * c;
				float xm = (xl + xr) * 0.5f;
				vis_put(p, i, VT_SOLID, xm, yb + (floor + lo) / 2, xr - xl, lo - floor, rgb,
				        lo - floor > 0.5f ? a : 0.0f);
				vis_put(p, i + 1, hr > hl ? VT_RISE : VT_FALL, xm, yb + (lo + hi) / 2, xr - xl, hi - lo, rgb,
				        hi - lo > 0.5f ? a : 0.0f);
				if (corner)
					vis_put(p, base + 2 * cols + (c ? 1 : 0), c ? VT_CORNER_R : VT_CORNER_L, xm, yb + r / 2, r, r,
					        rgb, a);
				xl = xr;
				hl = hr;
			}
		}
	} else if (s->style == VIS_SIRI && want) {
		// Along the bottom or the top they're half as tall, so they stay inside;
		// their ends taper to the middle line, clear of the rounded corners.
		const float half = s->siri_pos == 1 ? range / 2 : range / 4, pi = 3.14159265f;
		const float yc = s->siri_pos == 0 ? yb + half + 2.0f : s->siri_pos == 2 ? yb + range - half - 2.0f : yb + range / 2;
		for (int w = 0; w < VIS_WAVES; w++) {
			vis_color_at(s, w / 2.0f, rgb);
			float amp = half - 2.0f, f = 1.2f + 0.55f * w;
			const int band0 = n * w / VIS_WAVES, bands = n * (w + 1) / VIS_WAVES - band0;
			// The bumps stay where they are (a wave that ran across looked wrong,
			// 2026-12-04, and so did a sway): each grows and shrinks on its own.
			static const float SIRI_AT[VIS_WAVES] = {0.9f, 2.1f, 3.4f};
			// (Less of the angle is further right: with the drift, 4 pi more
			// keeps it above 0.)
			const float t = vis_phase[w], ph = SIRI_AT[w] + (SIRI_DRIFT ? 12.566371f - vis_drift[w] : 0.0f),
			            q = pi / 2, a = alpha * 0.6f;
			// Bumps: |sin| across, tapering to the ends, mirrored above and below
			// the middle. Its feet and peaks are where the angle is a multiple
			// of a quarter turn: a column between each, its edge a half cosine,
			// so every bump is round and meets the next flat.
			float us[VIS_SIRI_COLS + 1];
			int k = 0;
			us[k++] = 0.0f;
			for (int m = (int)(ph / q) + 1; k < VIS_SIRI_COLS; m++) {
				float u = (m * q - ph) / (2 * pi * f);
				if (u >= 0.999f)
					break;
				if (u > 0.001f)
					us[k++] = u;
			}
			us[k++] = 1.0f;
			auto height = [&](float u) {
				float th = 2 * pi * f * u + ph, env = fsin(pi * u), y = fsin(th);
				int bump = (int)(th / pi); // its feet are 0 high: a step here doesn't show
				// Its own band (the wave's bands in turn) with the wave's level,
				// and a little wobble so quiet ones still live.
				float band = bands > 0 ? vis_v[band0 + bump % bands] : 0.0f;
				float lvl = 0.5f * vis_siri[w] + 0.5f * band;
				float breath = (0.08f + 0.92f * lvl) * (0.85f + 0.15f * fsin(t * (1.0f + 0.1f * bump) + 2.1f * bump));
				y = (y < 0 ? -y : y) * env * env * amp * breath;
				return y < 0.5f ? 0.5f : y;
			};
			float hl = height(0.0f);
			for (int c = 0; c < VIS_SIRI_COLS; c++) {
				int i = (w * VIS_SIRI_COLS + c) * 3;
				if (c + 1 >= k) {
					for (int j = 0; j < 3; j++)
						vis_put(p, i + j, VT_SOLID, x0, yc, 0.0f, 0.0f, rgb, 0.0f);
					continue;
				}
				float hr = height(us[c + 1]);
				float xl = x0 + us[c] * wd, xr = x0 + us[c + 1] * wd, xm = (xl + xr) / 2, cwid = xr - xl;
				float lo = hl < hr ? hl : hr, hi = hl < hr ? hr : hl;
				bool up = hr > hl, slope = hi - lo > 0.25f;
				vis_put(p, i, VT_SOLID, xm, yc, cwid, 2 * lo, rgb, a);
				vis_put(p, i + 1, up ? VT_EASE_RISE_UP : VT_EASE_FALL_UP, xm, yc + (lo + hi) / 2, cwid, hi - lo, rgb,
				        slope ? a : 0.0f);
				vis_put(p, i + 2, up ? VT_EASE_RISE_DOWN : VT_EASE_FALL_DOWN, xm, yc - (lo + hi) / 2, cwid, hi - lo,
				        rgb, slope ? a : 0.0f);
				hl = hr;
			}
		}
	} else if (s->style == VIS_BAR && want) {
		float gap, bw;
		const int m = vis_bar_geom(ar, s, n, &bw, &gap);
		const float cr = ar.r;
		float r = VIS_RADIUS_V[s->bar_radius];
		if (r > bw / 2)
			r = bw / 2;
		const float yb0 = yb;
		for (int i = 0; i < n; i++) {
			float x = x0 + (bw + gap) * i + bw / 2;
			float h = vis_v[i] * range;
			if (h < 2.0f)
				h = 2.0f;
			vis_color_at(s, n > 1 ? (float)i / (n - 1) : 0.5f, rgb);
			// All on the floor. A bar over a rounded corner (m each side) has its
			// foot cut to the corner: below the wall's height at its outer side
			// (low), a curved piece along the wall and a straight one past it.
			float low = 0.0f;
			int side = i < m ? 0 : i >= n - m ? 1 : -1;
			if (side >= 0) {
				int j = side ? n - 1 - i : i;
				float a = (bw + gap) * j, b = a + bw, c = b < cr ? b : cr; // in from the wall
				low = vis_round(cr, a);
				if (low > h)
					low = h;
				float ae = vis_round(cr, low), yc = vis_round(cr, c); // the wall at that height; at c
				if (ae < a)
					ae = a;
				float aw = c - ae, ah = low - yc, sw = b - cr;
				float ax = side ? x0 + wd - (ae + c) / 2 : x0 + (ae + c) / 2;
				float sx = side ? x0 + wd - (cr + b) / 2 : x0 + (cr + b) / 2;
				int k = 2 * n + 2 * m * side + 2 * j;
				bool arc = aw > 0.5f && ah > 0.5f, strip = sw > 0.5f && low > 0.5f;
				vis_put(p, k, side ? VT_CORNER_R : VT_CORNER_L, ax, yb0 + (yc + low) / 2, arc ? aw : 0.0f,
				        arc ? ah : 0.0f, rgb, arc ? alpha : 0.0f);
				vis_put(p, k + 1, VT_SOLID, sx, yb0 + low / 2, strip ? sw : 0.0f, strip ? low : 0.0f, rgb,
				        strip ? alpha : 0.0f);
			}
			// Above that, the bar as ever: its body, its rounded cap.
			const float yb = yb0 + low;
			h -= low;
			if (h < 0.5f) {
				vis_put(p, 2 * i, VT_SOLID, x, yb, bw, 0.0f, rgb, 0.0f);
				vis_put(p, 2 * i + 1, VT_CAP, x, yb, bw, 0.0f, rgb, 0.0f);
			} else if (r < 0.5f) {
				vis_put(p, 2 * i, VT_SOLID, x, yb + h / 2, bw, h, rgb, alpha);
				vis_put(p, 2 * i + 1, VT_CAP, x, yb, bw, 0.0f, rgb, 0.0f);
			} else if (h > r) {
				vis_put(p, 2 * i, VT_SOLID, x, yb + (h - r) / 2, bw, h - r, rgb, alpha);
				vis_put(p, 2 * i + 1, VT_CAP, x, yb + h - r / 2, bw, r, rgb, alpha);
			} else {
				vis_put(p, 2 * i, VT_SOLID, x, yb, bw, 0.0f, rgb, 0.0f);
				vis_put(p, 2 * i + 1, VT_CAP, x, yb + h / 2, bw, h, rgb, alpha);
			}
		}
	} else if (s->style == VIS_LINE && want) {
		// Its floor is the top of the rounded corners, so it runs wall to wall
		// and meets them level (VC_FLAT); the pieces overlap a quarter of the
		// thickness at each end, so the line stops that far in.
		float th = VIS_PX_V[s->line];
		const float lx = x0 + th * 0.25f, lw = wd - th * 0.5f, ly = yb + ar.r + th / 2, lr = range - ar.r - th;
		float px = lx, py = ly + vis_curve(vis_v, n, 0.0f, VC_FLAT) * lr;
		for (int k = 0; k < ar.pieces; k++) {
			float u = (k + 1.0f) / ar.pieces;
			float x = lx + u * lw;
			float y = ly + vis_curve(vis_v, n, u, VC_FLAT) * lr;
			float dx = x - px, dy = y - py, len = vis_sqrt(dx * dx + dy * dy);
			vis_color_at(s, u, rgb);
			vis_put(p, k, VT_SOLID, (px + x) / 2, (py + y) / 2, len + th * 0.5f, th, rgb, alpha);
			if (k < vis_count[p] && vis_w[p][k]) {
				vis_w[p][k]->SetRot(math::v4(0.0f, 0.0f, vis_atan2(dy, dx), 0.0f));
				vis_turned[p][k] = true;
			}
			px = x;
			py = y;
		}
	} else if (s->style == VIS_DOT && want) {
		float d = VIS_PX_V[s->line] * 2.0f + 2.0f;
		for (int i = 0; i < n; i++) {
			float x = x0 + wd * (i + 0.5f) / n;
			vis_color_at(s, n > 1 ? (float)i / (n - 1) : 0.5f, rgb);
			float lift = vis_corner_lift(ar, x < x0 + wd / 2 ? x - d / 2 : x + d / 2);
			vis_put(p, i, VT_DISC, x, yb + lift + d / 2 + vis_v[i] * (range - d - lift), d, d, rgb, alpha);
		}
	}
	for (int i = want; i < vis_used[p] && i < vis_count[p]; i++)
		if (vis_w[p][i])
			vis_w[p][i]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
	vis_used[p] = want;
}

static void vis_frame(Plugin *plugin, bool on, const VisSettings *s) {
	uint64_t t = sceKernelGetProcessTimeWide();
	float dt = vis_frame_at ? (float)(t - vis_frame_at) / 1000000.0f : 0.0f;
	vis_frame_at = t;
	if (dt > 0.1f)
		dt = 0.1f;
	if (!vis_known) {
		vis_known = kernel_present() &&
		            *(const volatile uint32_t *)(uintptr_t)&engram_kernel_samples != UNRESOLVED_STUB;
		if (!vis_known && vis_logged == -2) {
			log_line("visualizer: the kernel plugin doesn't hand over the music\n");
			vis_logged = -3;
		}
	}
	bool lock_on = s->place == VIS_PLACE_LOCK;
	bool player_on = s->place == VIS_PLACE_PLAYER;
	if (!vis_work) {
		if (!lock_on && !player_on)
			return; // off, and never on since boot: nothing made, nothing to hide
		vis_work = (VisWork *)sce_paf_malloc(sizeof(VisWork));
		if (!vis_work) {
			static bool told;
			if (!told) {
				told = true;
				log_line("visualizer: no %u bytes in Paf's heap\n", (unsigned)sizeof(VisWork));
			}
			return;
		}
		sceClibMemset(vis_work, 0, sizeof(VisWork));
		vis_tables = false;
	}
	bool changed = sceClibMemcmp(&vis_applied, s, sizeof(*s)) != 0;
	vis_applied = *s;
	int n = VIS_POINTS_V[s->points];

	// A reading 15 times a second.
	float since = (float)(t - vis_tick_at) / 1000000.0f;
	if (on && (lock_on || player_on) && since >= 1.0f / VIS_FPS - 0.002f) {
		vis_tick_at = t;
		vis_measure(s, n, since > 0.25f ? 0.25f : since);
	} else if (!on) {
		vis_have = false;
		for (int j = 0; j < VIS_MAX_POINTS; j++)
			vis_target[j] = 0.0f;
	}
	// The cover's colour, for Dynamic: its first colour, eased.
	int j = ui_slot[CARDS / 2];
	const float *want_rgb = j >= 0 && j < SLOTS && slot_pal_ok[j] ? slot_pal[j].fg : NULL;
	bool tinting = false;
	for (int i = 0; i < 3; i++) {
		float to = want_rgb ? want_rgb[i] : 1.0f, d = to - vis_rgb[i];
		vis_rgb[i] += d * (dt * 4.0f > 1.0f ? 1.0f : dt * 4.0f);
		if (d > 0.003f || d < -0.003f)
			tinting = true;
	}
	// Shown while the music plays; paused or silent, gone, or still.
	float show_to = on && (vis_have || !s->autohide) ? 1.0f : 0.0f;
	float ks = dt / 0.3f;
	vis_show += (show_to - vis_show) * (ks > 1.0f ? 1.0f : ks);
	if (vis_show < 0.003f && show_to == 0.0f)
		vis_show = 0.0f;
	if (vis_show > 0.997f && show_to == 1.0f)
		vis_show = 1.0f;
	float fade = shown ? player_fade : 0.0f;
	bool moving = vis_show > 0.0f && vis_step(s, n, dt, t);
	if (!moving && !changed && !(tinting && s->color == VIS_COLOR_DYNAMIC) && fade == vis_drawn_fade &&
	    show_to == vis_show)
		return;
	vis_drawn_fade = fade;
	const float a = VIS_ALPHA_V[s->alpha] * vis_show;
	vis_draw(plugin, VP_LOCK, s, n, lock_on ? a * fade : 0.0f);
	vis_draw(plugin, VP_PLAYER, s, n, player_on ? a : 0.0f);
}

static void forget_colors(void) {
	vis_forget();
	for (int i = 0; i < TINT_PIECES; i++)
		tint_piece[i] = NULL;
	for (int i = 0; i < FRAME_PIECES; i++)
		frame_piece[i] = NULL;
	for (int i = 0; i < EDGE_PIECES; i++)
		edge_piece[i] = NULL;
	for (int i = 0; i < CLOCK_TEXTS; i++)
		clock_text[i] = NULL;
	for (int i = 0; i < ROUND_PIECES; i++)
		mp_panel_piece[i] = NULL;
	for (int i = 0; i < GLOW_PIECES; i++)
		lock_glow[i] = player_glow[i] = NULL;
	notice_panel = notice_list = NULL;
	cur_s = 0.0f;
	applied_lock = applied_player = 0.0f;
	applied_fade = applied_pulse = -1.0f;
}

// White, part way to c by s.
static math::v4 toward(const float *c, float s, float alpha) {
	return math::v4(1.0f + (c[0] - 1.0f) * s, 1.0f + (c[1] - 1.0f) * s, 1.0f + (c[2] - 1.0f) * s, alpha);
}

static void color_widget(ui::Widget *w, const float *c, float s, float alpha) {
	if (looks_like_object(w))
		w->SetColor(toward(c, s, alpha));
}

// The notifications in the list: their planes, made as they come.
static float notice_s; // the lock screen's share, for the notifications
static void color_notices(ui::Widget *w, int depth) {
	if (!looks_like_object(w) || depth > 5)
		return;
	uint32_t id = id_of(w);
	if (id == LOCK_NOTICE_BACK)
		color_widget(w, cur_pal.fg, notice_s, 0.12f);
	else if (id == LOCK_NOTICE_LINE)
		color_widget(w, cur_pal.fg2, notice_s, 0.24f);
	int n = w->GetChildrenNum();
	for (int i = 0; i < n && i < 32; i++)
		color_notices(w->GetChild(i), depth + 1);
}

static float pal_distance(const Palette *a, const Palette *b) {
	return distance(a->bg, b->bg) + distance(a->fg, b->fg) + distance(a->fg2, b->fg2);
}

static void ease(float *c, const float *to, float k) {
	for (int i = 0; i < 3; i++)
		c[i] += (to[i] - c[i]) * k;
}

static void ease_to(float *v, float to, float k) {
	*v += (to - *v) * k;
	if (*v < 0.003f)
		*v = 0.0f;
	if (*v > 0.997f)
		*v = 1.0f;
}

static void colors_frame(bool on, int mode, bool see_through) {
	uint64_t t = sceKernelGetProcessTimeWide();
	float dt = color_frame_at ? (float)(t - color_frame_at) / 1000000.0f : 0.0f;
	color_frame_at = t;
	if (dt > 0.1f)
		dt = 0.1f;
	float k = dt / COLOR_EASE_S;
	if (k > 1.0f)
		k = 1.0f;
	// The middle song's cover's colours, once its cover's loaded.
	int j = ui_slot[CARDS / 2];
	bool have = on && mode != COLOR_FLOW_OFF && j >= 0 && j < SLOTS && slot_tex[j] && slot_pal_ok[j] &&
	            slot_loaded[j] == slot_ver[j];
	if (have) {
		if (cur_s < 0.01f)
			cur_pal = slot_pal[j]; // from nothing: straight to these, faded in
		else {
			ease(cur_pal.bg, slot_pal[j].bg, k);
			ease(cur_pal.fg, slot_pal[j].fg, k);
			ease(cur_pal.fg2, slot_pal[j].fg2, k);
		}
	}
	ease_to(&cur_s, have ? 1.0f : 0.0f, k);
	ease_to(&lock_m, mode == COLOR_FLOW_ALL ? 1.0f : 0.0f, k);
	ease_to(&player_m, mode != COLOR_FLOW_OFF ? 1.0f : 0.0f, k);
	const float ls = cur_s * lock_m, ps = cur_s * player_m;
	ease_to(&solid_m, see_through ? 0.0f : 1.0f, k);
	const float tint_a = TINT_ALPHA + (1.0f - TINT_ALPHA) * solid_m;

	float fade = shown ? player_fade : 0.0f;
	float target = 0.0f;
	if (pulse_source != measured_source) {
		measured_source = pulse_source; // another measure: its own peak and average
		level_peak = level_avg = 0.0f;
	}
	int lv = -1;
	if (pulse_mode != MUSIC_PULSE_OFF && shown)
		lv = kernel_level(pulse_source == PULSE_SRC_BASS ? KLEVEL_BASS :
		                  pulse_source == PULSE_SRC_FREQUENCY ? KLEVEL_HIGH : KLEVEL_LOUD);
	if (lv >= 0) {
		float l = (float)lv;
		if (l > level_peak)
			level_peak = l;
		else
			level_peak += (l - level_peak) * (dt / PEAK_FALL_S);
		if (level_peak < PEAK_MIN)
			level_peak = PEAK_MIN;
		level_avg += (l - level_avg) * (dt / AVG_S > 1.0f ? 1.0f : dt / AVG_S);
		float under = level_avg * 0.85f;
		target = (l - under) / (level_peak - under + 1.0f);
		target = target < 0.0f ? 0.0f : target > 1.0f ? 1.0f : target;
	}
	{
		float s = dt / (target > pulse ? PULSE_ATTACK_S : PULSE_RELEASE_S);
		pulse += (target - pulse) * (s > 1.0f ? 1.0f : s);
		if (pulse < 0.004f && target == 0.0f)
			pulse = 0.0f;
	}
	bool pal_moved = pal_distance(&cur_pal, &applied_pal) > 0.004f;
	bool lock_moved = ls != applied_lock || (ls > 0.0f && (pal_moved || tint_a != applied_tint_a));
	applied_tint_a = tint_a;
	// Music Player Only with Transparent Background off: the player's panel
	// solid, in the cover's background colour, by this much.
	const float panel_q = solid_m * (1.0f - lock_m) * ps;
	bool player_moved = ps != applied_player || (ps > 0.0f && pal_moved) || panel_q != applied_panel_q;
	applied_panel_q = panel_q;
	if (lock_moved || fade != applied_fade) {
		for (int i = 0; i < TINT_PIECES; i++)
			if (tint_piece[i])
				tint_piece[i]->SetColor(math::v4(cur_pal.bg[0], cur_pal.bg[1], cur_pal.bg[2], tint_a * ls * fade));
	}
	if (lock_moved || player_moved || fade != applied_fade || pulse != applied_pulse ||
	    pulse_mode != applied_pulse_mode) {
		// The card's outline, in the second colour: it peels with the card.
		// With the pulse on the card, it brightens with the music (white with
		// the lock screen not coloured), and a glow round it.
		float lp = pulse_mode == MUSIC_PULSE_LOCK || pulse_mode == MUSIC_PULSE_BOTH ? pulse : 0.0f;
		float c[3], g[3];
		for (int i = 0; i < 3; i++) {
			float base = cur_pal.fg2[i] * ls + (1.0f - ls);
			c[i] = base + (1.0f - base) * lp * PULSE_WHITE;
			g[i] = base + (1.0f - base) * GLOW_WHITE;
		}
		float a = (ls + (1.0f - ls) * lp) * fade;
		for (int i = 0; i < EDGE_PIECES; i++)
			if (edge_piece[i])
				edge_piece[i]->SetColor(math::v4(c[0], c[1], c[2], a));
		color_glow(lock_glow, g, (lp * GLOW_GAIN > 1.0f ? 1.0f : lp * GLOW_GAIN) * fade);
		// The player's panel: the glow round it, in the player's colour. It
		// fades with the player, whose holder fades it all.
		float pp = pulse_mode == MUSIC_PULSE_PLAYER || pulse_mode == MUSIC_PULSE_BOTH ? pulse : 0.0f;
		for (int i = 0; i < 3; i++) {
			float base = cur_pal.fg2[i] * ps + (1.0f - ps);
			g[i] = base + (1.0f - base) * GLOW_WHITE;
		}
		color_glow(player_glow, g, pp * GLOW_GAIN > 1.0f ? 1.0f : pp * GLOW_GAIN);
		applied_pulse = pulse;
		applied_pulse_mode = pulse_mode;
	}
	applied_fade = fade;
	if (lock_moved) {
		// Outside the card: not faded by the peel, which never shows there.
		for (int i = 0; i < FRAME_PIECES; i++)
			if (frame_piece[i])
				frame_piece[i]->SetColor(math::v4(cur_pal.bg[0] * FRAME_SHADE, cur_pal.bg[1] * FRAME_SHADE,
				                                  cur_pal.bg[2] * FRAME_SHADE, tint_a * ls));
		for (int i = 0; i < CLOCK_TEXTS; i++)
			color_widget(clock_text[i], cur_pal.fg, ls, 1.0f);
		color_widget(notice_panel, cur_pal.fg2, ls, 0.24f);
	}
	// Notifications come and go: looked at again twice a second.
	bool notices_due = ++notice_ticks >= 30 && ls > 0.0f;
	if (notices_due)
		notice_ticks = 0;
	if (notices_due || lock_moved) {
		notice_s = ls;
		color_notices(notice_list, 0);
	}
	applied_lock = ls;
	if (player_moved) {
		color_widget(mp_title, cur_pal.fg, ps, 1.0f);
		color_widget(mp_artist, cur_pal.fg, ps, 1.0f);
		color_widget(mp_album, cur_pal.fg2, ps, 1.0f);
		color_widget(mp_label, cur_pal.fg2, ps, 1.0f);
		color_widget(mp_time_text, cur_pal.fg2, ps, 1.0f);
		color_widget(mp_bar, cur_pal.fg2, ps, 0.24f);
		// The line and its knob: green, or the cover's colour.
		math::v4 seek(SEEK_GREEN[0] + (cur_pal.fg[0] - SEEK_GREEN[0]) * ps,
		              SEEK_GREEN[1] + (cur_pal.fg[1] - SEEK_GREEN[1]) * ps,
		              SEEK_GREEN[2] + (cur_pal.fg[2] - SEEK_GREEN[2]) * ps, 1.0f);
		if (looks_like_object(mp_fill))
			mp_fill->SetColor(seek);
		if (looks_like_object(mp_knob))
			mp_knob->SetColor(seek);
		// The panel: 12% of the first colour, or solid in the background colour.
		math::v4 pc = toward(cur_pal.fg, ps, 0.12f + 0.88f * panel_q);
		math::v4 panel(((float *)&pc)[0] + (cur_pal.bg[0] - ((float *)&pc)[0]) * panel_q,
		               ((float *)&pc)[1] + (cur_pal.bg[1] - ((float *)&pc)[1]) * panel_q,
		               ((float *)&pc)[2] + (cur_pal.bg[2] - ((float *)&pc)[2]) * panel_q, ((float *)&pc)[3]);
		for (int i = 0; i < ROUND_PIECES; i++)
			if (looks_like_object(mp_panel_piece[i]))
				mp_panel_piece[i]->SetColor(panel);
		for (int i = 0; i < 3; i++)
			color_widget(mp_sign[i], cur_pal.fg, ps, 1.0f);
	}
	applied_player = ps;
	if (lock_moved || player_moved)
		applied_pal = cur_pal;
}

static bool build(Plugin *plugin, ui::Scene *scene) {
	forget();
	built_for = scene;
	clock_group = find_widget(scene, LOCK_CLOCK, 0);
	// A holder of no size, so it draws nothing: showing, hiding and fading the
	// player is its meta alpha, which reaches its children. Its colour doesn't
	// (shell.cpp found it on the home screen): set to 0 before the children
	// were made, the player still showed after a boot (2026-12-03). Setting
	// the panel's own colour took the place of its style's 12% white, and it
	// came out solid white (stage 1).
	mp_holder = make(plugin, scene, "plane", ID_HOLDER, STYLE_PANEL, PANEL_X, PANEL_Y, 0.0f, 0.0f);
	if (!mp_holder)
		return false;
	mp_holder->SetMetaAlpha(0.0f);
	// Music Pulse's glow round the panel, made first: behind it.
	make_glow(plugin, mp_holder, ID_PLAYER_GLOW, 0.0f, 0.0f, PANEL_W, PANEL_H, 1, player_glow);
	mp_panel = make_rounded_panel(plugin, mp_holder);
	mp_label = make(plugin, mp_holder, "text", ID_LABEL, STYLE_SMALL, 0.0f, Y_LABEL, PANEL_W - 30.0f, 24.0f);
	if (mp_label)
		set_text(mp_label, "Engram Player");
	mp_title = make(plugin, mp_holder, "text", ID_TITLE, STYLE_TITLE, 0.0f, Y_TITLE, PANEL_W - 30.0f, 44.0f);
	mp_artist = make(plugin, mp_holder, "text", ID_ARTIST, STYLE_ARTIST, 0.0f, Y_ARTIST, PANEL_W - 30.0f, 36.0f);
	mp_album = make(plugin, mp_holder, "text", ID_ALBUM, STYLE_SMALL, 0.0f, Y_ALBUM, PANEL_W - 30.0f, 28.0f);
	mp_bar = make(plugin, mp_holder, "plane", ID_BAR, STYLE_LINE, 0.0f, Y_BAR, BAR_W, 6.0f);
	mp_fill = make(plugin, mp_holder, "plane", ID_FILL, STYLE_LINE, -BAR_W / 2, Y_BAR, 0.0f, 6.0f);
	mp_knob = make(plugin, mp_holder, "plane", ID_KNOB, STYLE_LINE, -BAR_W / 2, Y_BAR, (float)KNOB_PX, (float)KNOB_PX);
	if (mp_knob) {
		graph::Surface *kt = knob_texture();
		if (kt) {
			SurfaceRef ref = {kt};
			paf_plane_set_texture(mp_knob, &ref, 0, 0);
		}
		mp_knob->SetColor(math::v4(SEEK_GREEN[0], SEEK_GREEN[1], SEEK_GREEN[2], 1.0f)); // not the style's 24%
	}
	mp_time_text = make(plugin, mp_holder, "text", ID_TIME, STYLE_SMALL, 0.0f, Y_TIME, BAR_W, 28.0f); // left edge lines up with the bar
	// Previous, play or pause, next: the quick menu's own buttons, smaller, or
	// 12% squares with signs in them if its textures can't be had.
	bool icons = load_icons();
	for (int i = 0; i < 3; i++) {
		float x = (i - 1) * BUTTON_GAP;
		mp_button[i] = make(plugin, mp_holder, "plane", ID_BUTTON + i, icons ? STYLE_LINE : STYLE_PANEL, x, Y_BUTTONS,
		                    BUTTON_W, BUTTON_H);
		if (icons) {
			mp_sign[i] = make(plugin, mp_holder, "plane", ID_SIGN + i, STYLE_LINE, x, Y_BUTTONS, ICON_SIZE, ICON_SIZE);
			put_texture(mp_button[i], icon_tex[ICON_PLATE]);
			put_texture(mp_sign[i], icon_tex[i == 0 ? ICON_PREV : i == 1 ? ICON_PLAY : ICON_NEXT]);
		} else {
			mp_sign[i] = make(plugin, mp_holder, "text", ID_SIGN + i, STYLE_TITLE, x, Y_BUTTONS, BUTTON_W, BUTTON_H);
		}
	}
	mp_icons = icons;
	if (!icons) {
		set_text(mp_sign[0], "\xE2\x97\x80\xE2\x97\x80"); // ◀◀
		set_text(mp_sign[2], "\xE2\x96\xB6\xE2\x96\xB6"); // ▶▶
	}
	shown_paused = -1;
	pressed = -1;
	if (mp_fill)
		mp_fill->SetColor(math::v4(SEEK_GREEN[0], SEEK_GREEN[1], SEEK_GREEN[2], 1.0f)); // solid, over the bar's 24%
	// The coverflow's cards: each a cover over a 24% square, which is all a
	// song without one shows. place_cards puts them where they go.
	for (int o = 0; o < CARDS; o++) {
		mp_card_back[o] = make(plugin, mp_holder, "plane", ID_COVER_BACK + o, STYLE_LINE, 0.0f, COVER_Y, COVER_SIZE,
		                       COVER_SIZE);
		mp_card[o] = make(plugin, mp_holder, "plane", ID_COVER + o, STYLE_LINE, 0.0f, COVER_Y, COVER_SIZE, COVER_SIZE);
		if (mp_card[o])
			mp_card[o]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
	}
	place_cards();
	build_colors(plugin, scene);
	log_line("music player: built in %p, clock group %p at (%d, %d)\n", scene, clock_group,
	         clock_group ? (int)((float *)&clock_group->m_pos)[0] : 0,
	         clock_group ? (int)((float *)&clock_group->m_pos)[1] : 0);
	return true;
}

static void move_clock(bool aside) {
	if (!looks_like_object(clock_group) || aside == clock_moved)
		return;
	float *pos = (float *)&clock_group->m_pos;
	if (aside) {
		sceClibMemcpy(clock_home, pos, sizeof(clock_home));
		clock_group->SetPos(math::v4(clock_home[0] + CLOCK_SHIFT, clock_home[1], clock_home[2], clock_home[3]));
	} else {
		clock_group->SetPos(math::v4(clock_home[0], clock_home[1], clock_home[2], clock_home[3]));
	}
	clock_moved = aside;
}


static void apply_alpha(void) {
	if (!mp_holder)
		return;
	float a = shown ? player_fade : 0.0f;
	if (a - player_alpha_set < 0.004f && player_alpha_set - a < 0.004f)
		return;
	mp_holder->SetMetaAlpha(a);
	player_alpha_set = a;
}

static void show(bool on) {
	if (on == shown || !mp_holder)
		return;
	shown = on;
	player_alpha_set = -1.0f; // set now, whatever it was
	apply_alpha();
	move_clock(on);
	log_line("music player: %s\n", on ? "shown" : "hidden");
}

// The lock screen is peeled away by a finger dragged across it. A finger that
// comes down off the player fades it out as it goes, gone by PEEL_FADE_PX
// from where it came down, and back in if it's let go and the lock screen
// stays. (The peel itself isn't read: how far the finger's gone stands for it.)
#define PEEL_FADE_PX 220.0f
#define PEEL_BACK_S 0.15f
#define PEEL_HOLD_BELOW 0.5f            // let go faded more than this: held faded
#define PEEL_HOLD_US (1000 * 1000ULL)   // for this long, the unlock's time
static float peel_x0, peel_y0;
static uint64_t peel_frame_at;

static void peel_fade(bool down, float tx, float ty, bool began) {
	uint64_t t = sceKernelGetProcessTimeWide();
	float dt = peel_frame_at ? (float)(t - peel_frame_at) / 1000000.0f : 0.0f;
	peel_frame_at = t;
	if (dt > 0.1f)
		dt = 0.1f;
	if (began) {
		float px = 480.0f + PANEL_X, py = 272.0f - PANEL_Y; // the panel's middle on screen
		bool on_player = tx > px - PANEL_W / 2 && tx < px + PANEL_W / 2 && ty > py - PANEL_H / 2 && ty < py + PANEL_H / 2;
		peeling = !on_player;
		peel_x0 = tx;
		peel_y0 = ty;
		static int peel_logs;
		if (peel_logs < 6) {
			peel_logs++;
			log_line("music player: finger down at (%d, %d), %s\n", (int)tx, (int)ty,
			         peeling ? "fading as it goes" : "on the player");
		}
	}
	// Let go after a long peel, the lock screen likely goes on to unlock: the
	// player stays faded while it does (it came back during the unlock's own
	// animation, 2026-12-03), and comes back only if the lock screen stays.
	static uint64_t hold_until;
	if (!down && peeling && player_fade < PEEL_HOLD_BELOW)
		hold_until = t + PEEL_HOLD_US;
	if (!down)
		peeling = false;
	if (!peeling && t < hold_until) {
		// as it was
	} else if (peeling) {
		float dx = tx - peel_x0, dy = ty - peel_y0;
		if (dx < 0)
			dx = -dx;
		if (dy < 0)
			dy = -dy;
		float dist = dx > dy ? dx : dy;
		player_fade = dist >= PEEL_FADE_PX ? 0.0f : 1.0f - dist / PEEL_FADE_PX;
	} else if (player_fade < 1.0f) {
		float k = dt / PEEL_BACK_S;
		player_fade += (1.0f - player_fade) * (k > 1.0f ? 1.0f : k);
		if (player_fade > 0.995f)
			player_fade = 1.0f;
	}
	apply_alpha();
}

static void update_text(ui::Widget *w, char *shown_text, const char *text) {
	if (!w || !sceClibStrcmp(shown_text, text))
		return;
	set_text(w, text);
	sceClibStrncpy(shown_text, text, TEXT_MAX - 1);
	shown_text[TEXT_MAX - 1] = 0;
}

static void music_frame_inner(bool enabled, bool when_paused, bool keep_playing_on, int color_mode, bool see_through,
                              bool cache, int pulse_wanted, int source, const VisSettings *vis) {
	ui_frames = ui_frames + 1;
	cache_on = cache;
	pulse_mode = pulse_wanted;
	pulse_source = source;
	keep_on = enabled && keep_playing_on;
	Plugin *plugin = Plugin::Find(LOCK_PLUGIN);
	ui::Scene *scene = looks_like_object(plugin) ? lock_scene(plugin) : NULL;
	bool up = scene && scene->IsVisible();
	lock_up = up && enabled;
	if (!scene || scene != built_for) {
		forget();
		if (!scene || !enabled)
			return;
	}
	if (!enabled) {
		show(false);
		drop_covers();
		return;
	}
	if (!up) {
		drop_covers();
		return;
	}
	// The screen's off (music held on or not): nothing to draw for. The player
	// hides, which stops Color Flow's and the pulse's readings, the visualizer
	// stops reading the music, and the covers are let go; all of it comes back
	// as the screen does. lock_up stays as it is: the music thread still reads
	// the music for the kernel plugin, which needs that to hold the screen off.
	if (engram_dark) {
		if (built_for) {
			show(false);
			colors_frame(false, color_mode, see_through);
			vis_frame(plugin, false, vis);
		}
		drop_covers();
		return;
	}
	if (!built_for && !build(plugin, scene))
		return;

	if (seq != seen_seq && !writing) {
		int s = seq;
		__sync_synchronize();
		NowPlaying copy = latest;
		__sync_synchronize();
		if (!writing && s == seq) {
			mp_now = copy;
			seen_seq = s;
		}
	}
	read_flow();

	// After a reboot the service still has the last song, though nothing plays
	// (2026-12-02): a song counts as paused only once music has played since
	// Engram started, and while the state or the place isn't 0. What a pause's
	// state is isn't known yet: every change is logged.
	bool playing = mp_now.has_track && mp_now.state == STATE_PLAYING;
	if (playing)
		played_since_boot = true;
	if (mp_now.state != logged_state) {
		log_line("music player: state %d at %u ms\n", mp_now.state, (unsigned)mp_now.position_ms);
		mem_watch("a state change");
		logged_state = mp_now.state;
	}
	bool paused_here = !playing && played_since_boot && (mp_now.state != 0 || mp_now.position_ms > 0);
	bool on = mp_now.has_track && music_app_open != 0 && (playing || (when_paused && paused_here));
	show(on);
	colors_frame(on, color_mode, see_through);
	vis_frame(plugin, on, vis);
	if (!on) {
		drop_covers();
		return;
	}
	load_slots();

	update_text(mp_title, shown_title, mp_now.title);
	update_text(mp_artist, shown_artist, mp_now.artist);
	update_text(mp_album, shown_album, mp_now.album);

	uint32_t pos = mp_now.position_ms;
	if (playing)
		pos += (uint32_t)((sceKernelGetProcessTimeWide() - mp_now.read_at) / 1000);
	// Just after a seek the reads may still say where it was: where it went, for a moment.
	uint64_t now_us = sceKernelGetProcessTimeWide();
	if (seek_at && now_us - seek_at < SEEK_SHOW_US)
		pos = seek_target_ms + (playing ? (uint32_t)((now_us - seek_at) / 1000) : 0);
	if (scrubbing)
		pos = scrub_ms;
	if (pos > mp_now.length_ms)
		pos = mp_now.length_ms;
	char a[16], b[16], t[40];
	format_time(a, pos);
	format_time(b, mp_now.length_ms);
	sceClibSnprintf(t, sizeof(t), "%s / %s", a, b);
	update_text(mp_time_text, shown_time, t);

	int px = mp_now.length_ms ? (int)(BAR_W * (float)pos / (float)mp_now.length_ms) : 0;
	if (mp_fill && px != fill_px) {
		mp_fill->SetSize(math::v4((float)px, 6.0f, 0.0f, 0.0f));
		mp_fill->SetPos(math::v4(-BAR_W / 2 + px / 2.0f, Y_BAR, 0.0f, 0.0f));
		if (mp_knob)
			mp_knob->SetPos(math::v4(-BAR_W / 2 + px, Y_BAR, 0.0f, 0.0f));
		fill_px = px;
	}

	// The middle button: play while paused, pause while playing.
	int paused = playing ? 0 : 1;
	if (paused != shown_paused && mp_sign[1]) {
		if (mp_icons)
			put_texture(mp_sign[1], icon_tex[paused ? ICON_PLAY : ICON_PAUSE]);
		else
			set_text(mp_sign[1], paused ? "\xE2\x96\xB6" : "II"); // ▶ or II
		shown_paused = paused;
	}

	// Taps: a button works when the finger comes down and goes up on it. The
	// front panel is 1920 x 1088, twice the screen. The buttons' middles on
	// screen: the panel's middle (480 + PANEL_X, 272 - PANEL_Y), then theirs.
	SceTouchData touch;
	sceClibMemset(&touch, 0, sizeof(touch));
	bool down = sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) >= 0 && touch.reportNum > 0;
	int hit = -1;
	float tx = touch.report[0].x / 2.0f, ty = touch.report[0].y / 2.0f;
	if (down || touching)
		swipe(down, tx, ty, down && !touching);
	peel_fade(down, tx, ty, down && !touching);
	place_cards();
	if (down && !dragging) {
		float cy = 272.0f - PANEL_Y - Y_BUTTONS;
		for (int i = 0; i < 3; i++) {
			float cx = 480.0f + PANEL_X + (i - 1) * BUTTON_GAP;
			if (tx > cx - BUTTON_W / 2 - 8 && tx < cx + BUTTON_W / 2 + 8 && ty > cy - 32 && ty < cy + 32)
				hit = i;
		}
	}
	// The bar, on screen: its middle at (480 + PANEL_X, 272 - PANEL_Y - Y_BAR).
	const float bar_x0 = 480.0f + PANEL_X - BAR_W / 2, bar_y = 272.0f - PANEL_Y - Y_BAR;
	if (down && !touching && !dragging && mp_now.length_ms && ty > bar_y - KNOB_HIT_Y && ty < bar_y + KNOB_HIT_Y &&
	    tx > bar_x0 - 16.0f && tx < bar_x0 + BAR_W + 16.0f) {
		scrubbing = true;
		if (mp_knob)
			mp_knob->SetScale(math::v4(1.3f, 1.3f, 1.0f, 1.0f));
	}
	if (scrubbing && down) {
		float f = (tx - bar_x0) / BAR_W;
		f = f < 0 ? 0 : f > 1 ? 1 : f;
		scrub_ms = (uint32_t)(f * (float)mp_now.length_ms);
	}
	if (scrubbing && !down) {
		scrubbing = false;
		if (mp_knob)
			mp_knob->SetScale(math::v4(1.0f, 1.0f, 1.0f, 1.0f));
		pending_seek_ms = (int)scrub_ms;
		seek_target_ms = scrub_ms;
		seek_at = sceKernelGetProcessTimeWide();
	}
	if (down && !touching) {
		touching = true;
		pressed = hit;
		if (pressed >= 0 && mp_icons && mp_button[pressed]) // dimmed while held (the text signs' squares can't be: their colour is their style's)
			mp_button[pressed]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.5f));
	} else if (!down && touching) {
		touching = false;
		if (pressed >= 0) {
			if (mp_icons && mp_button[pressed])
				mp_button[pressed]->SetColor(math::v4(1.0f, 1.0f, 1.0f, 1.0f));
			if (last_hit == pressed) {
				int event = pressed == 0 ? EVENT_PREV : pressed == 2 ? EVENT_NEXT : playing ? EVENT_STOP : EVENT_PLAY;
				pending_event = event;
				if (pressed == 1) { // show it at once, not at the next read
					mp_now.position_ms = pos;
					mp_now.read_at = sceKernelGetProcessTimeWide();
					mp_now.state = playing ? STATE_PAUSED_GUESS : STATE_PLAYING;
				}
			}
		}
		pressed = -1;
	}
	if (down)
		last_hit = hit;
}

// ---- Quick Menu: the playing song's cover, and Color Flow ----
//
// The quick menu (held PS button) is power_manage_plugin's page 0xB4093C4B,
// the lock screen's plugin, so its styles are the ones Engram uses there. Its
// tree (dumps/quickmenu/tree_1.txt, 2026-11): a scroll list of 728 x 70 rows,
// the music's two after Master Volume: the "Music" row with its volume, then
// the song's row, with its title (0x66FDAFE3), artist / album (0xF099B450) and
// the three buttons. 0x5608C548, over the title, is "There are no songs",
// hidden by its colour's alpha: it's left alone (coloured, it showed through
// the title, 2026-12-03). A row's middle is screen x 480; its icons sit on its
// left edge, screen x 116. The cover goes under the Music row's note, left of
// the title and artist. Color Flow washes the quick menu in the cover's
// background colour, behind its list, and colours its texts and the music
// buttons. (Music Player Only, a colour behind the two music rows alone,
// crashed SceShell as it came on, 2026-12-03, and was taken out.)
#define QM_PAGE 0xB4093C4B
#define QM_ROOT 0xE83F6AF0         // the page's 960 x 544 plane
#define QM_LIST 0xC5634630         // the scroll list's holder in it
#define QM_TITLE 0x66FDAFE3
#define QM_ARTIST 0xF099B450
#define QM_MUSIC_LABEL 0x90E6251E  // "Music", in the row above the song's
// What's coloured, by the dump's ids. In the cover's first colour: the
// texts, the music buttons' icons and plates, the checkboxes, the "?", the
// close button and the power buttons.
static const uint32_t QM_FG_IDS[] = {
	0x66FDAFE3, 0x90E6251E,                                     // the title, "Music"
	0xD639AB27, 0xE057A7D0, 0x6FA104CC, 0xB26E4562,             // previous, play / pause, next icons
	0x9F6A44DA, 0x56734CD1, 0x6CA674D6,                         // and their plates
	0xC24DAB89, 0xC639FA44, 0x1898DF68, 0xADBEB9FF, 0x92C1BCF2, 0x835779C7, // the other rows' texts
	0x44E41DB0, 0x087B290B, 0xA34BB8D6,                         // the checkboxes, the "?"
	0xC0099932,                                                 // the close button
	0xDA82D2C4, 0x6F5357FD, 0x17D713AA, 0xC6D3C5FB, 0xCCD55012, // the power buttons, the top rows' buttons
};
#define QM_FG_COUNT (int)(sizeof(QM_FG_IDS) / sizeof(QM_FG_IDS[0]))
// Each row's icon is its first child: the rows, by their texts.
static const uint32_t QM_ROW_TEXT_IDS[] = {0xC24DAB89, 0xC639FA44, 0x1898DF68, 0xADBEB9FF, 0x90E6251E, 0x92C1BCF2, 0x835779C7};
// The sliders (brightness, master volume, music): the slider in the second
// colour, what's in it (its knob, its two icons) in the first.
static const uint32_t QM_SLIDER_IDS[] = {0xC3CCAD62, 0x2225DDFC, 0xDC2C2D38};
// The lines between the rows, in the second colour.
static const uint32_t QM_LINE_IDS[] = {0xBA1699A6, 0xB97D057C, 0x2E1B83D0, 0x124E40BC, 0x0A35C945, 0xF439925E};
#define QM_TINTED 64
#define QM_N(a) (int)(sizeof(a) / sizeof(a[0]))
#define ID_QM_COVER 0x45474DE0
#define ID_QM_WASH 0x45474DE1
#define QM_COVER_X -364.0f     // in the song's row: under the note (screen x 116)
#define QM_COVER_PX 64.0f
#define QM_START_US (20 * 1000 * 1000ULL) // the service isn't asked from the home screen this soon after boot

static volatile int qm_up; // set by the UI thread while the quick menu's open and wants the song
// The page stays, visible, while the quick menu's closed: only its contents,
// QM_ROOT, come and go, Engram's widgets with them. Recolouring them after a
// close (a setting changed, 2026-12-03) froze SceShell. So the quick menu's
// open while the page has a QM_ROOT, and Engram's widgets are that one's.
static ui::Widget *qm_built_for;
static ui::Widget *qm_cover, *qm_wash;
static ui::Widget *qm_tinted[QM_TINTED];
static uint32_t qm_orig[QM_TINTED]; // their own colours, as the quick menu set them (RGBA)
static bool qm_second[QM_TINTED];   // in the cover's second colour
static int qm_tinted_n;
static int qm_retry;
static graph::Surface *qm_tex; // Engram's reference to the cover shown
static int qm_tex_slot = -1, qm_tex_ver = -1;
static Palette qm_pal_to, qm_pal;
static bool qm_pal_ok;
static float qm_s, qm_solid_m;
static float qm_applied_s, qm_applied_tint;
static Palette qm_applied_pal;
static uint64_t qm_frame_at;
static float qm_cover_a = -1.0f; // the cover's alpha as last set

static ui::Scene *qm_scene(Plugin *plugin) {
	const uint32_t *words = (const uint32_t *)&plugin->draw_order;
	DrawOrderElement *pages = (DrawOrderElement *)words[0];
	uint32_t count = words[1];
	if (!looks_like_object(pages) || count > 64)
		return NULL;
	for (uint32_t i = 0; i < count; i++) {
		ui::Scene *scene = pages[i].page;
		if (looks_like_object(scene) && id_of(scene) == QM_PAGE)
			return scene;
	}
	return NULL;
}

// The widget whose child is `id`.
static ui::Widget *find_parent(ui::Widget *w, uint32_t id, int depth) {
	if (!looks_like_object(w) || depth > 10)
		return NULL;
	int children = w->GetChildrenNum();
	if (children < 0 || children > MAX_CHILDREN)
		return NULL;
	for (int i = 0; i < children; i++)
		if (id_of(w->GetChild(i)) == id)
			return w;
	for (int i = 0; i < children; i++) {
		ui::Widget *found = find_parent(w->GetChild(i), id, depth + 1);
		if (found)
			return found;
	}
	return NULL;
}

static void qm_forget(void) {
	qm_built_for = NULL;
	qm_cover = qm_wash = NULL;
	for (int i = 0; i < QM_TINTED; i++)
		qm_tinted[i] = NULL;
	qm_tinted_n = 0;
	qm_applied_s = 0.0f;
	qm_applied_tint = -1.0f;
	qm_cover_a = -1.0f;
	qm_tex_slot = qm_tex_ver = -1; // the cover's put on the new one again
}

// The page's contents while the quick menu's open, else NULL.
static ui::Widget *qm_contents(ui::Scene *scene) {
	int n = scene->GetChildrenNum();
	if (n < 0 || n > 8)
		return NULL;
	for (int i = 0; i < n; i++) {
		ui::Widget *c = scene->GetChild(i);
		if (looks_like_object(c) && id_of(c) == QM_ROOT)
			return c;
	}
	return NULL;
}

// One more widget for Color Flow, once, with its own colour kept. Not
// "There are no songs" (see above), nor Engram's own.
static void qm_add(ui::Widget *w, bool second) {
	if (!looks_like_object(w) || qm_tinted_n >= QM_TINTED || id_of(w) == 0x5608C548)
		return;
	for (int i = 0; i < qm_tinted_n; i++)
		if (qm_tinted[i] == w)
			return;
	qm_tinted[qm_tinted_n] = w;
	qm_orig[qm_tinted_n] = w->GetColor32();
	qm_second[qm_tinted_n] = second;
	qm_tinted_n++;
}

static bool qm_build(Plugin *plugin, ui::Scene *scene, ui::Widget *root) {
	ui::Widget *song_row = find_parent(root, QM_TITLE, 0);
	if (!song_row)
		return false; // no music in the quick menu yet
	qm_forget();
	qm_built_for = root;
	for (int i = 0; i < QM_FG_COUNT; i++)
		qm_add(find_widget(scene, QM_FG_IDS[i], 0), false);
	qm_add(find_widget(song_row, QM_ARTIST, 0), true);
	for (int i = 0; i < QM_N(QM_ROW_TEXT_IDS); i++) {
		ui::Widget *row = find_parent(root, QM_ROW_TEXT_IDS[i], 0);
		if (looks_like_object(row) && row->GetChildrenNum() > 0)
			qm_add(row->GetChild(0), false);
	}
	for (int i = 0; i < QM_N(QM_SLIDER_IDS); i++) {
		ui::Widget *slider = find_widget(root, QM_SLIDER_IDS[i], 0);
		if (!looks_like_object(slider))
			continue;
		qm_add(slider, true);
		int n = slider->GetChildrenNum();
		for (int c = 0; c < n && c < 8; c++)
			qm_add(slider->GetChild(c), false);
	}
	for (int i = 0; i < QM_N(QM_LINE_IDS); i++)
		qm_add(find_widget(root, QM_LINE_IDS[i], 0), true);
	qm_cover = make(plugin, song_row, "plane", ID_QM_COVER, STYLE_LINE, QM_COVER_X, 0.0f, QM_COVER_PX, QM_COVER_PX);
	if (qm_cover)
		qm_cover->SetColor(math::v4(1.0f, 1.0f, 1.0f, 0.0f));
	ui::Widget *list = find_widget(root, QM_LIST, 0);
	if (list) {
		qm_wash = make(plugin, root, "plane", ID_QM_WASH, STYLE_PANEL, 0.0f, 0.0f, 960.0f, 544.0f);
		if (qm_wash) {
			qm_wash->SetColor(math::v4(0.0f, 0.0f, 0.0f, 0.0f));
			paf_widget_set_behind(qm_wash, list);
		}
	}
	log_line("quick menu: built in %p: song row %p, cover %p, wash %p, %d coloured, title colour %08X\n", scene, song_row,
	         qm_cover, qm_wash, qm_tinted_n, (unsigned)qm_orig[0]);
	return true;
}

// The playing song's cover slot, as the thread last said.
static int qm_mid_slot(void) {
	for (int tries = 0; tries < 3; tries++) {
		int s = flow_seq;
		__sync_synchronize();
		int j = flow_slot[CARDS / 2];
		__sync_synchronize();
		if (!flow_writing && s == flow_seq)
			return j;
	}
	return qm_tex_slot;
}

static void qm_load_cover(void) {
	int j = qm_mid_slot();
	int ver = j >= 0 && j < SLOTS ? slot_ver[j] : -1;
	if (j == qm_tex_slot && ver == qm_tex_ver)
		return;
	graph::Surface *tex = NULL;
	bool ok = false;
	if (j >= 0 && j < SLOTS && slot_made[j]) {
		CoverPlace place;
		slot_path(place.path, sizeof(place.path), j);
		place.offset = 0;
		place.size = 0;
		tex = load_cover(&place, &qm_pal_to, &ok);
		static int tries;
		if (!tex && ++tries < 30)
			return; // the thread may be writing it: again next frame
		tries = 0;
	}
	qm_tex_slot = j;
	qm_tex_ver = ver;
	qm_pal_ok = tex && ok;
	if (qm_cover) {
		graph::Surface *put = tex ? tex : blank_texture();
		if (put) {
			SurfaceRef ref = {put};
			paf_plane_set_texture(qm_cover, &ref, 0, 0);
		}
	}
	if (qm_tex)
		paf_surface_release(qm_tex); // the cover holds its own
	qm_tex = tex;
}

static void qm_drop_cover(void) {
	if (qm_tex)
		paf_surface_release(qm_tex);
	qm_tex = NULL;
	qm_tex_slot = qm_tex_ver = -1;
	qm_pal_ok = false;
}

// A quick menu widget part way from its own colour to c, by s; its own alpha kept.
static void qm_tint(int i, const float *c, float s) {
	ui::Widget *w = qm_tinted[i];
	if (!looks_like_object(w))
		return;
	uint32_t o = qm_orig[i];
	float r = (float)(o >> 24) / 255.0f, g = (float)((o >> 16) & 0xFF) / 255.0f, b = (float)((o >> 8) & 0xFF) / 255.0f,
	      a = (float)(o & 0xFF) / 255.0f;
	w->SetColor(math::v4(r + (c[0] - r) * s, g + (c[1] - g) * s, b + (c[2] - b) * s, a));
}

static void qm_colors(bool on, bool see_through) {
	uint64_t t = sceKernelGetProcessTimeWide();
	float dt = qm_frame_at ? (float)(t - qm_frame_at) / 1000000.0f : 0.0f;
	qm_frame_at = t;
	if (dt > 0.1f)
		dt = 0.1f;
	float k = dt / COLOR_EASE_S;
	if (k > 1.0f)
		k = 1.0f;
	bool have = on && qm_tex && qm_pal_ok;
	if (have) {
		if (qm_s < 0.01f)
			qm_pal = qm_pal_to;
		else {
			ease(qm_pal.bg, qm_pal_to.bg, k);
			ease(qm_pal.fg, qm_pal_to.fg, k);
			ease(qm_pal.fg2, qm_pal_to.fg2, k);
		}
	}
	ease_to(&qm_s, have ? 1.0f : 0.0f, k);
	ease_to(&qm_solid_m, see_through ? 0.0f : 1.0f, k);
	const float s = qm_s;
	const float tint_a = TINT_ALPHA + (1.0f - TINT_ALPHA) * qm_solid_m;
	bool moved = s != qm_applied_s || (s > 0.0f && pal_distance(&qm_pal, &qm_applied_pal) > 0.004f);
	bool tint_moved = s > 0.0f && tint_a != qm_applied_tint;
	if (!moved && !tint_moved)
		return;
	if (looks_like_object(qm_wash))
		qm_wash->SetColor(math::v4(qm_pal.bg[0], qm_pal.bg[1], qm_pal.bg[2], tint_a * s));
	if (moved)
		for (int i = 0; i < qm_tinted_n; i++)
			qm_tint(i, qm_second[i] ? qm_pal.fg2 : qm_pal.fg, s);
	qm_applied_s = s;
	qm_applied_tint = tint_a;
	qm_applied_pal = qm_pal;
}

void quickmenu_frame(bool cover_on, bool colors_on, bool see_through) {
	Plugin *plugin = Plugin::Find(LOCK_PLUGIN);
	ui::Scene *scene = looks_like_object(plugin) ? qm_scene(plugin) : NULL;
	ui::Widget *root = scene && scene->IsVisible() ? qm_contents(scene) : NULL;
	bool open = root != NULL;
	// The thread asks the service for the song only with the Music app running,
	// and not in the first seconds after boot (see thread_entry).
	qm_up = open && (cover_on || colors_on) && music_app_open > 0 && sceKernelGetProcessTimeWide() > QM_START_US;
	if (qm_built_for && root != qm_built_for)
		qm_forget(); // closed, or opened anew: the old widgets are gone
	if (!open) {
		qm_drop_cover();
		qm_frame_at = 0;
		return;
	}
	if (!qm_built_for) {
		if (qm_retry > 0) {
			qm_retry--;
			return;
		}
		if (!qm_build(plugin, scene, root)) {
			qm_retry = 30;
			return;
		}
	}
	if (qm_up)
		qm_load_cover();
	else
		qm_drop_cover();
	float a = cover_on && qm_tex ? 1.0f : 0.0f;
	if (qm_cover && a != qm_cover_a) {
		qm_cover->SetColor(math::v4(1.0f, 1.0f, 1.0f, a));
		qm_cover_a = a;
	}
	qm_colors(colors_on, see_through);
}

static int qm_up_now(void) {
	return qm_up;
}

// SceShell's health while music plays, every 15 s: its free memory, and how
// long Engram's music code takes each frame. Screenshots (pngshot) and the
// FTP server (vitacompanion), both in SceShell, stopped working while music
// played (2026-12-04): this shows which runs short, memory or time.
void music_frame(bool enabled, bool when_paused, bool keep_playing_on, int color_mode, bool see_through, bool cache,
                 int pulse_wanted, int source, const VisSettings *vis) {
	static uint64_t window_at, spent_us, worst_us;
	static unsigned frames;
	uint64_t t0 = sceKernelGetProcessTimeWide();
	music_frame_inner(enabled, when_paused, keep_playing_on, color_mode, see_through, cache, pulse_wanted, source, vis);
	uint64_t t1 = sceKernelGetProcessTimeWide(), took = t1 - t0;
	spent_us += took;
	if (took > worst_us)
		worst_us = took;
	frames++;
	if (!window_at)
		window_at = t1;
	if (t1 - window_at < 15 * 1000 * 1000)
		return;
	// In the dark, one line a minute rather than four.
	static unsigned dark_windows;
	bool quiet = engram_dark && (++dark_windows & 3) != 0;
	if (!engram_dark)
		dark_windows = 0;
	if (!quiet && (latest.state == STATE_PLAYING || lock_up)) {
		SceKernelFreeMemorySizeInfo mem;
		sceClibMemset(&mem, 0, sizeof(mem));
		mem.size = sizeof(mem);
		int rc = sceKernelGetFreeMemorySize(&mem);
		float secs = (float)(t1 - window_at) / 1000000.0f;
		log_line("health: state %d, %u frames in %d s (%d a second), music code %u us a frame (worst %u us); "
		         "free: main %d KB, video %d KB, contiguous %d KB (0x%08X)\n",
		         latest.state, frames, (int)secs, (int)(frames / secs), (unsigned)(frames ? spent_us / frames : 0),
		         (unsigned)worst_us, mem.size_user / 1024, mem.size_cdram / 1024, mem.size_phycont / 1024, rc);
	}
	window_at = t1;
	spent_us = worst_us = 0;
	frames = 0;
}

// ---- Lock Screen > Fluid: its plane, behind the clock (fluid.cpp runs it) ----

#define ID_FLUID_LOCK 0x454C5544
#define LOCK_FONT_WAIT 30 // frames, about 1 s
static ui::Widget *fluid_lock_plane;
static ui::Scene *fluid_lock_scene;

// Fluid's React to Music: the music's level, 0 to 1, measured as Music Pulse
// measures it, against the song's own peak and average, with its own of both
// so the two don't disturb each other. -1 with no music or no kernel plugin.
float fluid_music_level(int source) {
	static int measured = -1;
	static float peak, avg;
	static uint64_t at;
	uint64_t now = sceKernelGetProcessTimeWide();
	float dt = at ? (float)(now - at) / 1000000.0f : 0.0f;
	at = now;
	if (dt > 0.25f)
		dt = 0.25f;
	if (source != measured) {
		measured = source;
		peak = avg = 0.0f;
	}
	int lv = kernel_level(source == PULSE_SRC_BASS ? KLEVEL_BASS : source == PULSE_SRC_FREQUENCY ? KLEVEL_HIGH : KLEVEL_LOUD);
	if (lv < 0)
		return -1.0f;
	float l = (float)lv;
	if (l > peak)
		peak = l;
	else
		peak += (l - peak) * (dt / PEAK_FALL_S);
	if (peak < PEAK_MIN)
		peak = PEAK_MIN;
	avg += (l - avg) * (dt / AVG_S > 1.0f ? 1.0f : dt / AVG_S);
	float under = avg * 0.85f, v = (l - under) / (peak - under + 1.0f);
	return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

void lock_fluid_frame(bool on, bool in_games) {
	// A game or app is running: its cores and memory are left alone, unless
	// While a Game Runs is on.
	on = on && (in_games || !game_running);
	Plugin *plugin = Plugin::Find(LOCK_PLUGIN);
	ui::Scene *scene = looks_like_object(plugin) ? lock_scene(plugin) : NULL;
	static unsigned font_waits; // frames Fluid waited for the lock screen's font
	if (scene != fluid_lock_scene) {
		fluid_lock_plane = NULL; // went with its scene
		fluid_lock_scene = scene;
		font_waits = 0;
	}
	if (!scene || !scene->IsVisible())
		return;
	// The lock screen's own font first (shell.cpp, lock_font_waiting): Fluid
	// starting took SceShell's frames as the lock screen first came up, and its
	// text showed the Live Area's font for about 3 s (2026-12-10). At most
	// LOCK_FONT_WAIT frames; up meanwhile, without its smoke.
	if (!fluid_lock_plane && on && font_waits < LOCK_FONT_WAIT && lock_font_waiting()) {
		font_waits++;
		fluid_show(FLUID_LOCK, NULL, false);
		return;
	}
	// Up: told even with its smoke off, so the home screen's rests under it.
	if (!fluid_lock_plane && on) {
		ui::Widget *clock_layer = find_widget(scene, LOCK_CLOCK_LAYER, 0);
		if (!clock_layer)
			return;
		fluid_lock_plane = make(plugin, scene, "plane", ID_FLUID_LOCK, STYLE_PANEL, 0.0f, 0.0f, 960.0f, 544.0f);
		if (!fluid_lock_plane)
			return;
		paf_widget_set_behind(fluid_lock_plane, clock_layer);
		log_line("fluid: lock screen plane %p, behind the clock layer %p\n", fluid_lock_plane, clock_layer);
	}
	fluid_show(FLUID_LOCK, fluid_lock_plane, on);
}
