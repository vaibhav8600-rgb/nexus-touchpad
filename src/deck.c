/*
 * The shortcut pad's pages as they are now: shortcuts.c's to start with,
 * then whatever the web editor or the on-glass picker made of them, kept in
 * settings as nexus_deck/<page>.
 *
 * The web editor (Anastasia UI's Touchpad view, Chrome or Edge) talks to the
 * touchpad over a USB serial port of its own, a line at a time, each
 * answered "ok" or "ERR <why>":
 *
 *     ?        the pages: "NEXUS-DECK 1 <pages> <keys> <icons>", then a
 *              "P <page> <n> <name>" and its "K ..." lines (deck_text.c),
 *              then "."
 *     I        the icons: "I <icon> <hex>" (40 x 40, 4-bit alpha), then "."
 *     B        start an upload from the pages as they are
 *     P / K    lines of the upload
 *     S        check the upload; keep it and show it
 *     D        back to shortcuts.c's pages
 */
#include <stdio.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/usb_device.h>

#include "deck.h"
#include "ui.h"

LOG_MODULE_REGISTER(deck, LOG_LEVEL_INF);

struct deck_page deck_pages[DECK_PAGES];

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

    if (p < 0 || p >= DECK_PAGES || name[1] || len != sizeof(pg) ||
        read_cb(cb_arg, &pg, sizeof(pg)) != sizeof(pg) || deck_page_check(&pg)) {
        return 0; /* not one of ours, or from another build: the default stays */
    }
    deck_pages[p] = pg;
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(nexus_deck, "nexus_deck", NULL, deck_set, NULL, NULL);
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

K_MSGQ_DEFINE(line_q, LINE_MAX, 4, 1);

/* What the editor is uploading, and the pages the UI takes it into. */
static struct deck_page staged[DECK_PAGES];
static K_SEM_DEFINE(taken, 0, 1);

void deck_take_staged(void) {
    memcpy(deck_pages, staged, sizeof(deck_pages));
    k_sem_give(&taken);
}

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
                k_msgq_put(&line_q, buf, K_NO_WAIT);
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
static void out(const char *s) {
    while (*s) {
        uart_poll_out(port, *s++);
    }
}

static void out_line(const char *s) {
    out(s);
    out("\n");
}

static void dump_pages(void) {
    char line[LINE_MAX];

    snprintf(line, sizeof(line), "NEXUS-DECK 1 %d %d %d", DECK_PAGES, DECK_KEYS, ICON_COUNT);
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

static void dump_icons(void) {
    static const char hex[] = "0123456789abcdef";
    char head[12];

    for (int i = 0; i < ICON_COUNT; i++) {
        snprintf(head, sizeof(head), "I %d ", i);
        out(head);
        const uint8_t *bits = deck_icon(i);

        for (int b = 0; b < ICON_SIZE * ICON_SIZE / 2; b++) {
            uart_poll_out(port, hex[bits[b] >> 4]);
            uart_poll_out(port, hex[bits[b] & 0xF]);
        }
        out("\n");
    }
    out_line(".");
}

/* Keep the staged pages (as_default: shortcuts.c's) and show them. */
static void keep(bool as_default) {
    for (int p = 0; as_default && p < DECK_PAGES; p++) {
        deck_from_default(&staged[p], &deck_defaults[p]);
    }
    k_sem_reset(&taken);
    ui_deck_changed(); /* the UI takes staged in, between its own draws */
    if (k_sem_take(&taken, K_SECONDS(2))) {
        deck_take_staged(); /* no UI running: take it here */
    }
    for (int p = 0; p < DECK_PAGES; p++) {
        save(p, as_default);
    }
    LOG_INF("shortcut pages %s", as_default ? "reset" : "saved");
}

static void handle(char *line) {
    char err[LINE_MAX];
    const char *why = NULL;

    switch (line[0]) {
    case '?':
        dump_pages();
        return;
    case 'I':
        dump_icons();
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
    char line[LINE_MAX];

    for (;;) {
        k_msgq_get(&line_q, line, K_FOREVER);
        handle(line);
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
    /* As a dongle peripheral nothing else starts USB: this port is all of
     * it. Already started (a logging build): fine. */
    usb_enable(NULL);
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
void deck_take_staged(void) {}
#endif
