/*
 * Screen layout, shared by the drawing (ui.c) and the touch zones
 * (trackpad.c) so they can't drift apart. Coordinates as the module is
 * held, cable at the bottom: x 0-319 left to right, y 0-479 top to bottom.
 * Touch reports these directly; the display is turned to match (madctl).
 *
 * Turned sideways (Settings: Orientation, cable on the left or the right)
 * the screen is 480 x 320: ui.c turns the display and lays each page out
 * anew, trackpad.c turns the touch coordinates, and everything here is in
 * the screen's own x, y, so the zones below follow by themselves.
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
 * pad: pages of 12 buttons that send keys, and last the game pad. Swipe it
 * up to come back.
 *
 * Palm guard: the bottom UI_PALM_H px of the trackpad face the keyboard, where
 * a thumb rests. A finger that lands there is ignored until it lifts.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* How the module is held, the Settings page's Orientation. */
enum ui_orient { ORIENT_PORTRAIT, ORIENT_LEFT, ORIENT_RIGHT, ORIENT_COUNT };
extern uint8_t nexus_orient; /* enum ui_orient; trackpad.c, saved by ui.c */

#define UI_PORTRAIT_W 320
#define UI_PORTRAIT_H 480
#define UI_LANDSCAPE (nexus_orient != ORIENT_PORTRAIT)
#define UI_W (UI_LANDSCAPE ? UI_PORTRAIT_H : UI_PORTRAIT_W)
#define UI_H (UI_LANDSCAPE ? UI_PORTRAIT_W : UI_PORTRAIT_H)
#define UI_STRIP_W 40 /* ~6 mm; on the left edge, or the right when left-handed */
#define UI_DECK_W 120 /* top left corner, where the shortcut pad pulls down from */
#define UI_PULL_X (UI_W - UI_DECK_W) /* top right corner: the control center, as wide */
#define UI_PULL_H 40
#define UI_PULL_OPEN 40 /* px pulled down to open it */
#define UI_PALM_H 40 /* ~6 mm along the bottom edge: palm guard */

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

/* A finger landing at (x, y) is a resting thumb or palm: on the bottom edge,
 * and only where it would point. The strip keeps its whole length. */
static inline bool ui_palm_at(int x, int y, bool strip_right) {
    return y >= UI_H - UI_PALM_H && ui_zone_at(x, y, strip_right) == ZONE_PAD;
}
