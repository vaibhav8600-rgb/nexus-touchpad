/*
 * Sends the shortcut pad's keys: a key with its modifiers, or Win+R, a name
 * typed into the Run box and Enter. On its own thread, as it sleeps between
 * keys: the screen and the trackpad don't wait for it.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <dt-bindings/zmk/keys.h>
#include <dt-bindings/zmk/modifiers.h>
#include <zmk/events/keycode_state_changed.h>

#include "deck.h"

LOG_MODULE_REGISTER(deck_keys, LOG_LEVEL_INF);

#define HOLD_MS 20     /* a key down this long: every host sees it */
#define RUN_OPEN_MS 400 /* for the Run box to open before typing into it */

K_MSGQ_DEFINE(key_q, sizeof(const struct shortcut *), 4, 4);

static void tap(uint32_t key) {
    raise_zmk_keycode_state_changed_from_encoded(key, true, k_uptime_get());
    k_msleep(HOLD_MS);
    raise_zmk_keycode_state_changed_from_encoded(key, false, k_uptime_get());
    k_msleep(HOLD_MS);
}

/* The key that types c on a US layout, or 0. */
static uint32_t char_key(char c) {
    if (c >= 'a' && c <= 'z') {
        return A + (c - 'a');
    }
    if (c >= 'A' && c <= 'Z') {
        return LS(A + (c - 'A'));
    }
    if (c >= '1' && c <= '9') {
        return N1 + (c - '1');
    }
    switch (c) {
    case '0':
        return N0;
    case ' ':
        return SPACE;
    case '.':
        return DOT;
    case '-':
        return MINUS;
    case '_':
        return LS(MINUS);
    case '/':
        return SLASH;
    case '?':
        return LS(SLASH);
    case ':':
        return LS(SEMI);
    case '\\':
        return BSLH;
    case '=':
        return EQUAL;
    case '&':
        return LS(N7);
    default:
        return 0;
    }
}

static void send(const struct shortcut *s) {
    if (!s->run) {
        tap(s->key);
        return;
    }
    tap(LG(R));
    k_msleep(RUN_OPEN_MS);
    for (const char *c = s->run; *c; c++) {
        uint32_t k = char_key(*c);

        if (k) {
            tap(k);
        } else {
            LOG_WRN("can't type '%c' in \"%s\"", *c, s->run);
        }
    }
    tap(RET);
}

static void key_thread(void *a, void *b, void *c) {
    const struct shortcut *s;

    for (;;) {
        k_msgq_get(&key_q, &s, K_FOREVER);
        send(s);
    }
}

/* 2 KB, as ZMK's own work queue: the whole key event path (listeners, HID,
 * USB or Bluetooth send) runs on it. */
K_THREAD_DEFINE(key_sender, 2048, key_thread, NULL, NULL, NULL, 9, 0, 0);

void deck_send(const struct shortcut *s) {
    if (k_msgq_put(&key_q, &s, K_NO_WAIT)) {
        LOG_WRN("busy: %s dropped", s->label);
    }
}
