#include "gfonts.h"
#include "fonttrim.h"

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "net.h"

#define CSS_URL "https://fonts.googleapis.com/css2?"
#define FILE_HOST "https://fonts.gstatic.com/"
#define CACHE_DIR "ux0:data/engram_installer"
#define PREVIEW_DIR CACHE_DIR "/fonts"
#define PREVIEW_FILES_MAX 600 // more than this kept, and they are all cleared out as the app starts
#define CSS_MAX (256 * 1024)
#define FONT_DOWNLOAD_MAX (12 * 1024 * 1024) // the biggest font Engram opens at all
#define BATCH 6                              // families asked for in one stylesheet
#define PREVIEWS 512                         // families whose preview is remembered
#define FOLDER_MAX 256                       // names of the fonts folder's files remembered

typedef struct {
	char family[CAT_FAMILY_MAX];
	PreviewState state;
	int size;
	char why[128];
	unsigned stamp; // when it was last looked at, for making room
} Preview;

static Preview previews[PREVIEWS];
static unsigned stamp;
static CatFont wanted[GFONT_WANT_MAX];
static int wanted_count;
static char folder[FOLDER_MAX][64];
static int folder_names, folder_count;
static int generation;
static SceUID mutex = -1, wake = -1;

static void lock(void) {
	sceKernelLockMutex(mutex, 1, NULL);
}

static void unlock(void) {
	sceKernelUnlockMutex(mutex, 1);
}

// A family's preview, made if there is none (with lock held). Never NULL.
static Preview *preview_of(const char *family) {
	Preview *oldest = NULL;
	for (int i = 0; i < PREVIEWS; i++) {
		Preview *p = &previews[i];
		if (p->family[0] && !strcmp(p->family, family)) {
			p->stamp = ++stamp;
			return p;
		}
		if (p->state != PREVIEW_FETCHING && (!oldest || !p->family[0] || (oldest->family[0] && p->stamp < oldest->stamp)))
			oldest = p;
	}
	memset(oldest, 0, sizeof(*oldest));
	snprintf(oldest->family, sizeof(oldest->family), "%s", family);
	oldest->stamp = ++stamp;
	return oldest;
}

static void preview_path(const CatFont *f, char *path, int size) {
	char file[64];
	catalog_file_name(f, file, sizeof(file));
	snprintf(path, (size_t)size, PREVIEW_DIR "/%s", file);
}

static bool font_name_ok(const char *name) {
	int n = (int)strlen(name);
	if (n <= 4 || n >= 64)
		return false;
	for (int i = 0; i < n; i++)
		if (name[i] == '/' || name[i] == '\\' || name[i] == ':')
			return false;
	const char *tail = name + n - 4;
	return !strcmp(tail, ".ttf") || !strcmp(tail, ".otf") || !strcmp(tail, ".pvf");
}

// ---- Engram's fonts folder ----

void gfonts_recount(void) {
	static char names[FOLDER_MAX][64];
	int named = 0, total = 0;
	SceUID dir = sceIoDopen(GFONT_DIR);
	if (dir >= 0) {
		SceIoDirent entry;
		for (;;) {
			memset(&entry, 0, sizeof(entry));
			if (sceIoDread(dir, &entry) <= 0)
				break;
			if (SCE_S_ISDIR(entry.d_stat.st_mode) || !font_name_ok(entry.d_name))
				continue;
			total++;
			if (named < FOLDER_MAX)
				snprintf(names[named++], sizeof(names[0]), "%s", entry.d_name);
		}
		sceIoDclose(dir);
	}
	lock();
	memcpy(folder, names, sizeof(folder));
	folder_names = named;
	folder_count = total;
	generation++;
	unlock();
}

int gfonts_folder_count(void) {
	return folder_count;
}

bool gfonts_in_folder(const char *file) {
	bool found = false;
	lock();
	for (int i = 0; i < folder_names && !found; i++)
		found = !strcmp(folder[i], file);
	unlock();
	return found;
}

int gfonts_generation(void) {
	return generation;
}

void gfonts_info(const CatFont *f, GFontInfo *out) {
	memset(out, 0, sizeof(*out));
	catalog_file_name(f, out->file, sizeof(out->file));
	out->installed = gfonts_in_folder(out->file);
	lock();
	Preview *p = preview_of(f->family);
	out->state = p->state;
	out->size = p->size;
	snprintf(out->why, sizeof(out->why), "%s", p->why);
	unlock();
	if (out->state == PREVIEW_NONE && catalog_is_big(f))
		out->state = PREVIEW_TOO_BIG;
	// shown from Engram's folder when it is there and small enough, and from the one fetched for it otherwise
	if (out->installed && out->state != PREVIEW_READY && !catalog_is_big(f)) {
		snprintf(out->path, sizeof(out->path), GFONT_DIR "/%s", out->file);
		SceIoStat st;
		if (sceIoGetstat(out->path, &st) >= 0 && st.st_size > 0 && st.st_size <= PREVIEW_MAX) {
			out->state = PREVIEW_READY;
			out->size = (int)st.st_size;
			return;
		}
	}
	preview_path(f, out->path, sizeof(out->path));
}

void gfonts_want(const CatFont *const *families, int count) {
	if (count > GFONT_WANT_MAX)
		count = GFONT_WANT_MAX;
	lock();
	bool same = count == wanted_count;
	for (int i = 0; same && i < count; i++)
		same = !strcmp(wanted[i].family, families[i]->family);
	if (!same) {
		for (int i = 0; i < count; i++)
			wanted[i] = *families[i];
		wanted_count = count;
	}
	unlock();
	if (!same)
		sceKernelSignalSema(wake, 1);
}

// ---- fetching ----

// A TrueType or OpenType font, by its first four bytes. (Not a collection:
// Engram opens one font from a file.)
static bool is_font(const char *data, int len) {
	if (len < 12)
		return false;
	return !memcmp(data, "\x00\x01\x00\x00", 4) || !memcmp(data, "true", 4) || !memcmp(data, "OTTO", 4);
}

// "family=Name+With+Spaces", with the style it is downloaded in when that isn't the plain 400.
static int family_query(const CatFont *f, char *out, int size) {
	int n = snprintf(out, (size_t)size, "family=");
	for (const char *c = f->family; *c && n < size - 1; c++)
		out[n++] = *c == ' ' ? '+' : *c;
	out[n] = '\0';
	if (f->italic && f->weight == 400)
		n += snprintf(out + n, (size_t)(size - n), ":ital@1");
	else if (f->italic)
		n += snprintf(out + n, (size_t)(size - n), ":ital,wght@1,%u", f->weight);
	else if (f->weight != 400)
		n += snprintf(out + n, (size_t)(size - n), ":wght@%u", f->weight);
	return n;
}

// The address of a family's file in a stylesheet: the url(...) of its
// @font-face, which must be a .ttf on fonts.gstatic.com.
static bool file_in_css(const char *css, const CatFont *f, char *url, int size) {
	char name[CAT_FAMILY_MAX + 32];
	snprintf(name, sizeof(name), "font-family: '%s';", f->family);
	const char *at = strstr(css, name);
	const char *close = at ? strchr(at, '}') : NULL;
	const char *from = at ? strstr(at, "url(") : NULL;
	if (!from || !close || from > close)
		return false;
	from += 4;
	const char *to = strchr(from, ')');
	int n = to ? (int)(to - from) : 0;
	if (n <= 4 || n >= size)
		return false;
	memcpy(url, from, (size_t)n);
	url[n] = '\0';
	bool ok = !strncmp(url, FILE_HOST, strlen(FILE_HOST)) && !strcmp(url + n - 4, ".ttf");
	for (int i = 0; ok && i < n; i++) // nothing but what such an address has in it
		ok = (url[i] >= 'a' && url[i] <= 'z') || (url[i] >= 'A' && url[i] <= 'Z') || (url[i] >= '0' && url[i] <= '9') ||
		     strchr(":/._-", url[i]);
	return ok;
}

// The stylesheet for these families, malloc'd, or NULL with the reason in why.
static char *get_css(const CatFont *const *list, int count, char *why, int why_size) {
	char url[1024];
	int n = snprintf(url, sizeof(url), CSS_URL);
	for (int i = 0; i < count && n < (int)sizeof(url) - 1; i++) {
		if (i)
			url[n++] = '&';
		n += family_query(list[i], url + n, (int)sizeof(url) - n);
	}
	if (n >= (int)sizeof(url) - 1) {
		snprintf(why, (size_t)why_size, "Too many fonts asked for at once.");
		return NULL;
	}
	int len = 0;
	return net_get(url, "text/css", CSS_MAX, &len, NULL, why, why_size);
}

// A file from fonts.gstatic.com, malloc'd and checked to be a font.
static char *get_font(const CatFont *f, const char *url, int max, int *len, void (*progress)(int got, int total),
                      char *why, int why_size) {
	char *data = net_get(url, NULL, max, len, progress, why, why_size);
	if (data && !is_font(data, *len)) {
		snprintf(why, (size_t)why_size, "What Google Fonts sent for %s isn't a font.", f->family);
		free(data);
		return NULL;
	}
	return data;
}

// One family's file, from its own stylesheet.
static char *fetch_one(const CatFont *f, int max, int *len, void (*progress)(int got, int total), char *why,
                       int why_size) {
	char url[256];
	if (!net_start(why, why_size))
		return NULL;
	char *css = get_css(&f, 1, why, why_size);
	if (!css)
		return NULL;
	bool found = file_in_css(css, f, url, sizeof(url));
	free(css);
	if (!found) {
		snprintf(why, (size_t)why_size, "Google Fonts didn't name a TrueType file for %s.", f->family);
		return NULL;
	}
	return get_font(f, url, max, len, progress, why, why_size);
}

// A preview fetched (data NULL: it wasn't, for why), kept and noted.
static void preview_done(const CatFont *f, char *data, int len, const char *why) {
	char path[128];
	preview_path(f, path, sizeof(path));
	bool ok = data && file_write_checked(path, data, len);
	if (data && !ok)
		sceIoRemove(path); // not half a font
	free(data);
	lock();
	Preview *p = preview_of(f->family);
	bool too_big = !data && strstr(why, "more than expected");
	p->state = ok ? PREVIEW_READY : too_big ? PREVIEW_TOO_BIG : PREVIEW_FAILED;
	p->size = ok ? len : 0;
	snprintf(p->why, sizeof(p->why), "%s", ok ? "" : data ? "Couldn't keep it on the memory card." : why);
	generation++;
	unlock();
}

// Several families' previews, from one stylesheet; one at a time if Google
// won't answer for them together.
static void fetch_batch(const CatFont *const *list, int count) {
	char why[128] = "";
	char *css = net_start(why, sizeof(why)) ? get_css(list, count, why, sizeof(why)) : NULL;
	if (!css && count > 1 && !strstr(why, "isn't connected")) {
		for (int i = 0; i < count; i++)
			fetch_batch(&list[i], 1);
		return;
	}
	for (int i = 0; i < count; i++) {
		char url[256], fwhy[128];
		int len = 0;
		char *data = NULL;
		if (!css)
			snprintf(fwhy, sizeof(fwhy), "%s", why);
		else if (!file_in_css(css, list[i], url, sizeof(url)))
			snprintf(fwhy, sizeof(fwhy), "Google Fonts didn't name a TrueType file for it.");
		else
			data = get_font(list[i], url, PREVIEW_MAX, &len, NULL, fwhy, sizeof(fwhy));
		preview_done(list[i], data, len, fwhy);
	}
	free(css);
}

static void tidy_previews(void) {
	sceIoMkdir(CACHE_DIR, 0777);
	sceIoMkdir(PREVIEW_DIR, 0777);
	int files = 0;
	SceUID dir = sceIoDopen(PREVIEW_DIR);
	if (dir < 0)
		return;
	SceIoDirent entry;
	while (memset(&entry, 0, sizeof(entry)), sceIoDread(dir, &entry) > 0)
		files++;
	sceIoDclose(dir);
	if (files > PREVIEW_FILES_MAX) {
		file_remove_tree(PREVIEW_DIR);
		sceIoMkdir(PREVIEW_DIR, 0777);
	}
}

static int preview_thread(SceSize args, void *argp) {
	(void)args;
	(void)argp;
	tidy_previews();
	for (;;) {
		sceKernelWaitSema(wake, 1, NULL);
		for (;;) {
			// the wanted ones with no preview yet, in the order they are wanted
			static CatFont batch[BATCH];
			const CatFont *list[BATCH];
			int count = 0;
			lock();
			for (int i = 0; i < wanted_count && count < BATCH; i++) {
				const CatFont *f = &wanted[i];
				Preview *p = preview_of(f->family);
				if (p->state != PREVIEW_NONE)
					continue;
				if (catalog_is_big(f) || f->size > 24 * 1024 * 1024) {
					p->state = PREVIEW_TOO_BIG;
					generation++;
					continue;
				}
				char path[128];
				preview_path(f, path, sizeof(path));
				SceIoStat st;
				if (sceIoGetstat(path, &st) >= 0 && st.st_size > 0) { // fetched before
					p->state = PREVIEW_READY;
					p->size = (int)st.st_size;
					generation++;
					continue;
				}
				p->state = PREVIEW_FETCHING;
				generation++;
				batch[count] = *f;
				list[count] = &batch[count];
				count++;
			}
			unlock();
			if (!count)
				break;
			fetch_batch(list, count);
		}
	}
	return 0;
}

bool gfonts_start(void) {
	mutex = sceKernelCreateMutex("engram_gfonts", 0, 0, NULL);
	wake = sceKernelCreateSema("engram_gfonts", 0, 0, 1, NULL);
	if (mutex < 0 || wake < 0)
		return false;
	gfonts_recount();
	SceUID thread = sceKernelCreateThread("engram_gfonts", preview_thread, 0x10000100, 128 * 1024, 0, 0, NULL);
	return thread >= 0 && sceKernelStartThread(thread, 0, NULL) >= 0;
}

// ---- downloading ----

static UpdateSay install_say;
static int said_tenths;

static int tenths_mb(int bytes) {
	return (int)((long long)bytes * 10 / (1024 * 1024));
}

// Only the big ones take long enough to need it.
static void install_progress(int got, int total) {
	int got10 = tenths_mb(got), total10 = tenths_mb(total);
	if (got10 == said_tenths || total < 1024 * 1024)
		return;
	said_tenths = got10;
	install_say(SAY_DIM, true, "Downloading... %d.%d of %d.%d MB", got10 / 10, got10 % 10, total10 / 10, total10 % 10);
}

bool gfonts_install(const CatFont *f, UpdateSay say) {
	char file[64], to[128], from[128];
	catalog_file_name(f, file, sizeof(file));
	snprintf(to, sizeof(to), GFONT_DIR "/%s", file);
	preview_path(f, from, sizeof(from));
	sceIoMkdir("ur0:data/engram", 0777);
	sceIoMkdir(GFONT_DIR, 0777);
	if (file_exists(to)) {
		say(SAY_TEXT, false, "%s is in " GFONT_DIR " already.", file);
		return true;
	}
	int len = 0;
	char *data = file_read(from, PREVIEW_MAX, &len); // fetched for its preview
	if (data && !is_font(data, len)) {
		free(data);
		data = NULL;
	}
	if (data) {
		say(SAY_TEXT, false, "%s came from Google Fonts with its preview.", f->family);
	} else {
		char why[128] = "";
		say(SAY_TEXT, false, "Asking Google Fonts for %s...", f->family);
		say(SAY_DIM, false, "Downloading...");
		install_say = say;
		said_tenths = -1;
		data = fetch_one(f, FONT_DOWNLOAD_MAX, &len, install_progress, why, sizeof(why));
		if (!data) {
			say(SAY_BAD, true, "%s", why);
			return false;
		}
		say(SAY_TEXT, true, "Downloaded %s (%d KB).", f->family, (len + 1023) / 1024);
	}
	bool ok = file_write_checked(to, data, len);
	free(data);
	if (!ok) {
		sceIoRemove(to);
		say(SAY_BAD, false, "Couldn't write %s (0x%08X).", to, (unsigned)file_write_error());
		gfonts_recount();
		return false;
	}
	gfonts_recount();
	say(SAY_GOOD, false, "Added %s to Engram's fonts.", file);
	// The home and lock screens' copy: its Latin letters only (fonttrim.h).
	int home = len, trimmed = 0;
	char why[96] = "";
	int tr = len > GFONT_LIVE_AREA_MAX ? font_trim_file(file, &trimmed, why, sizeof(why)) : TRIM_WHOLE;
	if (tr == TRIM_DONE) {
		home = trimmed;
		say(SAY_TEXT, false, "Trimmed to its Latin letters for the home and lock screens: %d KB (apps and the "
		                     "keyboard get the whole font).", (trimmed + 1023) / 1024);
	} else if (len > GFONT_LIVE_AREA_MAX) {
		say(SAY_DIM, false, "Not trimmed for the home screen: %s.", why);
	}
	if (home > GFONT_SHELL_MAX)
		say(SAY_TEXT, false, "It's over 512 KB, so choose it for apps or the keyboard: the home and lock screens "
		                     "take fonts up to 512 KB.");
	else if (home > GFONT_LIVE_AREA_MAX)
		say(SAY_TEXT, false, "It's over 64 KB: the home screen takes one font that big at a time (the Live Area's, "
		                     "or a place's, shared by any on the same font). Choose it in Settings > System > "
		                     "Engram > Font.");
	else
		say(SAY_TEXT, false, "Choose it in Settings > System > Engram > Font.");
	if (folder_count > GFONT_LIST_MAX)
		say(SAY_BAD, false, "The folder has %d fonts now, and Engram's Font settings list %d of them.", folder_count,
		    GFONT_LIST_MAX);
	return true;
}

bool gfonts_remove(const CatFont *f, UpdateSay say) {
	char file[64], path[128];
	catalog_file_name(f, file, sizeof(file));
	snprintf(path, sizeof(path), GFONT_DIR "/%s", file);
	int res = sceIoRemove(path);
	char trim[160];
	snprintf(trim, sizeof(trim), FONT_TRIM_DIR "/%s", file);
	sceIoRemove(trim); // its home screen copy
	gfonts_recount();
	if (res < 0) {
		say(SAY_BAD, false, "Couldn't delete %s (0x%08X).", path, (unsigned)res);
		return false;
	}
	say(SAY_GOOD, false, "Took %s out of Engram's fonts.", file);
	say(SAY_TEXT, false, "Where Engram used it, it shows the system font now.");
	return true;
}
