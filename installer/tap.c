#include "tap.h"

#include <psp2/touch.h>
#include <stdlib.h>
#include <string.h>

#define SLOP 14 // a touch that moves less than this is a tap

static struct {
	bool down, moved;
	int x0, y0, x, y;
} touch;
static bool tap_ready;
static int tap_x, tap_y;
static int swiped; // pixels, not yet taken

void tap_start(void) {
	sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
}

void tap_poll(void) {
	SceTouchData data;
	memset(&data, 0, sizeof(data));
	if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &data, 1) < 0)
		return;
	if (data.reportNum > 0) {
		int x = data.report[0].x / 2, y = data.report[0].y / 2; // the panel is 1920 x 1088
		if (!touch.down) {
			touch.down = true;
			touch.moved = false;
			touch.x0 = touch.x = x;
			touch.y0 = touch.y = y;
			return;
		}
		if (!touch.moved && (abs(x - touch.x0) > SLOP || abs(y - touch.y0) > SLOP)) {
			touch.moved = true;
			swiped += y - touch.y0; // a swipe from where it began
		} else if (touch.moved) {
			swiped += y - touch.y;
		}
		touch.x = x;
		touch.y = y;
	} else if (touch.down) {
		touch.down = false;
		if (!touch.moved) {
			tap_ready = true;
			tap_x = touch.x0;
			tap_y = touch.y0;
		}
	}
}

bool tap_take(int *x, int *y) {
	if (!tap_ready)
		return false;
	tap_ready = false;
	*x = tap_x;
	*y = tap_y;
	return true;
}

int tap_swipe(int step) {
	int steps = step > 0 ? swiped / step : 0;
	swiped -= steps * step;
	if (!touch.down)
		swiped = 0;
	return steps;
}

void tap_clear(void) {
	tap_ready = false;
	swiped = 0;
}
