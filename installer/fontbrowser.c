#include "fontbrowser.h"

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "gcatalog.h"
#include "fonttrim.h"
#include "gfonts.h"
#include "gfx.h"
#include "tap.h"
#include "ui.h"
#include "update.h"

static FbSetup set;

// ---- what is shown of the list ----

enum { SORT_POPULAR, SORT_TRENDING, SORT_NEWEST, SORT_NAME, SORTS };
static const char *const SORT_NAMES[SORTS] = {"Popular", "Trending", "Newest", "Name"};
enum { SAMPLE_SENTENCE, SAMPLE_NAME, SAMPLE_ALPHABET, SAMPLE_NUMBERS, SAMPLE_OWN, SAMPLES };
static const char *const SAMPLE_NAMES[SAMPLES] = {"Sentence", "Font name", "Alphabet", "Numbers", "Your text"};
enum { SHOW_ALL, SHOW_MINE, SHOWS };
static const char *const SHOW_NAMES[SHOWS] = {"All fonts", "On your Vita"};
#define SENTENCE "The quick brown fox jumps over the lazy dog"
#define ALPHABET_UPPER "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
#define ALPHABET_LOWER "abcdefghijklmnopqrstuvwxyz"
#define NUMBERS "0123456789 !?&@#$%*()"

static int sort_by, kind_filter = -1, lang_filter = -1, sample_kind = SAMPLE_NAME, show;
static char query[32], own_text[48] = "Type your own text";
static int *view, view_count, view_room;
static int sel, top_row; // the family chosen, by its place in view, and the first row of cards showing

// The chips under the search box: each opens a list of its choices.
enum { CHIP_SORT, CHIP_KIND, CHIP_LANG, CHIP_SAMPLE, CHIP_SHOW, CHIPS };
static int chip_x[CHIPS], chip_w[CHIPS]; // where the last drawing put them

// Where the buttons act.
enum { FOCUS_SEARCH, FOCUS_CHIPS, FOCUS_GRID, FOCUS_RAIL };
static int focus = FOCUS_GRID, chip;
static bool family_page;  // a family's own page is open, over the cards
static bool remove_armed; // Square was pressed once on a family that is on the Vita
static bool dropdown;     // a chip's choices are open
static int dd_sel, dd_top;
static bool keyboard; // the on-screen keyboard is open, typing into the search or the sample
static bool kb_sample;
static int kb_row, kb_col;
static bool kb_shift;
// A download or a delete: what it says goes up as it happens, on the family's page.
static bool job, job_running, job_ok;
#define LOG_LINES 7
static char log_text[LOG_LINES][128];
static uint32_t log_color[LOG_LINES];
static int log_count;
static int seen_catalog = -1, seen_previews = -1;

// Layout
#define TOP_Y 18 // the search box
#define SEARCH_X 300
#define SEARCH_W 404
#define SEARCH_H 40
#define CHIP_Y 72
#define CHIP_H 30
#define GRID_X 40
#define GRID_Y 114
#define CARD_W 436
#define CARD_H 104
#define CARD_GAP_X 8
#define CARD_GAP_Y 9
#define GRID_ROWS 3
#define GRID_COLS 2
#define PAGE_X 40 // a family's page
#define PAGE_Y 72
#define PAGE_W 572
#define PAGE_H 380
#define INFO_X 624
#define INFO_W 296
#define KB_KEY_W 58
#define KB_KEY_H 34
#define KB_GAP 6
#define KB_X ((960 - (10 * (KB_KEY_W + KB_GAP) - KB_GAP)) / 2)
#define KB_Y 248
#define DD_ROW_H 30
#define DD_ROWS 9
#define DD_W 300
#define BACK_X (PAGE_X + 22) // a family's page: its back button
#define BACK_Y (PAGE_Y + PAGE_H - 54)
#define BACK_W 200
#define BACK_H 38
#define GET_X (INFO_X + 18) // and its download button
#define GET_Y (PAGE_Y + PAGE_H - 58)
#define GET_W (INFO_W - 36)
#define GET_H 42
static bool touch_dirty; // a tap or a swipe changed something: draw again (tap.h reads the screen)
// The rail down the left: 0-9, then A to Z. Choosing one sorts by name and
// goes to the first family starting with it. In the margin left of the cards.
#define RAIL_COUNT 27
#define RAIL_X 6
#define RAIL_W 28
#define RAIL_Y CHIP_Y
#define RAIL_H (GRID_Y + GRID_ROWS * CARD_H + (GRID_ROWS - 1) * CARD_GAP_Y - CHIP_Y)
#define RAIL_STEP ((float)RAIL_H / RAIL_COUNT)
static int rail_sel;                 // the rail's entry chosen with the buttons
static bool letter_has[RAIL_COUNT]; // which have families among those showing

static void fb_say(SayKind kind, bool again, const char *fmt, ...) {
	static const uint32_t colors[] = {COLOR_TEXT, COLOR_DIM, COLOR_GOOD, COLOR_BAD};
	if (again && log_count)
		log_count--;
	if (log_count == LOG_LINES) {
		memmove(log_text, log_text[1], sizeof(log_text[0]) * (LOG_LINES - 1));
		memmove(log_color, log_color + 1, sizeof(log_color[0]) * (LOG_LINES - 1));
		log_count--;
	}
	va_list args;
	va_start(args, fmt);
	vsnprintf(log_text[log_count], sizeof(log_text[0]), fmt, args);
	va_end(args);
	log_color[log_count++] = colors[kind];
	if (set.present)
		set.present();
}

// Lower case letters and digits only: "Open Sans" and "opensans" are the same search.
static void plain(const char *s, char *out, int size) {
	int n = 0;
	for (; *s && n < size - 1; s++) {
		char c = *s;
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
			out[n++] = c;
	}
	out[n] = '\0';
}

static int compare(const void *pa, const void *pb) {
	const CatFont *a = catalog_font(*(const int *)pa), *b = catalog_font(*(const int *)pb);
	unsigned ka, kb;
	switch (sort_by) {
	case SORT_TRENDING:
		ka = a->trending ? a->trending : 65536;
		kb = b->trending ? b->trending : 65536;
		break;
	case SORT_NEWEST:
		ka = 99999999u - a->added;
		kb = 99999999u - b->added;
		break;
	case SORT_NAME:
		return strcasecmp(a->family, b->family);
	default:
		ka = a->popularity ? a->popularity : 65536;
		kb = b->popularity ? b->popularity : 65536;
	}
	return ka < kb ? -1 : ka > kb ? 1 : strcasecmp(a->family, b->family);
}

// A family's place on the rail: 0 for a digit (or anything not a letter), 1 to 26 for A to Z.
static int letter_of(const CatFont *f) {
	char c = f->family[0];
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 1;
	if (c >= 'A' && c <= 'Z')
		return c - 'A' + 1;
	return 0;
}

static const CatFont *chosen(void) {
	return sel >= 0 && sel < view_count ? catalog_font(view[sel]) : NULL;
}

static void keep_in_sight(void) {
	int row = sel / GRID_COLS;
	if (row < top_row)
		top_row = row;
	if (row >= top_row + GRID_ROWS)
		top_row = row - GRID_ROWS + 1;
	if (top_row < 0)
		top_row = 0;
}

// The families that pass the search and the filters, in the order chosen.
// The one chosen stays chosen if it is still there.
static void rebuild(void) {
	char keep[CAT_FAMILY_MAX] = "";
	const CatFont *was = chosen();
	if (was)
		snprintf(keep, sizeof(keep), "%s", was->family);
	int n = catalog_count();
	if (n > view_room) {
		int *bigger = realloc(view, sizeof(int) * (size_t)n);
		if (!bigger)
			n = view_room;
		else {
			view = bigger;
			view_room = n;
		}
	}
	char q[32];
	plain(query, q, sizeof(q));
	view_count = 0;
	for (int i = 0; i < n; i++) {
		const CatFont *f = catalog_font(i);
		if (kind_filter >= 0 && f->kind != kind_filter)
			continue;
		if (lang_filter >= 0 && !(f->langs & (1u << lang_filter)))
			continue;
		if (q[0]) {
			char name[CAT_FAMILY_MAX + CAT_DESIGNER_MAX];
			plain(f->family, name, CAT_FAMILY_MAX);
			plain(f->designer, name + strlen(name), CAT_DESIGNER_MAX);
			if (!strstr(name, q))
				continue;
		}
		if (show == SHOW_MINE) {
			char file[64];
			catalog_file_name(f, file, sizeof(file));
			if (!gfonts_in_folder(file))
				continue;
		}
		view[view_count++] = i;
	}
	qsort(view, (size_t)view_count, sizeof(int), compare);
	memset(letter_has, 0, sizeof(letter_has));
	for (int i = 0; i < view_count; i++)
		letter_has[letter_of(catalog_font(view[i]))] = true;
	sel = 0;
	for (int i = 0; keep[0] && i < view_count; i++)
		if (!strcmp(catalog_font(view[i])->family, keep))
			sel = i;
	top_row = sel / GRID_COLS - 1;
	keep_in_sight();
}

// Back to the first card, as after a setting changes.
static void go_top(void) {
	sel = 0;
	top_row = 0;
}

// The rail: sorted by name, the first family starting with that letter, or
// the next one there is.
static void jump_to_letter(int letter) {
	if (sort_by != SORT_NAME) {
		sort_by = SORT_NAME;
		rebuild();
	}
	if (!view_count)
		return;
	int i = 0;
	while (i < view_count - 1 && letter_of(catalog_font(view[i])) < letter)
		i++;
	sel = i;
	top_row = sel / GRID_COLS;
	int max_top = (view_count + GRID_COLS - 1) / GRID_COLS - GRID_ROWS;
	if (top_row > max_top)
		top_row = max_top;
	if (top_row < 0)
		top_row = 0;
}

// ---- setting up ----

void fb_setup(const FbSetup *setup) {
	set = *setup;
}

void fb_start(void) {
	catalog_start();
	gfonts_start();
	rebuild();
}

void fb_open(void) {
	tap_clear();
	catalog_ask();
	gfonts_recount();
	family_page = keyboard = dropdown = job = remove_armed = false;
	focus = FOCUS_GRID;
	rebuild();
}

int fb_family_count(void) {
	return catalog_count();
}

int fb_kind_count(int kind) {
	int n = 0;
	for (int i = 0; i < catalog_count(); i++)
		n += catalog_font(i)->kind == kind;
	return n;
}

bool fb_tick(void) {
	bool redraw = touch_dirty;
	touch_dirty = false;
	if (catalog_adopt()) {
		rebuild();
		redraw = true;
	}
	if (catalog_generation() != seen_catalog) {
		seen_catalog = catalog_generation();
		redraw = true;
	}
	if (gfonts_generation() != seen_previews) {
		seen_previews = gfonts_generation();
		redraw = true;
	}
	// the previews wanted: the family chosen first, then the rest of the cards showing
	const CatFont *want[GFONT_WANT_MAX];
	int n = 0;
	const CatFont *f = chosen();
	if (f)
		want[n++] = f;
	if (!family_page)
		for (int i = top_row * GRID_COLS; i < (top_row + GRID_ROWS) * GRID_COLS && i < view_count && n < GFONT_WANT_MAX; i++)
			if (i != sel)
				want[n++] = catalog_font(view[i]);
	gfonts_want(want, n);
	return redraw;
}

// ---- the chips ----

static int option_count(int c) {
	return c == CHIP_SORT     ? SORTS
	       : c == CHIP_KIND   ? CAT_KINDS + 1
	       : c == CHIP_LANG   ? CAT_LANGS + 1
	       : c == CHIP_SAMPLE ? SAMPLES
	                          : SHOWS;
}

static const char *option_name(int c, int i) {
	switch (c) {
	case CHIP_SORT:
		return SORT_NAMES[i];
	case CHIP_KIND:
		return i ? CAT_KIND_NAMES[i - 1] : "All kinds";
	case CHIP_LANG:
		return i ? CAT_LANG_NAMES[i - 1] : "All languages";
	case CHIP_SAMPLE:
		return SAMPLE_NAMES[i];
	default:
		return SHOW_NAMES[i];
	}
}

static int option_now(int c) {
	return c == CHIP_SORT     ? sort_by
	       : c == CHIP_KIND   ? kind_filter + 1
	       : c == CHIP_LANG   ? lang_filter + 1
	       : c == CHIP_SAMPLE ? sample_kind
	                          : show;
}

static void option_pick(int c, int i) {
	switch (c) {
	case CHIP_SORT:
		sort_by = i;
		break;
	case CHIP_KIND:
		kind_filter = i - 1;
		break;
	case CHIP_LANG:
		lang_filter = i - 1;
		break;
	case CHIP_SAMPLE:
		sample_kind = i;
		break;
	default:
		show = i;
	}
	if (c != CHIP_SAMPLE)
		rebuild();
	go_top();
}

static void chip_label(int c, char *out, int size) {
	static const char *const LABELS[CHIPS] = {"Sort", "Category", "Language", "Sample", "Show"};
	int now = option_now(c);
	if (c == CHIP_KIND && now == 0)
		snprintf(out, (size_t)size, "Category: All");
	else if (c == CHIP_LANG && now == 0)
		snprintf(out, (size_t)size, "Language: All");
	else
		snprintf(out, (size_t)size, "%s: %s", LABELS[c], option_name(c, now));
}

// ---- the keyboard ----

static const char *const KB_ROWS[4] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm'&."};
enum { KEY_SHIFT, KEY_SPACE, KEY_DELETE, KEY_DONE, KB_BOTTOM };
static const char *const KB_BOTTOM_NAMES[KB_BOTTOM] = {"Aa", "Space", "Delete", "Done"};
static const int KB_BOTTOM_START[KB_BOTTOM + 1] = {0, 2, 6, 8, 10}; // in keys' widths

static char *kb_text(int *size) {
	*size = kb_sample ? (int)sizeof(own_text) : (int)sizeof(query);
	return kb_sample ? own_text : query;
}

static void kb_changed(void) {
	if (!kb_sample) {
		rebuild();
		go_top();
	}
}

static void kb_type(char c) {
	int size;
	char *text = kb_text(&size);
	int n = (int)strlen(text);
	if (n < size - 1) {
		text[n] = c;
		text[n + 1] = '\0';
		kb_changed();
	}
}

static void kb_delete(bool all) {
	int size;
	char *text = kb_text(&size);
	int n = (int)strlen(text);
	if (n) {
		text[all ? 0 : n - 1] = '\0';
		kb_changed();
	}
}

static void kb_press(void) {
	if (kb_row < 4) {
		char c = KB_ROWS[kb_row][kb_col];
		if (kb_shift && c >= 'a' && c <= 'z')
			c = (char)(c - 'a' + 'A');
		kb_type(c);
		return;
	}
	switch (kb_col) {
	case KEY_SHIFT:
		kb_shift = !kb_shift;
		break;
	case KEY_SPACE:
		kb_type(' ');
		break;
	case KEY_DELETE:
		kb_delete(false);
		break;
	default:
		keyboard = false;
	}
}

static void kb_open(bool sample) {
	keyboard = true;
	kb_sample = sample;
	kb_row = 1;
	kb_col = 0;
	kb_shift = false;
	if (sample && !strcmp(own_text, "Type your own text"))
		own_text[0] = '\0';
}

static void kb_move(unsigned pressed) {
	if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) {
		int count = kb_row < 4 ? 10 : KB_BOTTOM;
		kb_col = (kb_col + (pressed & SCE_CTRL_LEFT ? count - 1 : 1)) % count;
	} else if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
		int unit = kb_row < 4 ? kb_col : KB_BOTTOM_START[kb_col];
		kb_row = (kb_row + (pressed & SCE_CTRL_UP ? 4 : 1)) % 5;
		if (kb_row < 4) {
			kb_col = unit;
		} else {
			kb_col = 0;
			while (kb_col < KB_BOTTOM - 1 && KB_BOTTOM_START[kb_col + 1] <= unit)
				kb_col++;
		}
	}
}

// ---- a download or a delete ----

static void run_job(bool remove) {
	const CatFont *f = chosen();
	if (!f)
		return;
	CatFont copy = *f; // (the list may be redrawn while it runs, never changed)
	log_count = 0;
	job = job_running = true;
	job_ok = false;
	job_ok = remove ? gfonts_remove(&copy, fb_say) : gfonts_install(&copy, fb_say);
	job_running = false;
	remove_armed = false;
	if (show == SHOW_MINE)
		rebuild();
}

// ---- touch ----

#define inside tap_in

static void dropdown_rect(int *x, int *y, int *rows) {
	int count = option_count(chip);
	*rows = count < DD_ROWS ? count : DD_ROWS;
	*x = chip_x[chip];
	if (*x + DD_W > 920)
		*x = 920 - DD_W;
	*y = CHIP_Y + CHIP_H + 6;
}

// A swipe: the cards, or a chip's choices, follow the finger a row at a time.
static void apply_drag(void) {
	if (dropdown) {
		int count = option_count(chip), rows = tap_swipe(DD_ROW_H);
		if (rows && count > DD_ROWS) {
			dd_top -= rows;
			if (dd_top > count - DD_ROWS)
				dd_top = count - DD_ROWS;
			if (dd_top < 0)
				dd_top = 0;
			touch_dirty = true;
		}
	} else if (!family_page && !keyboard && view_count) {
		int rows = tap_swipe(CARD_H + CARD_GAP_Y);
		int max_top = (view_count + GRID_COLS - 1) / GRID_COLS - GRID_ROWS;
		if (rows) {
			top_row -= rows;
			if (top_row > max_top)
				top_row = max_top;
			if (top_row < 0)
				top_row = 0;
			// the card chosen stays among those showing
			int row = sel / GRID_COLS, col = sel % GRID_COLS;
			if (row < top_row)
				row = top_row;
			if (row >= top_row + GRID_ROWS)
				row = top_row + GRID_ROWS - 1;
			sel = row * GRID_COLS + col;
			if (sel >= view_count)
				sel = view_count - 1;
			touch_dirty = true;
		}
	} else {
		tap_swipe(1 << 20); // (nothing scrolls here: dropped)
	}
}

// A tap: whatever is under it, as its button would.
static void tap(int x, int y, bool *waited) {
	touch_dirty = true;
	if (job) {
		if (!job_running)
			job = false;
		return;
	}
	if (keyboard) {
		for (int r = 0; r < 4; r++)
			for (int c = 0; c < 10; c++)
				if (inside(x, y, KB_X + c * (KB_KEY_W + KB_GAP) - KB_GAP / 2, KB_Y + r * (KB_KEY_H + 6) - 3,
				           KB_KEY_W + KB_GAP, KB_KEY_H + 6)) {
					kb_row = r;
					kb_col = c;
					kb_press();
					return;
				}
		for (int k = 0; k < KB_BOTTOM; k++) {
			int kx = KB_X + KB_BOTTOM_START[k] * (KB_KEY_W + KB_GAP);
			int kw = (KB_BOTTOM_START[k + 1] - KB_BOTTOM_START[k]) * (KB_KEY_W + KB_GAP);
			if (inside(x, y, kx - KB_GAP / 2, KB_Y + 4 * (KB_KEY_H + 6) - 3, kw, KB_KEY_H + 6)) {
				kb_row = 4;
				kb_col = k;
				kb_press();
				return;
			}
		}
		int width = 10 * (KB_KEY_W + KB_GAP) - KB_GAP;
		if (inside(x, y, KB_X - 16, KB_Y - 44, width + 32, 5 * (KB_KEY_H + 6) + 52) ||
		    (!kb_sample && inside(x, y, SEARCH_X, TOP_Y, SEARCH_W, SEARCH_H)))
			return; // between the keys, or the search it is typing into
		keyboard = false; // anywhere else puts it away
		if (kb_sample && !own_text[0])
			snprintf(own_text, sizeof(own_text), "Type your own text");
		return;
	}
	if (dropdown) {
		int dx, dy, rows;
		dropdown_rect(&dx, &dy, &rows);
		for (int k = 0; k < rows; k++)
			if (inside(x, y, dx, dy + 6 + k * DD_ROW_H, DD_W, DD_ROW_H)) {
				dd_sel = dd_top + k;
				dropdown = false;
				option_pick(chip, dd_sel);
				if (chip == CHIP_SAMPLE && dd_sel == SAMPLE_OWN)
					kb_open(true);
				return;
			}
		dropdown = false; // a tap outside it closes it
		return;
	}
	if (inside(x, y, SEARCH_X, TOP_Y, SEARCH_W, SEARCH_H)) {
		focus = FOCUS_SEARCH;
		kb_open(false);
		return;
	}
	if (family_page) {
		if (inside(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) {
			family_page = remove_armed = false;
		} else if (inside(x, y, GET_X, GET_Y, GET_W, GET_H) && chosen()) {
			GFontInfo info;
			gfonts_info(chosen(), &info);
			if (!info.installed || remove_armed) {
				run_job(info.installed);
				*waited = true;
			} else {
				remove_armed = true; // tapped once more to delete
			}
		}
		return;
	}
	if (inside(x, y, 0, RAIL_Y, RAIL_X + RAIL_W + 4, RAIL_H)) {
		int letter = (int)((y - RAIL_Y) / RAIL_STEP);
		rail_sel = letter < 0 ? 0 : letter >= RAIL_COUNT ? RAIL_COUNT - 1 : letter;
		jump_to_letter(rail_sel);
		focus = FOCUS_GRID;
		return;
	}
	for (int c = 0; c < CHIPS; c++)
		if (chip_w[c] && inside(x, y, chip_x[c], CHIP_Y, chip_w[c], CHIP_H)) {
			chip = c;
			focus = FOCUS_CHIPS;
			dropdown = true;
			dd_sel = option_now(chip);
			dd_top = dd_sel >= DD_ROWS ? dd_sel - DD_ROWS + 1 : 0;
			return;
		}
	for (int r = 0; r < GRID_ROWS; r++)
		for (int c = 0; c < GRID_COLS; c++) {
			int i = (top_row + r) * GRID_COLS + c;
			if (i < view_count && inside(x, y, GRID_X + c * (CARD_W + CARD_GAP_X), GRID_Y + r * (CARD_H + CARD_GAP_Y),
			                             CARD_W, CARD_H)) {
				sel = i;
				focus = FOCUS_GRID;
				family_page = true;
				remove_armed = false;
				return;
			}
		}
}

// ---- the buttons ----

bool fb_input(unsigned pressed, bool idle, bool *waited) {
	*waited = false;
	if (!idle)
		return true;
	apply_drag();
	int tx, ty;
	if (tap_take(&tx, &ty)) {
		tap(tx, ty, waited);
		return true;
	}
	if (!pressed)
		return true;
	if (job) { // what it said is up: read it, then back
		if (pressed & (set.enter | set.back))
			job = false;
		return true;
	}
	if (keyboard) {
		if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT))
			kb_move(pressed);
		else if (pressed & set.enter)
			kb_press();
		else if (pressed & SCE_CTRL_SQUARE)
			kb_delete(false);
		else if (pressed & SCE_CTRL_LTRIGGER)
			kb_delete(true);
		else if (pressed & SCE_CTRL_RTRIGGER)
			kb_shift = !kb_shift;
		else if (pressed & SCE_CTRL_TRIANGLE)
			kb_type(' ');
		else if (pressed & (SCE_CTRL_START | set.back))
			keyboard = false;
		if (!keyboard && kb_sample && !own_text[0])
			snprintf(own_text, sizeof(own_text), "Type your own text");
		return true;
	}
	if (dropdown) {
		int count = option_count(chip);
		if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
			dd_sel = (dd_sel + (pressed & SCE_CTRL_UP ? count - 1 : 1)) % count;
			if (dd_sel < dd_top)
				dd_top = dd_sel;
			if (dd_sel >= dd_top + DD_ROWS)
				dd_top = dd_sel - DD_ROWS + 1;
		} else if (pressed & set.enter) {
			dropdown = false;
			option_pick(chip, dd_sel);
			if (chip == CHIP_SAMPLE && dd_sel == SAMPLE_OWN)
				kb_open(true);
		} else if (pressed & (set.back | SCE_CTRL_START)) {
			dropdown = false;
		}
		return true;
	}
	if (pressed & SCE_CTRL_START)
		return false;
	if (family_page) {
		const CatFont *f = chosen();
		GFontInfo info;
		if (f)
			gfonts_info(f, &info);
		if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { // the next family, without going back
			if (view_count)
				sel = (sel + (pressed & SCE_CTRL_UP ? view_count - 1 : 1)) % view_count;
			keep_in_sight();
			remove_armed = false;
		} else if (pressed & set.back) {
			family_page = remove_armed = false;
		} else if (f && (pressed & SCE_CTRL_SQUARE) && info.installed) {
			if (remove_armed) {
				run_job(true);
				*waited = true;
			} else {
				remove_armed = true; // asked once more first
			}
		} else if (f && (pressed & (set.enter | SCE_CTRL_SQUARE)) && !info.installed) {
			run_job(false);
			*waited = true;
		}
		return true;
	}
	if (pressed & SCE_CTRL_TRIANGLE) {
		focus = FOCUS_SEARCH;
		kb_open(false);
		return true;
	}
	switch (focus) {
	case FOCUS_RAIL:
		if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
			rail_sel += pressed & SCE_CTRL_UP ? -1 : 1;
			rail_sel = rail_sel < 0 ? RAIL_COUNT - 1 : rail_sel >= RAIL_COUNT ? 0 : rail_sel;
			jump_to_letter(rail_sel); // the cards follow as it moves
		} else if (pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { // the next letter that has fonts
			int step = pressed & SCE_CTRL_LTRIGGER ? -1 : 1;
			for (int k = 1; k < RAIL_COUNT; k++) {
				int l = (rail_sel + step * k + RAIL_COUNT) % RAIL_COUNT;
				if (letter_has[l]) {
					rail_sel = l;
					break;
				}
			}
			jump_to_letter(rail_sel);
		} else if (pressed & (SCE_CTRL_RIGHT | set.enter | set.back)) {
			focus = FOCUS_GRID;
		}
		break;
	case FOCUS_SEARCH:
		if (pressed & set.enter)
			kb_open(false);
		else if (pressed & SCE_CTRL_DOWN)
			focus = FOCUS_CHIPS;
		else if (pressed & set.back)
			focus = FOCUS_GRID;
		break;
	case FOCUS_CHIPS:
		if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))
			chip = (chip + (pressed & SCE_CTRL_LEFT ? CHIPS - 1 : 1)) % CHIPS;
		else if (pressed & SCE_CTRL_UP)
			focus = FOCUS_SEARCH;
		else if (pressed & (SCE_CTRL_DOWN | set.back))
			focus = FOCUS_GRID;
		else if (pressed & set.enter) {
			dropdown = true;
			dd_sel = option_now(chip);
			dd_top = dd_sel >= DD_ROWS ? dd_sel - DD_ROWS + 1 : 0;
		}
		break;
	default:
		if (pressed & set.back)
			return false;
		if ((pressed & SCE_CTRL_UP) && sel < GRID_COLS) {
			focus = FOCUS_CHIPS;
		} else if (pressed & SCE_CTRL_UP) {
			sel -= GRID_COLS;
		} else if (pressed & SCE_CTRL_DOWN) {
			if (sel + GRID_COLS < view_count)
				sel += GRID_COLS;
			else if (sel / GRID_COLS < (view_count - 1) / GRID_COLS)
				sel = view_count - 1; // the last row, when it has fewer cards
		} else if ((pressed & SCE_CTRL_LEFT) && sel % GRID_COLS == 0) {
			focus = FOCUS_RAIL; // the left column: on to the letters
			const CatFont *f = chosen();
			rail_sel = f ? letter_of(f) : 0;
		} else if ((pressed & SCE_CTRL_LEFT) && sel > 0) {
			sel--;
		} else if ((pressed & SCE_CTRL_RIGHT) && sel < view_count - 1) {
			sel++;
		} else if (pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { // a page of cards at a time
			int page = GRID_ROWS * GRID_COLS;
			sel += pressed & SCE_CTRL_LTRIGGER ? -page : page;
			if (sel >= view_count)
				sel = view_count - 1;
			if (sel < 0)
				sel = 0;
			top_row = sel / GRID_COLS - (pressed & SCE_CTRL_LTRIGGER ? 0 : GRID_ROWS - 1);
		} else if ((pressed & (set.enter | SCE_CTRL_SQUARE)) && chosen()) {
			family_page = true;
			remove_armed = false;
			GFontInfo info;
			gfonts_info(chosen(), &info);
			if ((pressed & SCE_CTRL_SQUARE) && !info.installed) { // straight to downloading it
				run_job(false);
				*waited = true;
			} else if (pressed & SCE_CTRL_SQUARE) {
				remove_armed = true;
			}
		}
		keep_in_sight();
	}
	return true;
}

// ---- drawing ----

// s cut short with "..." if it is wider than width at this size, in the font in use.
static void fit(char *s, float size, int width) {
	int len = (int)strlen(s);
	if (gfx_text_width(size, s) <= width)
		return;
	while (len > 1) {
		len--;
		memcpy(s + len, "...", 4);
		if (gfx_text_width(size, s) <= width)
			return;
	}
}

static void text_fit(int x, int y, float size, uint32_t color, int width, const char *s) {
	char buf[160];
	snprintf(buf, sizeof(buf), "%s", s);
	fit(buf, size, width);
	gfx_text(x, y, size, color, 255, buf);
}

static void size_text(int bytes, char *out, int size) {
	if (bytes < 1024 * 1024)
		snprintf(out, (size_t)size, "%d KB", (bytes + 1023) / 1024);
	else
		snprintf(out, (size_t)size, "%d.%d MB", bytes / (1024 * 1024), (int)((long long)bytes * 10 / (1024 * 1024)) % 10);
}

static void thousands(int n, char *out, int size) {
	if (n >= 1000)
		snprintf(out, (size_t)size, "%d,%03d", n / 1000, n % 1000);
	else
		snprintf(out, (size_t)size, "%d", n);
}

static const char *sample_of(const CatFont *f) {
	switch (sample_kind) {
	case SAMPLE_NAME:
		return f->family;
	case SAMPLE_ALPHABET:
		return ALPHABET_UPPER;
	case SAMPLE_NUMBERS:
		return NUMBERS;
	case SAMPLE_OWN:
		return own_text;
	default:
		return SENTENCE;
	}
}

// The font to draw a family in, if its preview is here and opens: -1 if not.
static int preview_handle(const GFontInfo *info) {
	return info->state == PREVIEW_READY ? gfx_preview_open(info->path, PREVIEW_MAX) : -1;
}

static const char *preview_note(const GFontInfo *info, bool opened) {
	switch (info->state) {
	case PREVIEW_READY:
		return opened ? "" : "This font won't open here, so Engram may not open it either.";
	case PREVIEW_TOO_BIG:
		return "No preview: a font this big is downloaded only if you choose it.";
	case PREVIEW_FAILED:
		return info->why[0] ? info->why : "No preview.";
	default:
		return "Getting its preview from Google Fonts...";
	}
}

// A magnifying glass: a ring and a handle.
static void magnifier(int cx, int cy) {
	gfx_dot(cx, cy, 8, COLOR_DIM, 255);
	gfx_dot(cx, cy, 6, COLOR_FIELD, 255);
	for (int i = 0; i < 4; i++)
		gfx_dot(cx + 7 + i, cy + 7 + i, 2, COLOR_DIM, 255);
}

static void render_header(void) {
	bool on = focus == FOCUS_SEARCH && !family_page && !dropdown && !keyboard;
	bool typing = keyboard && !kb_sample;
	gfx_panel(SEARCH_X, TOP_Y, SEARCH_W, SEARCH_H, SEARCH_H / 2, typing || on ? COLOR_ACCENT : COLOR_FIELD,
	          typing || on ? 120 : 255);
	gfx_panel(SEARCH_X + 2, TOP_Y + 2, SEARCH_W - 4, SEARCH_H - 4, SEARCH_H / 2 - 2, COLOR_FIELD, 255);
	magnifier(SEARCH_X + 24, TOP_Y + 18);
	char text[64];
	int count = catalog_count();
	if (query[0] || typing) {
		snprintf(text, sizeof(text), "%s%s", query, typing ? "|" : "");
		gfx_text(SEARCH_X + 46, TOP_Y + 9, 17.0f, COLOR_TEXT, 255, text);
	} else {
		char n[16];
		thousands(count, n, sizeof(n));
		snprintf(text, sizeof(text), count ? "Search %s font families" : "Search fonts", n);
		gfx_text(SEARCH_X + 46, TOP_Y + 9, 17.0f, COLOR_DIM, 255, text);
	}
	// how many show, and how the list is
	char shown[48], total[16];
	thousands(view_count, shown, sizeof(shown));
	thousands(count, total, sizeof(total));
	char line[64];
	if (view_count == count)
		snprintf(line, sizeof(line), "%s families", total);
	else
		snprintf(line, sizeof(line), "%s of %s", shown, total);
	gfx_text(920 - gfx_text_width(15.0f, line), TOP_Y + 1, 15.0f, COLOR_TEXT, 255, line);
	CatalogInfo info;
	catalog_info(&info);
	char state[96];
	uint32_t color = COLOR_DIM;
	if (info.state == CATALOG_ASKING)
		snprintf(state, sizeof(state), "Updating the list... %d.%d MB", info.got / (1024 * 1024),
		         (int)((long long)info.got * 10 / (1024 * 1024)) % 10);
	else if (info.state == CATALOG_FAILED && count)
		snprintf(state, sizeof(state), "Offline: the list from before"), color = COLOR_WARN;
	else if (info.state == CATALOG_FRESH)
		snprintf(state, sizeof(state), "From Google Fonts, up to date");
	else
		snprintf(state, sizeof(state), "From Google Fonts");
	gfx_text(920 - gfx_text_width(12.5f, state), TOP_Y + 23, 12.5f, color, 255, state);
}

static void render_chips(void) {
	int x = GRID_X;
	for (int c = 0; c < CHIPS; c++) {
		char label[48];
		chip_label(c, label, sizeof(label));
		int w = gfx_text_width(14.0f, label) + 30;
		bool on = focus == FOCUS_CHIPS && chip == c && !keyboard;
		bool changed = option_now(c) != (c == CHIP_SAMPLE ? SAMPLE_NAME : 0);
		gfx_panel(x, CHIP_Y, w, CHIP_H, CHIP_H / 2, on ? COLOR_ACCENT : RGB(255, 255, 255), on ? 84 : 18);
		gfx_text(x + 15, CHIP_Y + 6, 14.0f, on || !changed ? COLOR_TEXT : COLOR_ACCENT, 255, label);
		chip_x[c] = x;
		chip_w[c] = w;
		x += w + 8;
	}
}

static void render_card(int index, int x, int y) {
	const CatFont *f = catalog_font(view[index]);
	GFontInfo info;
	gfonts_info(f, &info);
	bool on = index == sel && focus == FOCUS_GRID && !keyboard;
	gfx_panel(x, y, CARD_W, CARD_H, 14, on ? COLOR_ACCENT : COLOR_PANEL, on ? 64 : PANEL_ALPHA);
	const char *tag = info.installed ? "On your Vita" : CAT_KIND_NAMES[f->kind];
	int tw = gfx_text_width(12.5f, tag);
	gfx_text(x + CARD_W - 16 - tw, y + 12, 12.5f, info.installed ? COLOR_GOOD : COLOR_DIM, 255, tag);
	text_fit(x + 16, y + 9, 15.0f, COLOR_TEXT, CARD_W - 48 - tw, f->family);
	char by[CAT_DESIGNER_MAX + 32];
	snprintf(by, sizeof(by), "%s  -  %d style%s", f->designer[0] ? f->designer : "Google Fonts", f->styles,
	         f->styles == 1 ? "" : "s");
	text_fit(x + 16, y + 30, 12.0f, COLOR_DIM, CARD_W - 32, by);
	int font = preview_handle(&info);
	if (font >= 0) {
		gfx_font_preview(font);
		text_fit(x + 16, y + 52, 30.0f, COLOR_TEXT, CARD_W - 32, sample_of(f));
		gfx_font(FONT_TEXT);
	} else {
		text_fit(x + 16, y + 62, 13.5f, info.state == PREVIEW_FAILED ? COLOR_WARN : COLOR_DIM, CARD_W - 32,
		         preview_note(&info, false));
	}
}

static void render_grid(void) {
	int count = catalog_count();
	if (!view_count) {
		CatalogInfo info;
		catalog_info(&info);
		char why[192];
		if (!count && info.state == CATALOG_ASKING)
			snprintf(why, sizeof(why), "Getting the list of fonts from Google Fonts... %d.%d MB",
			         info.got / (1024 * 1024), (int)((long long)info.got * 10 / (1024 * 1024)) % 10);
		else if (!count && info.state == CATALOG_FAILED)
			snprintf(why, sizeof(why), "Couldn't get the list of fonts. %s", info.why);
		else if (!count)
			snprintf(why, sizeof(why), "The list of fonts comes from Google Fonts when the Vita is online.");
		else if (query[0])
			snprintf(why, sizeof(why), "No fonts match \"%s\" with these filters.", query);
		else
			snprintf(why, sizeof(why), "No fonts match these filters.");
		gfx_panel(GRID_X, GRID_Y, 880, 120, 14, COLOR_PANEL, PANEL_ALPHA);
		gfx_text_wrap(GRID_X + 24, GRID_Y + 44, 832, 16.0f, 22, COLOR_DIM, why);
		return;
	}
	for (int r = 0; r < GRID_ROWS; r++)
		for (int c = 0; c < GRID_COLS; c++) {
			int i = (top_row + r) * GRID_COLS + c;
			if (i < view_count)
				render_card(i, GRID_X + c * (CARD_W + CARD_GAP_X), GRID_Y + r * (CARD_H + CARD_GAP_Y));
		}
	int rows = (view_count + GRID_COLS - 1) / GRID_COLS;
	if (rows > GRID_ROWS) { // how far down the list is
		int h = GRID_ROWS * CARD_H + (GRID_ROWS - 1) * CARD_GAP_Y;
		int bar = h * GRID_ROWS / rows;
		if (bar < 24)
			bar = 24;
		gfx_panel(926, GRID_Y, 4, h, 2, RGB(255, 255, 255), 26);
		gfx_panel(926, GRID_Y + (h - bar) * top_row / (rows - GRID_ROWS), 4, bar, 2, COLOR_ACCENT, 190);
	}
}

static void render_rail(void) {
	gfx_panel(RAIL_X, RAIL_Y, RAIL_W, RAIL_H, RAIL_W / 2, RGB(255, 255, 255), 12);
	const CatFont *f = chosen();
	int now = f && sort_by == SORT_NAME ? letter_of(f) : -1; // where the chosen card is
	for (int i = 0; i < RAIL_COUNT; i++) {
		int y = RAIL_Y + (int)(i * RAIL_STEP);
		bool on = focus == FOCUS_RAIL && rail_sel == i && !keyboard && !dropdown;
		if (on)
			gfx_panel(RAIL_X + 1, y, RAIL_W - 2, (int)RAIL_STEP + 1, 6, COLOR_ACCENT, 150);
		char label[4];
		if (i == 0)
			snprintf(label, sizeof(label), "0-9");
		else
			snprintf(label, sizeof(label), "%c", 'A' + i - 1);
		float size = i == 0 ? 9.5f : 11.5f;
		uint32_t color = on ? COLOR_TEXT : i == now && focus != FOCUS_RAIL ? COLOR_ACCENT : letter_has[i] ? COLOR_TEXT : COLOR_DIM;
		gfx_text(RAIL_X + (RAIL_W - gfx_text_width(size, label)) / 2, y + (int)(RAIL_STEP - size) / 2 - 1, size, color,
		         letter_has[i] || on ? 255 : 70, label);
	}
}

static void render_family(void) {
	const CatFont *f = chosen();
	if (!f)
		return;
	GFontInfo info;
	gfonts_info(f, &info);
	// the left: the family in its own letters
	gfx_panel(PAGE_X, PAGE_Y, PAGE_W, PAGE_H, 20, COLOR_PANEL, PANEL_ALPHA);
	int font = preview_handle(&info);
	int x = PAGE_X + 22, w = PAGE_W - 44;
	if (font >= 0) {
		gfx_font_preview(font);
		text_fit(x, PAGE_Y + 16, 44.0f, COLOR_TEXT, w, f->family);
		int y = gfx_text_wrap(x, PAGE_Y + 86, w, 24.0f, 32, COLOR_TEXT,
		                      sample_kind == SAMPLE_OWN ? own_text : SENTENCE);
		y += 10;
		text_fit(x, y, 22.0f, COLOR_DIM, w, ALPHABET_UPPER);
		text_fit(x, y + 34, 22.0f, COLOR_DIM, w, ALPHABET_LOWER);
		text_fit(x, y + 68, 22.0f, COLOR_DIM, w, NUMBERS);
		gfx_font(FONT_TEXT);
	} else {
		text_fit(x, PAGE_Y + 22, 34.0f, COLOR_TEXT, w, f->family);
		gfx_text_wrap(x, PAGE_Y + 80, w, 15.0f, 20, info.state == PREVIEW_FAILED ? COLOR_WARN : COLOR_DIM,
		              preview_note(&info, false));
	}
	// back to the cards
	gfx_panel(BACK_X, BACK_Y, BACK_W, BACK_H, BACK_H / 2, RGB(255, 255, 255), 22);
	const char *back = "Back to all fonts";
	gfx_text(BACK_X + (BACK_W - gfx_text_width(15.0f, back)) / 2, BACK_Y + 9, 15.0f, COLOR_TEXT, 255, back);
	// the right: what it is, and its button
	gfx_panel(INFO_X, PAGE_Y, INFO_W, PAGE_H, 20, COLOR_PANEL, PANEL_ALPHA);
	int ix = INFO_X + 18, iw = INFO_W - 36, y = PAGE_Y + 14;
	if (job) {
		const char *heading = job_running ? "Working..." : job_ok ? "Done" : "Something went wrong";
		gfx_text(ix, y, 16.0f, job_running ? COLOR_ACCENT : job_ok ? COLOR_GOOD : COLOR_BAD, 255, heading);
		y += 30;
		for (int i = 0; i < log_count && y < PAGE_Y + PAGE_H - 24; i++)
			y = gfx_text_wrap(ix, y, iw, 13.5f, 18, log_color[i], log_text[i]) + 5;
		return;
	}
	y = gfx_text_wrap(ix, y, iw, 18.0f, 23, COLOR_TEXT, f->family);
	if (f->designer[0]) {
		char by[CAT_DESIGNER_MAX + 8];
		snprintf(by, sizeof(by), "by %s", f->designer);
		y = gfx_text_wrap(ix, y + 2, iw, 13.0f, 17, COLOR_DIM, by);
	}
	y += 10;
	static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
	                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	char value[96];
	struct {
		const char *label;
		char text[96];
	} rows[5];
	int n = 0;
	rows[n].label = "Category";
	snprintf(rows[n++].text, sizeof(rows[0].text), "%s", CAT_KIND_NAMES[f->kind]);
	rows[n].label = "Styles";
	snprintf(rows[n++].text, sizeof(rows[0].text), "%d", f->styles);
	rows[n].label = "Popularity";
	snprintf(rows[n++].text, sizeof(rows[0].text), f->popularity ? "#%d" : "-", f->popularity);
	rows[n].label = "Added";
	unsigned month = f->added / 100 % 100;
	if (month >= 1 && month <= 12)
		snprintf(rows[n++].text, sizeof(rows[0].text), "%u %s %u", f->added % 100, MONTHS[month - 1], f->added / 10000);
	rows[n].label = "File";
	snprintf(rows[n++].text, sizeof(rows[0].text), "%s", info.file);
	for (int i = 0; i < n; i++) {
		gfx_text(ix, y, 13.0f, COLOR_DIM, 255, rows[i].label);
		snprintf(value, sizeof(value), "%s", rows[i].text);
		fit(value, 13.0f, iw - 84);
		gfx_text(ix + 84, y, 13.0f, COLOR_TEXT, 255, value);
		y += 19;
	}
	// the languages it has letters for
	char langs[256] = "";
	for (int i = 0; i < CAT_LANGS; i++)
		if (f->langs & (1u << i))
			snprintf(langs + strlen(langs), sizeof(langs) - strlen(langs), "%s%s", langs[0] ? ", " : "",
			         CAT_LANG_NAMES[i]);
	if (langs[0]) {
		gfx_text(ix, y, 13.0f, COLOR_DIM, 255, "Letters");
		y = gfx_text_wrap(ix + 84, y, iw - 84, 13.0f, 17, COLOR_TEXT, langs) + 2;
	}
	// where Engram can use it, once its size is known
	y += 6;
	char where[192];
	uint32_t color = COLOR_DIM;
	// The home and lock screens' copy, trimmed to its Latin letters (fonttrim.h).
	int home = 0;
	if (info.installed) {
		char trim[160];
		snprintf(trim, sizeof(trim), FONT_TRIM_DIR "/%s", info.file);
		SceIoStat st;
		if (sceIoGetstat(trim, &st) >= 0)
			home = (int)st.st_size;
	}
	if (info.size) {
		char size[16], hsize[16];
		size_text(info.size, size, sizeof(size));
		int h = home ? home : info.size;
		size_text(h, hsize, sizeof(hsize));
		if (info.size <= GFONT_LIVE_AREA_MAX)
			snprintf(where, sizeof(where), "%s: for the home and lock screens, apps and the keyboard", size),
			    color = COLOR_GOOD;
		else if (!info.installed)
			snprintf(where, sizeof(where), "%s: trimmed to its Latin letters for the home and lock screens as it "
			         "downloads, whole for apps and the keyboard", size),
			    color = COLOR_GOOD;
		else if (home && h <= GFONT_LIVE_AREA_MAX)
			snprintf(where, sizeof(where), "%s, %s trimmed: for the home and lock screens (Latin letters), apps and "
			         "the keyboard", size, hsize),
			    color = COLOR_GOOD;
		else if (h <= GFONT_SHELL_MAX)
			snprintf(where, sizeof(where), "%s%s%s%s: one big home screen font at a time, apps and the keyboard",
			         size, home ? ", " : "", home ? hsize : "", home ? " trimmed" : ""),
			    color = COLOR_GOOD;
		else
			snprintf(where, sizeof(where), "%s: for apps and the keyboard (the home and lock screens take up to 512 KB)",
			         size),
			    color = COLOR_WARN;
	} else if (catalog_is_big(f)) {
		snprintf(where, sizeof(where), "Several MB: whole for apps and the keyboard, its Latin letters for the home and "
		         "lock screens");
		color = COLOR_GOOD;
	} else {
		snprintf(where, sizeof(where), "Its size shows with its preview.");
	}
	if (y < PAGE_Y + PAGE_H - 110)
		gfx_text_wrap(ix, y, iw, 12.5f, 16, color, where);
	// the button
	char label[48];
	if (info.installed) {
		gfx_panel(GET_X, GET_Y, GET_W, GET_H, 14, remove_armed ? COLOR_WARN : COLOR_GOOD, remove_armed ? 90 : 60);
		snprintf(label, sizeof(label), "%s", remove_armed ? "Again to delete it" : "On your Vita: delete");
	} else {
		gfx_panel(GET_X, GET_Y, GET_W, GET_H, 14, COLOR_ACCENT, 110);
		snprintf(label, sizeof(label), "Download to Engram");
	}
	gfx_text(GET_X + (GET_W - gfx_text_width(16.0f, label)) / 2, GET_Y + 10, 16.0f, COLOR_TEXT, 255, label);
}

static void render_dropdown(void) {
	int count = option_count(chip), rows, x, y, w = DD_W;
	dropdown_rect(&x, &y, &rows);
	gfx_panel(x, y, w, rows * DD_ROW_H + 12, 14, COLOR_FIELD, 245);
	int now = option_now(chip);
	for (int k = 0; k < rows; k++) {
		int i = dd_top + k, ry = y + 6 + k * DD_ROW_H;
		if (i == dd_sel)
			gfx_panel(x + 6, ry, w - 12, DD_ROW_H - 2, 9, COLOR_ACCENT, 84);
		if (i == now)
			gfx_dot(x + 22, ry + DD_ROW_H / 2 - 1, 4, COLOR_GOOD, 255);
		gfx_text(x + 36, ry + 5, 15.0f, i == dd_sel ? COLOR_TEXT : COLOR_DIM, 255, option_name(chip, i));
	}
	if (count > DD_ROWS) {
		char more[24];
		snprintf(more, sizeof(more), "%d of %d", dd_sel + 1, count);
		gfx_text(x + w - 16 - gfx_text_width(12.0f, more), y + 6 + rows * DD_ROW_H - 22, 12.0f, COLOR_DIM, 255, more);
	}
}

static void key(int x, int y, int w, const char *label, bool on) {
	gfx_panel(x, y, w, KB_KEY_H, 9, on ? COLOR_ACCENT : RGB(255, 255, 255), on ? 120 : 22);
	gfx_text(x + (w - gfx_text_width(16.0f, label)) / 2, y + 7, 16.0f, COLOR_TEXT, 255, label);
}

static void render_keyboard(void) {
	int width = 10 * (KB_KEY_W + KB_GAP) - KB_GAP;
	gfx_panel(KB_X - 16, KB_Y - 44, width + 32, 5 * (KB_KEY_H + 6) + 52, 18, COLOR_FIELD, 240);
	if (kb_sample) { // what is being typed, as the sample
		char shown[64];
		snprintf(shown, sizeof(shown), "%s|", own_text);
		gfx_text(KB_X, KB_Y - 34, 16.0f, COLOR_TEXT, 255, shown);
	} else {
		gfx_text(KB_X, KB_Y - 32, 14.0f, COLOR_DIM, 255, "Search by name or designer");
	}
	for (int r = 0; r < 4; r++)
		for (int c = 0; c < 10; c++) {
			char label[2] = {KB_ROWS[r][c], '\0'};
			if (kb_shift && label[0] >= 'a' && label[0] <= 'z')
				label[0] = (char)(label[0] - 'a' + 'A');
			key(KB_X + c * (KB_KEY_W + KB_GAP), KB_Y + r * (KB_KEY_H + 6), KB_KEY_W, label, kb_row == r && kb_col == c);
		}
	for (int k = 0; k < KB_BOTTOM; k++) {
		int units = KB_BOTTOM_START[k + 1] - KB_BOTTOM_START[k];
		int x = KB_X + KB_BOTTOM_START[k] * (KB_KEY_W + KB_GAP), w = units * (KB_KEY_W + KB_GAP) - KB_GAP;
		key(x, KB_Y + 4 * (KB_KEY_H + 6), w, KB_BOTTOM_NAMES[k], (kb_row == 4 && kb_col == k) || (k == KEY_SHIFT && kb_shift));
	}
}

static void render_hints(void) {
	char hint[192];
	const CatFont *f = chosen();
	GFontInfo info;
	memset(&info, 0, sizeof(info));
	if (f)
		gfonts_info(f, &info);
	if (job_running)
		snprintf(hint, sizeof(hint), "One moment... Keep this app open.");
	else if (job)
		snprintf(hint, sizeof(hint), "%s: back", set.back_name);
	else if (keyboard)
		snprintf(hint, sizeof(hint), "%s: type    Square: delete    L: clear    R: Aa    Triangle: space    START: done",
		         set.enter_name);
	else if (dropdown)
		snprintf(hint, sizeof(hint), "Up / Down: choose    %s: pick    %s: close", set.enter_name, set.back_name);
	else if (family_page && info.installed && remove_armed)
		snprintf(hint, sizeof(hint), "Square again: delete %s    %s: back", info.file, set.back_name);
	else if (family_page && info.installed)
		snprintf(hint, sizeof(hint), "Square: delete it    Up / Down: next font    %s: back", set.back_name);
	else if (family_page)
		snprintf(hint, sizeof(hint), "%s: download    Up / Down: next font    %s: back", set.enter_name, set.back_name);
	else if (focus == FOCUS_SEARCH)
		snprintf(hint, sizeof(hint), "%s: type a search    Down: the filters    %s: the fonts", set.enter_name,
		         set.back_name);
	else if (focus == FOCUS_RAIL)
		snprintf(hint, sizeof(hint), "Up / Down: letter    L / R: next letter with fonts    Right: the fonts");
	else if (focus == FOCUS_CHIPS)
		snprintf(hint, sizeof(hint), "Left / Right: choose    %s: change it    Down: the fonts", set.enter_name);
	else
		snprintf(hint, sizeof(hint), "%s: open    Square: %s    Triangle: search    Left: A-Z    %s: back",
		         set.enter_name, info.installed ? "delete" : "download", set.back_name);
	fit(hint, 15.0f, 660);
	gfx_text(32 + 24, 477, 15.0f, remove_armed && !job ? COLOR_WARN : COLOR_DIM, 255, hint);
	int have = gfonts_folder_count();
	char folder[48];
	if (have > GFONT_LIST_MAX)
		snprintf(folder, sizeof(folder), "%d fonts: Engram lists %d", have, GFONT_LIST_MAX);
	else
		snprintf(folder, sizeof(folder), "%d in Engram's fonts", have);
	gfx_text(32 + 896 - 24 - gfx_text_width(14.0f, folder), 478, 14.0f, have > GFONT_LIST_MAX ? COLOR_WARN : COLOR_DIM,
	         255, folder);
}

void fb_render(bool chrome_kept) {
	if (chrome_kept) {
		gfx_restore();
	} else {
		gfx_begin();
		gfx_font(FONT_TITLE);
		gfx_text_shadow(40, 20, 30.0f, COLOR_TEXT, "Download fonts");
		gfx_font(FONT_TEXT);
		gfx_panel(32, 464, 896, 46, 14, COLOR_PANEL, PANEL_ALPHA);
		gfx_save();
	}
	render_header();
	if (family_page) {
		render_family();
	} else {
		render_chips();
		render_rail();
		render_grid();
		if (dropdown)
			render_dropdown();
	}
	if (keyboard)
		render_keyboard();
	render_hints();
	gfx_end();
}
