#include "gcatalog.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "net.h"

#define LIST_URL "https://fonts.google.com/metadata/fonts"
#define LIST_MAX (12 * 1024 * 1024) // the list was 2.7 MB in December 2026
#define CACHE_DIR "ux0:data/engram_installer"
#define CACHE_PATH CACHE_DIR "/gfonts.tsv"
#define CACHE_HEAD "engram-gfonts 1"
#define CACHE_MAX (2 * 1024 * 1024)
#define FONTS_MIN 100 // fewer than this, and it isn't the list it should be

const char *const CAT_KIND_NAMES[CAT_KINDS] = {"Sans Serif", "Serif", "Display", "Handwriting", "Monospace"};

static const char *const LANG_SUBSETS[CAT_LANGS] = {
	"latin",    "latin-ext",          "cyrillic",            "greek",            "vietnamese", "japanese",
	"korean",   "chinese-simplified", "chinese-traditional", "chinese-hongkong", "arabic",     "hebrew",
	"thai",     "devanagari",         "bengali",             "tamil",
};
const char *const CAT_LANG_NAMES[CAT_LANGS] = {
	"Latin",  "Latin Extended",       "Cyrillic",              "Greek",                 "Vietnamese", "Japanese",
	"Korean", "Chinese (Simplified)", "Chinese (Traditional)", "Chinese (Hong Kong)",   "Arabic",     "Hebrew",
	"Thai",   "Devanagari",           "Bengali",               "Tamil",
};

static CatFont *fonts, *pending; // the list shown, and a newer one waiting to take its place
static int font_count, pending_count;
static CatalogInfo info;
static int generation;
static bool asked; // this time the app has run
static SceUID mutex = -1, wake = -1;

static void lock(void) {
	sceKernelLockMutex(mutex, 1, NULL);
}

static void unlock(void) {
	sceKernelUnlockMutex(mutex, 1);
}

// ---- reading the list ----
// Just enough JSON for it: values are stepped over whole, and only the keys
// wanted are read. Everything is checked against the end of the text.

static const char *skip_ws(const char *p, const char *end) {
	while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t'))
		p++;
	return p;
}

// Appends a character to out, as Latin-1: what the app's fonts draw.
static void put_char(char *out, int size, int *n, unsigned code) {
	if (*n < size - 1)
		out[(*n)++] = code < 256 ? (char)code : '?';
}

// The string at p (its opening quote), into out; returns what follows it, or
// NULL if it doesn't end. out may be NULL to step over it.
static const char *read_string(const char *p, const char *end, char *out, int size) {
	if (p >= end || *p != '"')
		return NULL;
	p++;
	int n = 0;
	while (p < end && *p != '"') {
		unsigned c = (unsigned char)*p++;
		if (c == '\\') {
			if (p >= end)
				return NULL;
			char e = *p++;
			if (e == 'u') {
				if (end - p < 4)
					return NULL;
				unsigned code = 0;
				for (int i = 0; i < 4; i++) {
					char h = p[i];
					code = code * 16 + (unsigned)(h >= '0' && h <= '9'   ? h - '0'
					                              : h >= 'a' && h <= 'f' ? h - 'a' + 10
					                              : h >= 'A' && h <= 'F' ? h - 'A' + 10
					                                                     : 0);
				}
				p += 4;
				c = code;
			} else {
				c = e == 'n' || e == 't' || e == 'r' ? ' ' : (unsigned char)e;
			}
		} else if (c >= 0xC0) { // UTF-8
			int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
			c &= more == 3 ? 0x07 : more == 2 ? 0x0F : 0x1F;
			for (int i = 0; i < more && p < end; i++)
				c = (c << 6) | ((unsigned char)*p++ & 0x3F);
		}
		if (out)
			put_char(out, size, &n, c);
	}
	if (p >= end)
		return NULL;
	if (out)
		out[n] = '\0';
	return p + 1;
}

// Steps over the value at p.
static const char *skip_value(const char *p, const char *end) {
	p = skip_ws(p, end);
	if (p >= end)
		return NULL;
	if (*p == '"')
		return read_string(p, end, NULL, 0);
	if (*p == '{' || *p == '[') {
		int depth = 0;
		while (p < end) {
			if (*p == '"') {
				p = read_string(p, end, NULL, 0);
				if (!p)
					return NULL;
				continue;
			}
			if (*p == '{' || *p == '[')
				depth++;
			else if ((*p == '}' || *p == ']') && --depth == 0)
				return p + 1;
			p++;
		}
		return NULL;
	}
	while (p < end && *p != ',' && *p != '}' && *p != ']')
		p++;
	return p;
}

static long read_number(const char *p, const char *end) {
	long v = 0;
	bool minus = p < end && *p == '-';
	if (minus)
		p++;
	while (p < end && *p >= '0' && *p <= '9')
		v = v * 10 + (*p++ - '0');
	return minus ? -v : v;
}

// Each string of a list, handed to take.
typedef void (*TakeString)(CatFont *f, const char *s);

static const char *read_strings(const char *p, const char *end, CatFont *f, TakeString take) {
	p = skip_ws(p, end);
	if (p >= end || *p != '[')
		return skip_value(p, end);
	p++;
	for (;;) {
		p = skip_ws(p, end);
		if (p >= end)
			return NULL;
		if (*p == ']')
			return p + 1;
		if (*p == ',') {
			p++;
			continue;
		}
		char s[96];
		if (*p == '"') {
			p = read_string(p, end, s, sizeof(s));
			if (!p)
				return NULL;
			take(f, s);
		} else {
			p = skip_value(p, end);
			if (!p)
				return NULL;
		}
	}
}

static void take_designer(CatFont *f, const char *s) {
	int n = (int)strlen(f->designer);
	if (n)
		snprintf(f->designer + n, sizeof(f->designer) - (size_t)n, ", %s", s);
	else
		snprintf(f->designer, sizeof(f->designer), "%s", s);
}

static void take_subset(CatFont *f, const char *s) {
	for (int i = 0; i < CAT_LANGS; i++)
		if (!strcmp(s, LANG_SUBSETS[i]))
			f->langs |= 1u << i;
}

// The family's styles ("400", "700i", ...): how many, and the one to download.
static const char *read_styles(const char *p, const char *end, CatFont *f) {
	p = skip_ws(p, end);
	if (p >= end || *p != '{')
		return skip_value(p, end);
	p++;
	int best = -1, best_italic = 1, styles = 0;
	for (;;) {
		p = skip_ws(p, end);
		if (p >= end)
			return NULL;
		if (*p == '}') {
			p++;
			break;
		}
		if (*p == ',') {
			p++;
			continue;
		}
		char key[16];
		p = read_string(p, end, key, sizeof(key));
		p = p ? skip_ws(p, end) : NULL;
		if (!p || *p != ':')
			return NULL;
		p = skip_value(p + 1, end);
		if (!p)
			return NULL;
		int weight = (int)read_number(key, key + strlen(key));
		int italic = strchr(key, 'i') ? 1 : 0;
		if (weight < 100 || weight > 1000)
			continue;
		styles++;
		// upright before italic, then the nearest to 400 (the lighter of two as near)
		int d = weight > 400 ? weight - 400 : 400 - weight, bd = best > 400 ? best - 400 : 400 - best;
		if (best < 0 || italic < best_italic || (italic == best_italic && (d < bd || (d == bd && weight < best)))) {
			best = weight;
			best_italic = italic;
		}
	}
	f->styles = (uint8_t)(styles > 255 ? 255 : styles);
	f->weight = (uint16_t)(best < 0 ? 400 : best);
	f->italic = best >= 0 && best_italic;
	return p;
}

static const char *read_family(const char *p, const char *end, CatFont *f) {
	memset(f, 0, sizeof(*f));
	f->weight = 400;
	p = skip_ws(p, end);
	if (p >= end || *p != '{')
		return NULL;
	p++;
	for (;;) {
		p = skip_ws(p, end);
		if (p >= end)
			return NULL;
		if (*p == '}')
			return p + 1;
		if (*p == ',') {
			p++;
			continue;
		}
		char key[32];
		p = read_string(p, end, key, sizeof(key));
		p = p ? skip_ws(p, end) : NULL;
		if (!p || *p != ':')
			return NULL;
		p = skip_ws(p + 1, end);
		if (!strcmp(key, "family") && p < end && *p == '"') {
			p = read_string(p, end, f->family, sizeof(f->family));
		} else if (!strcmp(key, "category") && p < end && *p == '"') {
			char kind[32];
			p = read_string(p, end, kind, sizeof(kind));
			for (int i = 0; i < CAT_KINDS; i++)
				if (!strcmp(kind, CAT_KIND_NAMES[i]))
					f->kind = (uint8_t)i;
		} else if (!strcmp(key, "dateAdded") && p < end && *p == '"') {
			char date[16];
			p = read_string(p, end, date, sizeof(date));
			if (strlen(date) == 10)
				f->added = (uint32_t)(read_number(date, date + 4) * 10000 + read_number(date + 5, date + 7) * 100 +
				                      read_number(date + 8, date + 10));
		} else if (!strcmp(key, "popularity") || !strcmp(key, "trending") || !strcmp(key, "size")) {
			long v = read_number(p, end);
			if (key[0] == 'p')
				f->popularity = (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
			else if (key[0] == 't')
				f->trending = (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
			else
				f->size = (uint32_t)(v < 0 ? 0 : v);
			p = skip_value(p, end);
		} else if (!strcmp(key, "designers")) {
			p = read_strings(p, end, f, take_designer);
		} else if (!strcmp(key, "subsets")) {
			p = read_strings(p, end, f, take_subset);
		} else if (!strcmp(key, "fonts")) {
			p = read_styles(p, end, f);
		} else {
			p = skip_value(p, end);
		}
		if (!p)
			return NULL;
	}
}

// The families of the list, malloc'd. -1 if it isn't the list.
static int parse_list(const char *json, int len, CatFont **out) {
	const char *end = json + len;
	const char *p = strstr(json, "\"familyMetadataList\"");
	if (!p)
		return -1;
	p = skip_ws(p + 20, end);
	if (p >= end || *p != ':')
		return -1;
	p = skip_ws(p + 1, end);
	if (p >= end || *p != '[')
		return -1;
	p++;
	int count = 0, room = 2048;
	CatFont *list = malloc(sizeof(CatFont) * (size_t)room);
	while (list) {
		p = skip_ws(p, end);
		if (p >= end)
			break;
		if (*p == ']') {
			*out = list;
			return count;
		}
		if (*p == ',') {
			p++;
			continue;
		}
		if (count == room) {
			room *= 2;
			CatFont *bigger = realloc(list, sizeof(CatFont) * (size_t)room);
			if (!bigger)
				break;
			list = bigger;
		}
		p = read_family(p, end, &list[count]);
		if (!p)
			break;
		bool ok = list[count].family[0] != '\0';
		for (const char *c = list[count].family; ok && *c; c++)
			ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == ' ';
		if (ok) // (a family whose name isn't letters, digits and spaces is left out: it couldn't be asked for)
			count++;
	}
	free(list);
	return -1;
}

// ---- kept on the memory card ----

static void clean(char *s) {
	for (; *s; s++)
		if (*s == '\t' || *s == '\n' || *s == '\r')
			*s = ' ';
}

static void save_list(const CatFont *list, int count) {
	size_t room = (size_t)count * 160 + 64, n = 0;
	char *text = malloc(room);
	if (!text)
		return;
	n += (size_t)snprintf(text, room, CACHE_HEAD "\n");
	for (int i = 0; i < count && n < room; i++) {
		CatFont f = list[i];
		clean(f.family);
		clean(f.designer);
		n += (size_t)snprintf(text + n, room - n, "%s\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\n", f.family,
		                      f.designer, f.kind, f.styles, f.weight, f.italic ? 1u : 0u, f.popularity, f.trending,
		                      (unsigned)f.added, (unsigned)f.size, (unsigned)f.langs);
	}
	sceIoMkdir(CACHE_DIR, 0777);
	if (n < room)
		file_write_checked(CACHE_PATH, text, (int)n);
	free(text);
}

// One field of a line, up to the next tab; returns what follows it.
static char *field(char *p, char **out) {
	*out = p;
	while (*p && *p != '\t' && *p != '\n')
		p++;
	if (*p == '\t')
		*p++ = '\0';
	return p;
}

static int load_list(CatFont **out) {
	int len = 0;
	char *text = file_read(CACHE_PATH, CACHE_MAX, &len);
	if (!text)
		return 0;
	if (strncmp(text, CACHE_HEAD "\n", strlen(CACHE_HEAD) + 1) != 0) {
		free(text);
		return 0;
	}
	int lines = 0;
	for (char *c = text; *c; c++)
		lines += *c == '\n';
	CatFont *list = malloc(sizeof(CatFont) * (size_t)(lines + 1));
	int count = 0;
	char *line = strchr(text, '\n') + 1;
	while (list && *line) {
		char *next = strchr(line, '\n');
		if (!next)
			break;
		*next = '\0';
		char *v[11];
		char *p = line;
		for (int i = 0; i < 11; i++)
			p = field(p, &v[i]);
		CatFont *f = &list[count];
		memset(f, 0, sizeof(*f));
		snprintf(f->family, sizeof(f->family), "%s", v[0]);
		snprintf(f->designer, sizeof(f->designer), "%s", v[1]);
		f->kind = (uint8_t)strtoul(v[2], NULL, 10);
		f->styles = (uint8_t)strtoul(v[3], NULL, 10);
		f->weight = (uint16_t)strtoul(v[4], NULL, 10);
		f->italic = strtoul(v[5], NULL, 10) != 0;
		f->popularity = (uint16_t)strtoul(v[6], NULL, 10);
		f->trending = (uint16_t)strtoul(v[7], NULL, 10);
		f->added = (uint32_t)strtoul(v[8], NULL, 10);
		f->size = (uint32_t)strtoul(v[9], NULL, 10);
		f->langs = (uint32_t)strtoul(v[10], NULL, 10);
		if (f->family[0] && f->kind < CAT_KINDS && f->weight >= 100 && f->weight <= 1000)
			count++;
		line = next + 1;
	}
	free(text);
	if (count < FONTS_MIN) {
		free(list);
		return 0;
	}
	*out = list;
	return count;
}

// ---- asking Google ----

static void progress(int got, int total) {
	if (got / (128 * 1024) != info.got / (128 * 1024))
		generation++;
	info.got = got;
	info.total = total;
}

static int catalog_thread(SceSize args, void *argp) {
	(void)args;
	(void)argp;
	for (;;) {
		sceKernelWaitSema(wake, 1, NULL);
		lock();
		info.state = CATALOG_ASKING;
		info.got = info.total = 0;
		generation++;
		unlock();
		char why[128] = "";
		int len = 0, count = -1;
		CatFont *list = NULL;
		char *json = net_start(why, sizeof(why)) ? net_get(LIST_URL, "application/json", LIST_MAX, &len, progress, why,
		                                                   sizeof(why))
		                                         : NULL;
		if (json) {
			count = parse_list(json, len, &list);
			free(json);
			if (count < FONTS_MIN) {
				free(list);
				list = NULL;
				snprintf(why, sizeof(why), "Google Fonts' list wasn't as this app expects it.");
			} else {
				save_list(list, count);
			}
		}
		lock();
		if (list) {
			free(pending);
			pending = list;
			pending_count = count;
		}
		info.state = list ? CATALOG_FRESH : CATALOG_FAILED;
		snprintf(info.why, sizeof(info.why), "%s", why);
		generation++;
		unlock();
	}
	return 0;
}

bool catalog_start(void) {
	mutex = sceKernelCreateMutex("engram_catalog", 0, 0, NULL);
	wake = sceKernelCreateSema("engram_catalog", 0, 0, 1, NULL);
	if (mutex < 0 || wake < 0)
		return false;
	font_count = load_list(&fonts);
	SceUID thread = sceKernelCreateThread("engram_catalog", catalog_thread, 0x10000100, 128 * 1024, 0, 0, NULL);
	return thread >= 0 && sceKernelStartThread(thread, 0, NULL) >= 0;
}

void catalog_ask(void) {
	lock();
	bool go = (!asked || info.state == CATALOG_FAILED) && info.state != CATALOG_ASKING;
	if (go) {
		asked = true;
		info.state = CATALOG_ASKING; // (so a second ask before the thread starts doesn't count)
	}
	unlock();
	if (go)
		sceKernelSignalSema(wake, 1);
}

void catalog_info(CatalogInfo *out) {
	lock();
	*out = info;
	unlock();
}

int catalog_generation(void) {
	return generation;
}

bool catalog_adopt(void) {
	lock();
	CatFont *list = pending;
	int count = pending_count;
	pending = NULL;
	unlock();
	if (!list)
		return false;
	free(fonts);
	fonts = list;
	font_count = count;
	return true;
}

int catalog_count(void) {
	return font_count;
}

const CatFont *catalog_font(int index) {
	return index >= 0 && index < font_count ? &fonts[index] : NULL;
}

void catalog_file_name(const CatFont *f, char *out, int size) {
	static const char *const WEIGHTS[] = {"Thin", "ExtraLight", "Light", "Regular", "Medium",
	                                      "SemiBold", "Bold", "ExtraBold", "Black"};
	char name[CAT_FAMILY_MAX];
	int n = 0;
	for (const char *c = f->family; *c && n < (int)sizeof(name) - 1; c++)
		if (*c != ' ')
			name[n++] = *c;
	name[n] = '\0';
	int w = (f->weight + 50) / 100 - 1;
	const char *style = w >= 0 && w < 9 ? WEIGHTS[w] : "Regular";
	if (f->italic)
		snprintf(out, (size_t)size, "%s-%sItalic.ttf", name, w == 3 ? "" : style);
	else
		snprintf(out, (size_t)size, "%s-%s.ttf", name, style);
}

bool catalog_is_big(const CatFont *f) {
	return (f->langs & CAT_LANG_BIG_MASK) != 0;
}
