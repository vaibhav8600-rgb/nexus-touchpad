/*
 * The shortcut pad's pages as they are now: shortcuts.c's to start with,
 * then whatever the web editor or the on-glass picker made of them, kept in
 * settings as nexus_deck/<page>.
 *
 * The web editor (Anastasia UI's Touchpad view, Chrome or Edge) talks to the
 * touchpad over a USB serial port of its own, a line at a time, each
 * answered "ok" or "ERR <why>":
 *
 *     ?        the pages: "NEXUS-DECK 2 <pages> <keys> <icons>", then a
 *              "P <page> <n> <name>" and its "K ..." lines (deck_text.c),
 *              then "."
 *     I        the icons: "I <icon> <hex>" (40 x 40, 4-bit alpha), the
 *              built-in ones then the user's, then "."
 *     B        start an upload from the pages as they are
 *     P / K    lines of the upload
 *     S        check the upload; keep it and show it
 *     D        back to shortcuts.c's pages (the user's icons stay)
 *     U <slot> <row> <hex>           one row of a user icon's shape
 *     C <slot> <row> <half> <hex>    half a row of its colours (deck_text.c)
 *     W <slot>               keep the icon whose 40 rows came (in colour if
 *                            its 80 half rows did too), and show it
 *     X <slot>               delete a user icon
 *
 * "I" gives a colour icon's colours on a "J <icon> <hex>" line after its
 * "I" line: 1600 RGB565 pixels, 4 hex digits each. "Iu" gives only the
 * user's icons (an editor that has the built-in ones from before).
 *
 * The same lines come over Bluetooth (editor_ble.c), each answered on the
 * link it came on; there, nothing but "A <code>" until it is unlocked.
 *
 * The header's last two numbers are the first user icon's number and how
 * many slots there are.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/usb_device.h>

#include "deck.h"
#include "ui.h"
#include "usb_direct.h"

LOG_MODULE_REGISTER(deck, LOG_LEVEL_INF);

struct deck_page deck_pages[DECK_PAGES];

/*
 * The user's icons: a flash page each in icons_partition (the overlay puts it
 * at the top of the code partition, above anything the bootloader writes),
 * read in place: the flash is memory-mapped, so drawing costs no RAM. A page
 * holds a record; an erased page (no magic) is an empty slot.
 */
#define ICON_PAGE 4096
#define ICON_MAGIC 0x4349584EU /* "NXIC" */

struct icon_rec {
    uint32_t magic;
    uint8_t colour; /* rgb[] holds its colours */
    uint8_t pad[11];
    uint8_t alpha[DECK_ICON_BYTES];
    uint16_t rgb[ICON_SIZE * ICON_SIZE];
};

BUILD_ASSERT(sizeof(struct icon_rec) <= ICON_PAGE && sizeof(struct icon_rec) % 4 == 0,
             "an icon is a flash page, written in words");

#if defined(DECK_ICONS_IN_RAM) /* host tests: the partition as an array */
static uint8_t icons_ram[DECK_USER_ICONS * ICON_PAGE];

static const struct icon_rec *slot_rec(int k) {
    return (const struct icon_rec *)&icons_ram[k * ICON_PAGE];
}

static int slot_erase(int k) {
    memset(&icons_ram[k * ICON_PAGE], 0xFF, ICON_PAGE);
    return 0;
}

static int slot_write(int k, const struct icon_rec *r) {
    memcpy(&icons_ram[k * ICON_PAGE], r, sizeof(*r));
    return 0;
}
#else
#define ICONS_AT (DT_REG_ADDR(DT_CHOSEN(zephyr_flash)) + FIXED_PARTITION_OFFSET(icons_partition))
BUILD_ASSERT(FIXED_PARTITION_SIZE(icons_partition) >= DECK_USER_ICONS * ICON_PAGE,
             "icons_partition holds every slot");

static const struct icon_rec *slot_rec(int k) {
    return (const struct icon_rec *)(ICONS_AT + k * ICON_PAGE);
}

static int slot_erase(int k) {
    const struct flash_area *fa;
    int err = flash_area_open(FIXED_PARTITION_ID(icons_partition), &fa);

    if (!err) {
        err = flash_area_erase(fa, k * ICON_PAGE, ICON_PAGE);
        flash_area_close(fa);
    }
    return err;
}

static int slot_write(int k, const struct icon_rec *r) {
    const struct flash_area *fa;
    int err = slot_erase(k);

    if (!err) {
        err = flash_area_open(FIXED_PARTITION_ID(icons_partition), &fa);
    }
    if (!err) {
        err = flash_area_write(fa, k * ICON_PAGE, r, sizeof(*r));
        flash_area_close(fa);
    }
    return err;
}
#endif

static const struct icon_rec *slot_icon(int k) {
    const struct icon_rec *r = k >= 0 && k < DECK_USER_ICONS ? slot_rec(k) : NULL;

    return r && r->magic == ICON_MAGIC ? r : NULL;
}

const uint8_t *deck_user_icon(int k) {
    const struct icon_rec *r = slot_icon(k);

    return r ? r->alpha : NULL;
}

const uint16_t *deck_icon_rgb(int i) {
    const struct icon_rec *r = slot_icon(i - DECK_USER_ICON);

    return r && r->colour ? r->rgb : NULL;
}

/* Before the flash store, icons were settings (nexus_deck/i<k>, 8 of them,
 * white): moved into their slot as they load, the settings deleted after. */
static uint8_t moved_old;

static int deck_init(void) {
    for (int p = 0; p < DECK_PAGES; p++) {
        deck_from_default(&deck_pages[p], &deck_defaults[p]);
    }
    return 0;
}

/* Before settings load (ZMK loads them from main). */
SYS_INIT(deck_init, POST_KERNEL, 0);

#if IS_ENABLED(CONFIG_SETTINGS)
static int deck_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    static struct deck_page pg;
    int p = name[0] - '0';

    if (name[0] == 'i') { /* an icon from before the flash store */
        static struct icon_rec r;
        int k = name[1] - '0';

        if (k >= 0 && k < 8 && !name[2] && len == DECK_ICON_BYTES &&
            read_cb(cb_arg, r.alpha, DECK_ICON_BYTES) == DECK_ICON_BYTES) {
            if (!slot_icon(k)) {
                r.magic = ICON_MAGIC;
                r.colour = 0;
                slot_write(k, &r);
            }
            moved_old |= BIT(k);
        }
        return 0;
    }
    if (p < 0 || p >= DECK_PAGES || name[1] || len != sizeof(pg) ||
        read_cb(cb_arg, &pg, sizeof(pg)) != sizeof(pg) || deck_page_check(&pg)) {
        return 0; /* not one of ours, or from another build: the default stays */
    }
    deck_pages[p] = pg;
    return 0;
}

/* After loading: the old icon settings, now in flash, go. */
static int deck_commit(void) {
    char key[] = "nexus_deck/i0";

    for (int k = 0; k < 8; k++) {
        if (moved_old & BIT(k)) {
            key[sizeof(key) - 2] = '0' + k;
            settings_delete(key);
        }
    }
    moved_old = 0;
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(nexus_deck, "nexus_deck", NULL, deck_set, deck_commit, NULL);
#endif

static void save(int p, bool as_default) {
#if IS_ENABLED(CONFIG_SETTINGS)
    char key[] = "nexus_deck/0";

    key[sizeof(key) - 2] = '0' + p;
    if (as_default) {
        settings_delete(key);
    } else {
        settings_save_one(key, &deck_pages[p], sizeof(deck_pages[p]));
    }
#endif
}

void deck_save(int p) {
    if (p >= 0 && p < DECK_PAGES) {
        save(p, false);
    }
}

/* --- the web editor ------------------------------------------------------- */

#if DT_NODE_EXISTS(DT_NODELABEL(nexus_editor))

#define LINE_MAX 128

static const struct device *const port = DEVICE_DT_GET(DT_NODELABEL(nexus_editor));

struct line_msg {
    char line[LINE_MAX];
    uint8_t from; /* enum deck_link */
};

K_MSGQ_DEFINE(line_q, sizeof(struct line_msg), 4, 4);

/* The link the line being answered came on. */
static uint8_t answer_to;

void deck_line_in(const char *line, enum deck_link from) {
    struct line_msg m = {.from = from};

    strncpy(m.line, line, sizeof(m.line) - 1);
    k_msgq_put(&line_q, &m, K_NO_WAIT);
}

/* What the editor is uploading, and the pages the UI takes it into (only
 * when take: an icon changing just needs a redraw). */
static struct deck_page staged[DECK_PAGES];
static bool take;
static K_SEM_DEFINE(taken, 0, 1);

bool deck_take_staged(void) {
    bool pages = take;

    if (take) {
        memcpy(deck_pages, staged, sizeof(deck_pages));
        take = false;
    }
    k_sem_give(&taken);
    return pages;
}

/* The icon being uploaded, and which of its rows (shape, colour halves)
 * have come. */
static struct icon_rec up;
static int up_slot = -1;
static uint64_t up_rows, up_rgb[2];

static void rx(const struct device *dev, void *user) {
    static char buf[LINE_MAX];
    static size_t len;
    static bool long_line;
    uint8_t c;

    while (uart_irq_update(dev) && uart_irq_rx_ready(dev)) {
        while (uart_fifo_read(dev, &c, 1) == 1) {
            if (c == '\n') {
                buf[long_line ? 0 : len] = '\0';
                if (long_line) {
                    strcpy(buf, "!"); /* answered as an error, not dropped */
                }
                deck_line_in(buf, LINK_USB);
                len = 0;
                long_line = false;
            } else if (len < sizeof(buf) - 1) {
                buf[len++] = c;
            } else {
                long_line = true;
            }
        }
    }
}

/* Waits while the USB buffer is full (hw-flow-control in the overlay), so
 * only ever in answer to the editor, which is reading. */
static void out_c(char c) {
    if (answer_to == LINK_BLE) {
        editor_ble_putc(c);
    } else {
        uart_poll_out(port, c);
    }
}

static void out(const char *s) {
    while (*s) {
        out_c(*s++);
    }
}

static void out_line(const char *s) {
    out(s);
    out("\n");
}

static void dump_pages(void) {
    char line[LINE_MAX];

    snprintf(line, sizeof(line), "NEXUS-DECK 2 %d %d %d %d %d", DECK_PAGES, DECK_KEYS, ICON_COUNT,
             DECK_USER_ICON, DECK_USER_ICONS);
    out_line(line);
    for (int p = 0; p < DECK_PAGES; p++) {
        const struct deck_page *pg = &deck_pages[p];

        snprintf(line, sizeof(line), "P %d %d %s", p, pg->n, pg->name);
        out_line(line);
        for (int i = 0; i < pg->n; i++) {
            deck_format_key(line, sizeof(line), p, i, &pg->keys[i]);
            out_line(line);
        }
    }
    out_line(".");
}

static void dump_icons(bool user_only) {
    static const char hex[] = "0123456789abcdef";
    char head[12];

    for (int i = user_only ? DECK_USER_ICON : 0; i < DECK_USER_ICON + DECK_USER_ICONS; i++) {
        if (i >= ICON_COUNT && !deck_user_icon(i - DECK_USER_ICON)) {
            continue; /* no such icon, or an empty slot */
        }
        snprintf(head, sizeof(head), "I %d ", i);
        out(head);
        const uint8_t *bits = deck_icon(i);
        const uint16_t *rgb = deck_icon_rgb(i);

        for (int b = 0; b < DECK_ICON_BYTES; b++) {
            out_c(hex[bits[b] >> 4]);
            out_c(hex[bits[b] & 0xF]);
        }
        out("\n");
        if (rgb) {
            snprintf(head, sizeof(head), "J %d ", i);
            out(head);
            for (int p = 0; p < ICON_SIZE * ICON_SIZE; p++) {
                for (int sh = 12; sh >= 0; sh -= 4) {
                    out_c(hex[(rgb[p] >> sh) & 0xF]);
                }
            }
            out("\n");
        }
    }
    out_line(".");
}

/* Keep the staged pages (as_default: shortcuts.c's) and show them. */
static void keep(bool as_default) {
    for (int p = 0; as_default && p < DECK_PAGES; p++) {
        deck_from_default(&staged[p], &deck_defaults[p]);
    }
    k_sem_reset(&taken);
    take = true;
    ui_deck_changed(); /* the UI takes staged in, between its own draws */
    if (k_sem_take(&taken, K_SECONDS(2))) {
        deck_take_staged(); /* no UI running: take it here */
    }
    for (int p = 0; p < DECK_PAGES; p++) {
        save(p, as_default);
    }
    LOG_INF("shortcut pages %s", as_default ? "reset" : "saved");
}

/* A user icon changed: redraw whatever shows it. */
static void icons_changed(void) {
    k_sem_reset(&taken);
    take = false;
    ui_deck_changed();
    k_sem_take(&taken, K_SECONDS(2));
}

/* "W <slot>" / "X <slot>": the slot, or -1. */
static int slot_of(const char *line) {
    char *end;
    long k = strtol(line + 1, &end, 10);

    return end != line + 1 && !*end && k >= 0 && k < DECK_USER_ICONS ? k : -1;
}

static const char *icon_row(char *line) {
    int slot, row;
    uint8_t bits[ICON_SIZE / 2];
    const char *why = deck_parse_icon_row(line, &slot, &row, bits);

    if (why) {
        return why;
    }
    if (slot != up_slot) { /* a new icon: start over */
        up_slot = slot;
        up_rows = up_rgb[0] = up_rgb[1] = 0;
    }
    memcpy(&up.alpha[row * (ICON_SIZE / 2)], bits, sizeof(bits));
    up_rows |= 1ULL << row;
    return NULL;
}

static const char *icon_rgb_row(char *line) {
    int slot, row, half;
    uint16_t px[ICON_SIZE / 2];
    const char *why = deck_parse_icon_rgb(line, &slot, &row, &half, px);

    if (why) {
        return why;
    }
    if (slot != up_slot) {
        up_slot = slot;
        up_rows = up_rgb[0] = up_rgb[1] = 0;
    }
    memcpy(&up.rgb[row * ICON_SIZE + half * (ICON_SIZE / 2)], px, sizeof(px));
    up_rgb[half] |= 1ULL << row;
    return NULL;
}

static const char *icon_keep(const char *line) {
    int k = slot_of(line);

    if (k < 0) {
        return "bad slot";
    }
    const uint64_t all = (1ULL << ICON_SIZE) - 1;

    if (k != up_slot || up_rows != all) {
        return "icon not all sent";
    }
    up.magic = ICON_MAGIC;
    up.colour = up_rgb[0] == all && up_rgb[1] == all;
    up_slot = -1;
    if (slot_write(k, &up)) {
        return "flash write failed";
    }
    icons_changed();
    LOG_INF("user icon %d saved", k);
    return NULL;
}

static const char *icon_delete(const char *line) {
    int k = slot_of(line);

    if (k < 0) {
        return "bad slot";
    }
    if (slot_erase(k)) {
        return "flash erase failed";
    }
    icons_changed();
    return NULL;
}

static void handle(char *line) {
    char err[LINE_MAX];
    const char *why = NULL;

    if (answer_to == LINK_BLE && !editor_ble_unlocked()) {
        why = editor_ble_unlock(line); /* the code shown on the glass, first */
        snprintf(err, sizeof(err), "ERR %s", why ? why : "");
        out_line(why ? err : "ok");
        return;
    }
    switch (line[0]) {
    case '?':
        dump_pages();
        return;
    case 'I':
        dump_icons(line[1] == 'u');
        return;
    case 'B':
        memcpy(staged, deck_pages, sizeof(staged));
        break;
    case 'P':
    case 'K':
        why = deck_parse(line, staged);
        break;
    case 'S':
        for (int p = 0; p < DECK_PAGES && !why; p++) {
            why = deck_page_check(&staged[p]);
        }
        if (!why) {
            keep(false);
        }
        break;
    case 'D':
        keep(true);
        break;
    case 'U':
        why = icon_row(line);
        break;
    case 'C':
        why = icon_rgb_row(line);
        break;
    case 'W':
        why = icon_keep(line);
        break;
    case 'X':
        why = icon_delete(line);
        break;
    case '\0':
    case '\r':
        return; /* a blank line: nothing to answer */
    default:
        why = line[0] == '!' ? "line too long" : "unknown command";
    }
    if (why) {
        snprintf(err, sizeof(err), "ERR %s", why);
        out_line(err);
    } else {
        out_line("ok");
    }
}

static void editor_thread(void *a, void *b, void *c) {
    struct line_msg m;

    for (;;) {
        k_msgq_get(&line_q, &m, K_FOREVER);
        answer_to = m.from;
        handle(m.line);
        if (answer_to == LINK_BLE) {
            editor_ble_flush(); /* the last of the answer */
        }
    }
}

K_THREAD_STACK_DEFINE(editor_stack, 2048);
static struct k_thread editor;

static int editor_init(void) {
    if (!device_is_ready(port)) {
        LOG_ERR("editor port not ready");
        return 0;
    }
#if !IS_ENABLED(CONFIG_ZMK_USB)
    /* As a dongle peripheral nothing else starts USB: this port (and USB
     * direct's mouse and keyboard) is all of it. Already started (a logging
     * build): fine, but USB direct never hears USB's state there. */
#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
    usb_enable(usb_direct_status);
#else
    usb_enable(NULL);
#endif
#endif
    uart_irq_callback_set(port, rx);
    uart_irq_rx_enable(port);
    /* Not K_THREAD_DEFINE: those start after APPLICATION inits. */
    k_thread_create(&editor, editor_stack, K_THREAD_STACK_SIZEOF(editor_stack), editor_thread,
                    NULL, NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
    k_thread_name_set(&editor, "deck_editor");
    return 0;
}

SYS_INIT(editor_init, APPLICATION, 90);

#else
bool deck_take_staged(void) {
    return false;
}
#endif


