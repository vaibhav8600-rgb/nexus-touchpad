/*
 * The shortcut pad: pages of up to 12 buttons (3 x 4), each a label, an
 * icon, a colour and what it sends. The pages themselves are in
 * shortcuts.c, the file to edit.
 */
#pragma once

#include <stdint.h>

#include "icons.h"

#define DECK_KEYS 12 /* per page */

/* As a NEXUS dongle peripheral a key goes to the dongle as this input key
 * code, its place in deck_pages from 0x2c0 (0x2c0-0x2ef for 4 pages); the
 * dongle binds each code to the same key in dts/nexus_touchpad/dongle.dtsi,
 * which tools/gen_deck_dtsi.py writes from shortcuts.c. */
#define DECK_CODE_BASE 0x2c0
#define DECK_CODE(page, i) (DECK_CODE_BASE + (page) * DECK_KEYS + (i))

/* Key colours, Apple's system colours (dark mode), RGB565. */
#define DECK_RGB(r, g, b) ((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define K_BLUE DECK_RGB(10, 132, 255)
#define K_INDIGO DECK_RGB(94, 92, 230)
#define K_PURPLE DECK_RGB(191, 90, 242)
#define K_PINK DECK_RGB(255, 55, 95)
#define K_RED DECK_RGB(255, 69, 58)
#define K_ORANGE DECK_RGB(255, 149, 0)
#define K_YELLOW DECK_RGB(214, 170, 0) /* darkened: white has to read on it */
#define K_GREEN DECK_RGB(40, 180, 80)
#define K_MINT DECK_RGB(0, 175, 160)
#define K_TEAL DECK_RGB(40, 160, 190)
#define K_BROWN DECK_RGB(172, 142, 104)
#define K_GRAY DECK_RGB(88, 88, 92)

struct shortcut {
    const char *label; /* short: ~11 characters fit */
    uint8_t icon;      /* ICON_* from icons.h */
    uint16_t color;    /* K_* above */
    uint32_t key;      /* a ZMK key with modifiers, as in a keymap: LC(C), C_PP, F5 */
    const char *run;   /* or: typed into Windows' Run box (Win+R) and entered */
};

struct deck_page {
    const char *name;
    const struct shortcut *keys;
    uint8_t n;
};

extern const struct deck_page deck_pages[];
extern const uint8_t deck_page_count;

/* Send a button's keys, on the pad's own thread: returns at once. */
void deck_send(const struct shortcut *s);
