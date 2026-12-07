// The front touch screen, for every page of the installer. It is read every
// frame; what it saw waits until the page can act on it (nothing is being
// drawn): a tap, where the finger came down and lifted without moving, and
// how far a swipe has gone. Coordinates are the screen's, 960 x 544.
#ifndef TAP_H
#define TAP_H

#include <stdbool.h>

void tap_start(void);
// Every frame.
void tap_poll(void);
// A tap waiting, taken: true with where it was.
bool tap_take(int *x, int *y);
// How many whole steps of step pixels a swipe has gone since this was last
// asked: more than 0 for down, less for up. What is left over stays for next
// time while the finger is down, and is dropped when it lifts.
int tap_swipe(int step);
// Forgets what is waiting: for a page that has just opened.
void tap_clear(void);
// Whether r holds x, y.
static inline bool tap_in(int x, int y, int rx, int ry, int rw, int rh) {
	return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

#endif
