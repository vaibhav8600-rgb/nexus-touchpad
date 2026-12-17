/*
 * The shortcut pad: pages of up to 12 buttons (3 x 4), each a label, an
 * icon, a colour and what it sends. shortcuts.c holds the pages it starts
 * with; the web editor (Anastasia UI, over USB) and holding a button on the
 * glass change them, and they are kept in settings (deck.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "icons.h"

#define DECK_PAGES 4
/* Icons of the user's own, uploaded by the web editor into a flash area of
 * their own (deck.c: icons_partition, which firmware updates never write):
 * a button's icon is DECK_USER_ICON + k. Each is a shape (4-bit alpha) and,
 * if it was sent with its colours, an RGB565 picture under it; without,
 * it is drawn white like the built-in ones. Numbered well above the
 * built-in ones, so those can grow without the two meeting. */
#define DECK_USER_ICON 192
#define DECK_USER_ICONS 24
#define DECK_ICON_BYTES (ICON_SIZE * ICON_SIZE / 2) /* 4-bit alpha, two pixels a byte */
#define DECK_ICON_OK(i)                                                                        \
    ((i) < ICON_COUNT || ((i) >= DECK_USER_ICON && (i) < DECK_USER_ICON + DECK_USER_ICONS))
#define DECK_KEYS 12 /* per page */
#define DECK_LABEL 12 /* 11 characters and the NUL: ~11 fit on a button */
#define DECK_RUN 45 /* 44 characters and the NUL: it was 48, its last 3 bytes the size and title */

/* As a NEXUS dongle peripheral a key goes to the dongle as a press on a
 * "lane": input key code NEXUS_LANE_CODE + lane, its value the HID usage
 * ((page << 16) | id), 0 to release. A modifier and its key each take a lane;
 * the dongle's nexus,input-processor-keys (src/ip_keys.c) presses them, so
 * any key works without the dongle knowing the pad's buttons. */
#define NEXUS_LANE_CODE 0x2b0
#define NEXUS_LANES 8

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

/* A button's icon size: Normal (the 40 px they are drawn at) is 0, so a
 * button saved before there were sizes is Normal. */
enum deck_icon_size { DECK_ICON_NORMAL, DECK_ICON_SMALL, DECK_ICON_LARGE, DECK_ICON_SIZES };
#define DECK_ICON_PX(z) ((z) == DECK_ICON_SMALL ? 32 : (z) == DECK_ICON_LARGE ? 52 : ICON_SIZE)

/* The fields shortcuts.c fills come first, in its order; the size and the
 * title's colour last, so its { label, icon, colour, key, run } lists leave
 * them 0 (Normal, white). They took the end of what was run[48], the NUL
 * padding of any name up to 44 characters: a page saved before them loads
 * as it was, Normal and white. */
struct shortcut {
    char label[DECK_LABEL];
    uint8_t icon;      /* ICON_* from icons.h, or a user icon */
    uint16_t color;    /* RGB565, K_* above */
    uint32_t key;      /* a ZMK key with modifiers, as in a keymap: LC(C), C_PP, F5 */
    char run[DECK_RUN]; /* or: typed into Windows' Run box (Win+R) and entered */
    uint8_t icon_size;    /* enum deck_icon_size */
    uint16_t label_color; /* the title, RGB565; 0: white */
};

/* Still 68 bytes: saved pages keep their size. */
_Static_assert(sizeof(struct shortcut) == 68, "a saved button keeps its size");

struct deck_page {
    char name[DECK_LABEL];
    uint8_t n;
    struct shortcut keys[DECK_KEYS];
};

/* The pages as they are now (deck.c), and as shortcuts.c starts them. */
extern struct deck_page deck_pages[DECK_PAGES];
#define deck_page_count DECK_PAGES

struct deck_default {
    const char *name;
    const struct shortcut *keys;
    uint8_t n;
};
extern const struct deck_default deck_defaults[DECK_PAGES];

/* Send a button's keys, on the pad's own thread: returns at once. */
void deck_send(const struct shortcut *s);

/* Save page p (after changing deck_pages[p] on the UI queue). */
void deck_save(int p);
/* Icon i's bitmap: built in (icons_aa.h, kept once, in ui.c) or the user's;
 * blank for an empty user slot or an unknown number. */
const uint8_t *deck_icon(int i);
/* User icon slot k's bitmap, or NULL when the slot is empty (deck.c). */
const uint8_t *deck_user_icon(int k);
/* Icon i's colours (ICON_SIZE x ICON_SIZE RGB565), or NULL: drawn white. */
const uint16_t *deck_icon_rgb(int i);
/* On the UI queue, after ui_deck_changed(): take the editor's upload in.
 * True if the pages changed; false for an icon only (just redraw). */
bool deck_take_staged(void);

/* The editor's links: USB serial (deck.c) or Bluetooth (editor_ble.c). A
 * line from either goes in the same queue; its answer goes back on its own
 * link. Bluetooth answers nothing but "A <code>" until unlocked. */
enum deck_link { LINK_USB, LINK_BLE };
void deck_line_in(const char *line, enum deck_link from);

#ifdef CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE
void editor_ble_putc(char c);
void editor_ble_flush(void);
bool editor_ble_unlocked(void);
/* "A <code>": NULL when it unlocks, else why not (too many tries closes it). */
const char *editor_ble_unlock(const char *line);
#else
static inline void editor_ble_putc(char c) { (void)c; }
static inline void editor_ble_flush(void) {}
static inline bool editor_ble_unlocked(void) { return false; }
static inline const char *editor_ble_unlock(const char *line) { (void)line; return "no Bluetooth"; }
#endif

/* --- the text form the web editor speaks (deck_text.c, no Zephyr) --------- */

/* Characters a run name may hold: what keys.c's char_key() can type. */
#define DECK_RUN_CHARS                                                                         \
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .-_/?:\\=&"

void deck_from_default(struct deck_page *pg, const struct deck_default *d);
/* NULL if pg is whole and every button can be sent, else why not. */
const char *deck_page_check(const struct deck_page *pg);
/* One line of the editor's upload into pages: "P <page> <n> <name>" or
 * "K <page> <i> <icon> <size> <colour hex> <title colour hex> <key hex>
 * <label>\t<run>" (protocol 2). NULL or why not. */
const char *deck_parse(char *line, struct deck_page *pages);
/* "U <slot> <row> <40 hex digits>": one 40-pixel row of a user icon, two
 * pixels a byte, high nibble first. NULL or why not. */
const char *deck_parse_icon_row(char *line, int *slot, int *row, uint8_t *bits);
/* "C <slot> <row> <half> <80 hex digits>": half a row of its colours, 20
 * RGB565 pixels of 4 hex digits each. NULL or why not. */
const char *deck_parse_icon_rgb(char *line, int *slot, int *row, int *half, uint16_t *px);
/* A key's line as deck_parse reads it, without the newline. */
int deck_format_key(char *buf, size_t size, int p, int i, const struct shortcut *s);
