/*
 * Screen layout, shared by the drawing (ui.c) and the touch zones
 * (trackpad.c) so they can't drift apart. Coordinates as the module is
 * held, cable at the bottom: x 0-319 left to right, y 0-479 top to bottom.
 * Touch reports these directly; the display is turned to match (madctl).
 *
 *   +--------------------------------+
 *   |           ( Scroll )      ---- |  pill only while scrolling; pull bar
 *   +--+-----------------------------+
 *   |^ |                             |
 *   |  |                             |
 *   |s |          VAIBHAV            |
 *   |t |            TECH             |
 *   |r |                             |
 *   |  |                             |
 *   |v |                             |
 *   +--+-----------------------------+
 *                cable
 *
 * Pull a finger down from the top right corner (the short bar) to open the
 * control center, which holds the connection, battery and brightness;
 * swipe it up or tap an empty spot to close it.
 *
 * Swipe in from the top of the edge away from the strip (right under the
 * corner, or top left when left-handed; an upright bar marks it) for the
 * shortcut pad: pages of 12 buttons that send keys.
 */
#pragma once

#include <stdbool.h>

#define UI_W 320
#define UI_H 480
#define UI_STRIP_W 40 /* ~6 mm; on the left edge, or the right when left-handed */
#define UI_PULL_X 200 /* top right corner, where the control center pulls down from */
#define UI_PULL_H 40
#define UI_PULL_OPEN 40 /* px pulled down to open it */
/* Where the shortcut pad swipes in from: the top of the edge away from the
 * strip, below the corner. As wide as the strip (~6 mm), so a thumb finds
 * it; below it the edge points as usual. */
#define UI_EDGE_W 40
#define UI_EDGE_Y UI_PULL_H
#define UI_EDGE_H 140
#define UI_EDGE_OPEN 36 /* px swiped in to open it */

/* PANEL: the finger landed while the UI had the glass (control center,
 * settings, shortcut pad). EDGE: where the shortcut pad swipes in from. */
enum ui_zone { ZONE_PAD, ZONE_STRIP, ZONE_PULL, ZONE_PANEL, ZONE_EDGE };

/* The strip's left edge. */
static inline int ui_strip_x(bool right) {
    return right ? UI_W - UI_STRIP_W : 0;
}

static inline enum ui_zone ui_zone_at(int x, int y, bool strip_right) {
    int sx = ui_strip_x(strip_right);

    if (x >= UI_PULL_X && y < UI_PULL_H) {
        return ZONE_PULL; /* wins over a right-hand strip's top corner */
    }
    if (x >= sx && x < sx + UI_STRIP_W) {
        return ZONE_STRIP;
    }
    if (y >= UI_EDGE_Y && y < UI_EDGE_Y + UI_EDGE_H &&
        (strip_right ? x < UI_EDGE_W : x >= UI_W - UI_EDGE_W)) {
        return ZONE_EDGE;
    }
    return ZONE_PAD;
}
