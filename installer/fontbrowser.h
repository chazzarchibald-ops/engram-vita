// The Download fonts page: every family on Google Fonts, as its website shows
// them, rebuilt in the installer's own look. A search box, chips to sort and
// filter by kind and language, and a card for each family with a sample in
// its own letters; a family's own page has more of it, what it is, and the
// button that downloads it into Engram's fonts folder. Search types on an
// on-screen keyboard. All of it works with the buttons and by touch: a tap
// acts on what is under it, and a swipe scrolls the cards or a list.
#ifndef FONTBROWSER_H
#define FONTBROWSER_H

#include <stdbool.h>

typedef struct {
	unsigned enter, back; // the Vita's own enter and back buttons
	const char *enter_name, *back_name;
	const char *version_text;
	// Draws the page now and shows it over a frame of the liquid: for what a
	// download says while the app waits for it.
	void (*present)(void);
} FbSetup;

void fb_setup(const FbSetup *setup);
// Starts the threads that ask Google for the list and the previews. Once.
void fb_start(void);
// Coming to the page: the list is asked for again if it hasn't been this time.
void fb_open(void);
// Each frame, where nothing is drawing. True if the page should be drawn again.
bool fb_tick(void);
// The buttons pressed, and what tap.h saw of the touch screen. idle: nothing
// is being drawn, so they can be acted on (until then they wait). False
// when they leave the page. *waited is set when a download or a delete ran,
// during which the main loop wasn't drawing.
bool fb_input(unsigned pressed, bool idle, bool *waited);
// Draws the page. chrome_kept: what gfx_save kept is this page's.
void fb_render(bool chrome_kept);
// For the main menu: how many families the list has, and how many of a kind.
int fb_family_count(void);
int fb_kind_count(int kind);

#endif
