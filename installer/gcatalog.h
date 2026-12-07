// Every font family on Google Fonts, for the installer's Download fonts page:
// the list the fonts.google.com website itself loads (its "metadata/fonts"),
// with each family's kind, how popular and how new it is, who made it, the
// languages it has letters for and its styles.
//
// A thread of its own asks Google for the list once each time the app runs,
// and keeps what it needs of it in ux0:data/engram_installer/gfonts.tsv, so it
// shows at once the next time, and with no network.
#ifndef GCATALOG_H
#define GCATALOG_H

#include <stdbool.h>
#include <stdint.h>

#define CAT_FAMILY_MAX 40
#define CAT_DESIGNER_MAX 64

enum { CAT_SANS, CAT_SERIF, CAT_DISPLAY, CAT_HANDWRITING, CAT_MONO, CAT_KINDS };
extern const char *const CAT_KIND_NAMES[CAT_KINDS];

// The languages a family can be filtered by: its subsets on Google Fonts.
#define CAT_LANGS 16
extern const char *const CAT_LANG_NAMES[CAT_LANGS];
#define CAT_LANG_BIG_MASK 0x3E0u // Japanese, Korean and Chinese: fonts of several MB

typedef struct {
	char family[CAT_FAMILY_MAX];     // its name on Google Fonts
	char designer[CAT_DESIGNER_MAX]; // in Latin-1, as the app's text is drawn
	uint8_t kind;                    // CAT_*
	uint8_t styles;                  // how many weights and italics it comes in
	uint16_t weight;                 // the style downloaded: 400, or the nearest it has
	bool italic;                     // that style is an italic (the family has no upright one)
	uint16_t popularity, trending;   // 1 is the most
	uint32_t added;                  // yyyymmdd
	uint32_t size;                   // of all its styles together, in bytes, as Google lists it
	uint32_t langs;                  // a bit for each of CAT_LANG_NAMES
} CatFont;

typedef enum { CATALOG_EMPTY, CATALOG_ASKING, CATALOG_FRESH, CATALOG_FAILED } CatalogState;

typedef struct {
	CatalogState state;
	int got, total; // while asking: how much of the list has arrived (total 0 when Google didn't say)
	char why[128];  // when it failed
} CatalogInfo;

// Reads the list kept from before, and starts the thread. Once.
bool catalog_start(void);
// Asks Google for the list, if it hasn't this time the app has run (or it
// failed). Returns at once.
void catalog_ask(void);
void catalog_info(CatalogInfo *out);
// A number that changes whenever the list or its state does.
int catalog_generation(void);

// The list. A new one from Google only takes the place of this one when
// catalog_adopt is called, so it never changes while it is being drawn: call
// that where nothing is drawing (it returns true if the list changed).
bool catalog_adopt(void);
int catalog_count(void);
const CatFont *catalog_font(int index);

// What a family's file is called in Engram's fonts folder: Family-Regular.ttf,
// Family-Bold.ttf and so on, with the spaces taken out.
void catalog_file_name(const CatFont *f, char *out, int size);
// Whether a family is one of the Japanese, Korean or Chinese ones, too big to preview.
bool catalog_is_big(const CatFont *f);

#endif
