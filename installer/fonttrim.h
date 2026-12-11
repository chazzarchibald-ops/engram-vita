// A font trimmed to the letters the home and lock screens show, for Engram's
// places (Live Area, lock screen, status bar, boot warning, quick menu).
//
// The full font stays for apps and the keyboard, which may need any alphabet;
// the trimmed copy goes in FONT_TRIM_DIR under the same name, and Engram's
// SceShell side reads that one when it's there. Letters it lacks come from
// the system font, as with any font that lacks a letter.
//
// Kept: Google Fonts' own "latin" range (Basic Latin, Latin-1, a few more
// letters and marks, general punctuation, the euro and trade mark signs).
// The kept glyphs (and any a kept glyph is built from) are renumbered in
// order; cmap is rebuilt with only the kept letters, kern (format 0) keeps
// the pairs of kept glyphs, post loses its glyph names (format 3), and tables
// besides the outlines, metrics, names and hinting are left out (the Vita's
// font library doesn't use them). TrueType outlines only: a CFF (.otf) font,
// or a collection, isn't trimmed. scratchpad fonttrim.py is the reference:
// both give the same bytes.
#ifndef FONTTRIM_H
#define FONTTRIM_H

#include <stdbool.h>

#define FONT_TRIM_DIR "ur0:data/engram/fonts/latin"
#define FONT_TRIM_MAX (16 * 1024 * 1024) // the biggest font read in to be trimmed

// The trimmed font, malloc'd, or NULL with why (a short reason) filled in.
unsigned char *font_trim(const unsigned char *font, int len, int *out_len, char *why, int why_len);

enum { TRIM_ERROR = -1, TRIM_WHOLE = 0, TRIM_DONE = 1 };
// FONT_TRIM_DIR/<file> from GFONT_DIR/<file>, unless it's there already and
// newer than the font. TRIM_DONE with the trimmed size in *trimmed; TRIM_WHOLE
// for a font that can't be trimmed or comes out no smaller (Engram uses the
// whole font), TRIM_ERROR when it couldn't be read or written; *why says why.
int font_trim_file(const char *file, int *trimmed, char *why, int why_len);
// Every font in GFONT_DIR without a trimmed copy, and trimmed copies whose
// font is gone. The count trimmed goes to *done.
void font_trim_all(int *done, int *failed);

#endif
