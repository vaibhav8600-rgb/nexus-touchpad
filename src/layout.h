/*
 * Screen layout, shared by the drawing (ui.c) and the touch zones
 * (trackpad.c) so they can't drift apart. Coordinates as the module is
 * held, cable at the bottom: x 0-319 left to right, y 0-479 top to bottom.
 * Touch reports these directly; the display is turned to match (madctl).
 *
 *   +--------------------------------+
 *   | NEXUS     SCROLL    BT1 [##] 87%|  status bar
 *   +---+----------------------------+
 *   | ^ |  .   .   .   .   .   .   . |
 *   |   |                            |
 *   | s |  .   .  touch area   .   . |
 *   | t |         (pointer)          |
 *   | r |  .   .   .   .   .   .   . |
 *   |   |                            |
 *   | v |  .   .   .   .   .   .   . |
 *   +---+----------------------------+
 *                cable
 */
#pragma once

#define UI_W 320
#define UI_H 480
#define UI_BAR_H 36   /* status bar; zones go by x only, so the bar acts like below it */
#define UI_STRIP_W 40 /* ~6 mm */
#define UI_STRIP_X 0  /* left edge */

enum ui_zone { ZONE_PAD, ZONE_STRIP };

static inline enum ui_zone ui_zone_at(int x) {
    return x >= UI_STRIP_X && x < UI_STRIP_X + UI_STRIP_W ? ZONE_STRIP : ZONE_PAD;
}
