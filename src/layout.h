/*
 * Screen layout, shared by the drawing (ui.c) and the touch zones
 * (trackpad.c) so they can't drift apart. Coordinates as the module is
 * held, cable at the bottom: x 0-319 left to right, y 0-479 top to bottom.
 * Touch reports these directly; the display is turned to match (madctl).
 *
 *   +--------------------------------+
 *   | ----      ( Scroll )      ---- |  pill only while scrolling; pull bars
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
 * Pull down from the top left corner (the other short bar) for the shortcut
 * pad: pages of 12 buttons that send keys. Swipe it up to come back.
 */
#pragma once

#include <stdbool.h>

#define UI_W 320
#define UI_H 480
#define UI_STRIP_W 40 /* ~6 mm; on the left edge, or the right when left-handed */
#define UI_PULL_X 200 /* top right corner, where the control center pulls down from */
#define UI_PULL_H 40
#define UI_PULL_OPEN 40 /* px pulled down to open it */
#define UI_DECK_W (UI_W - UI_PULL_X) /* top left corner: the shortcut pad, as wide */

/* PULL / PULL_DECK: the top right / left corner, the control center / the
 * shortcut pad pulls down from it. PANEL: the finger landed while the UI had
 * the glass (control center, settings, shortcut pad). */
enum ui_zone { ZONE_PAD, ZONE_STRIP, ZONE_PULL, ZONE_PANEL, ZONE_PULL_DECK };

/* The strip's left edge. */
static inline int ui_strip_x(bool right) {
    return right ? UI_W - UI_STRIP_W : 0;
}

static inline enum ui_zone ui_zone_at(int x, int y, bool strip_right) {
    int sx = ui_strip_x(strip_right);

    /* The corners win over the strip's top end, whichever side it's on. */
    if (y < UI_PULL_H && x >= UI_PULL_X) {
        return ZONE_PULL;
    }
    if (y < UI_PULL_H && x < UI_DECK_W) {
        return ZONE_PULL_DECK;
    }
    return x >= sx && x < sx + UI_STRIP_W ? ZONE_STRIP : ZONE_PAD;
}
