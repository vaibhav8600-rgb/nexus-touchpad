/*
 * Screen layout, shared by the drawing (ui.c) and the touch zones
 * (trackpad.c) so they can't drift apart. Coordinates as the module is
 * held, cable at the bottom: x 0-319 left to right, y 0-479 top to bottom.
 * Touch reports these directly; the display is turned to match (madctl).
 *
 *   +--------------------------------+
 *   | NEXUS     ( Scroll )  BT1 87% []|  status row, over the touch area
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
 * Pull a finger down from the top right corner (the connection and battery
 * readout, as on an iPhone) to open the control center; swipe it up or tap
 * an empty spot to close it.
 */
#pragma once

#define UI_W 320
#define UI_H 480
#define UI_TOP_H 40   /* status row: drawn only; touches there still point */
#define UI_STRIP_W 40 /* ~6 mm */
#define UI_STRIP_X 0  /* left edge */
#define UI_PULL_X 200 /* top right corner, where the control center pulls down from */
#define UI_PULL_H 40
#define UI_PULL_OPEN 40 /* px pulled down to open it */

/* PANEL: the finger landed while the control center was open. */
enum ui_zone { ZONE_PAD, ZONE_STRIP, ZONE_PULL, ZONE_PANEL };

static inline enum ui_zone ui_zone_at(int x, int y) {
    if (x >= UI_PULL_X && y < UI_PULL_H) {
        return ZONE_PULL;
    }
    return x >= UI_STRIP_X && x < UI_STRIP_X + UI_STRIP_W ? ZONE_STRIP : ZONE_PAD;
}
