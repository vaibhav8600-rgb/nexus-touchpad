/*
 * Screen layout, shared by the drawing (ui.c) and the touch zones
 * (trackpad.c) so they can't drift apart. Coordinates as the module is
 * held, cable at the top: x 0-319 left to right, y 0-479 top to bottom.
 * Touch reports these directly; the display is turned to match (madctl).
 *
 *   +------------------------+-----+
 *   |                        |  ^  |
 *   |      touch area        |     |
 *   |      (pointer)         |strip|
 *   |                        |     |
 *   |                        |  v  |
 *   +--------+-------+-------+-----+
 *   |  left  |  mid  |    right    |
 *   +--------+-------+-------------+
 */
#pragma once

#include "gestures.h"

#define UI_W 320
#define UI_H 480
#define UI_BTN_H 72 /* ~11 mm */
#define UI_BTN_Y (UI_H - UI_BTN_H)
#define UI_STRIP_W 56 /* ~8.5 mm */
#define UI_STRIP_X (UI_W - UI_STRIP_W)

enum ui_zone { ZONE_PAD, ZONE_STRIP, ZONE_LEFT, ZONE_MIDDLE, ZONE_RIGHT };

static inline enum ui_zone ui_zone_at(int x, int y) {
    if (y >= UI_BTN_Y) {
        return x < UI_W / 3 ? ZONE_LEFT : x < 2 * UI_W / 3 ? ZONE_MIDDLE : ZONE_RIGHT;
    }
    return x >= UI_STRIP_X ? ZONE_STRIP : ZONE_PAD;
}

/* GESTURE_BTN_* mask for a button zone, 0 otherwise. */
static inline uint8_t ui_zone_button(enum ui_zone z) {
    switch (z) {
    case ZONE_LEFT:
        return GESTURE_BTN_LEFT;
    case ZONE_MIDDLE:
        return GESTURE_BTN_MIDDLE;
    case ZONE_RIGHT:
        return GESTURE_BTN_RIGHT;
    default:
        return 0;
    }
}
