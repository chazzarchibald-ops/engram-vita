// Fonts from Google Fonts: previews of the families on show, and downloading
// one into Engram's fonts folder.
//
// A family's file is asked for as Google's own pages ask for it: the
// stylesheet at fonts.googleapis.com/css2?family=<name> names its file on
// fonts.gstatic.com, which is a TrueType file to a browser it doesn't know
// (this app). Only that host's .ttf files are fetched, over a checked
// connection (net.h), and a file is only kept if it starts as a font does.
//
// A thread of its own fetches the previews of the families wanted (those on
// screen), several to a stylesheet, into ux0:data/engram_installer/fonts, so
// the screen never waits for the network. Downloading one then copies that file.
#ifndef GFONTS_H
#define GFONTS_H

#include <stdbool.h>

#include "gcatalog.h"
#include "update.h"

#define GFONT_DIR "ur0:data/engram/fonts" // Engram's fonts folder
#define GFONT_LIST_MAX 40                 // the fonts Engram's Font settings list, at most
#define GFONT_SHELL_MAX (512 * 1024)      // the biggest font a home screen place takes (one at a time past 64 KB)
#define GFONT_LIVE_AREA_MAX (64 * 1024)  // the biggest home screen font kept in memory; bigger, one at a time
#define PREVIEW_MAX (2 * 1024 * 1024)     // the biggest file fetched for a preview
#define GFONT_WANT_MAX 8

typedef enum {
	PREVIEW_NONE,     // not asked for yet
	PREVIEW_FETCHING, // on its way
	PREVIEW_READY,    // path is the file to show it from
	PREVIEW_TOO_BIG,  // over PREVIEW_MAX, or a Japanese, Korean or Chinese one: no preview
	PREVIEW_FAILED,   // why says why
} PreviewState;

typedef struct {
	PreviewState state;
	int size;       // its file's, in bytes, once known (0 before)
	char path[128]; // the file to preview it from
	char file[64];  // its name in Engram's fonts folder
	char why[128];
	bool installed; // it is in Engram's fonts folder
} GFontInfo;

// Starts the thread. Once.
bool gfonts_start(void);
// The families on screen, the most wanted first: their previews are fetched
// if they aren't here yet. Returns at once.
void gfonts_want(const CatFont *const *families, int count);
void gfonts_info(const CatFont *f, GFontInfo *out);
// A number that changes whenever any of that does.
int gfonts_generation(void);
// The fonts in Engram's fonts folder, read again by gfonts_recount.
int gfonts_folder_count(void);
bool gfonts_in_folder(const char *file);
void gfonts_recount(void);

// Puts the family's font in Engram's fonts folder, saying how it goes. Waits
// for the network: for the main thread, over a screen that say redraws.
bool gfonts_install(const CatFont *f, UpdateSay say);
// Takes it out of the folder.
bool gfonts_remove(const CatFont *f, UpdateSay say);

#endif
