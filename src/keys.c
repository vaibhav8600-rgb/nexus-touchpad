/*
 * Sends the shortcut pad's keys: a key with its modifiers, or Win+R, a name
 * typed into the Run box and Enter. On its own thread, as it sleeps between
 * keys: the screen and the trackpad don't wait for it.
 *
 * As a NEXUS dongle peripheral it can't type: the key goes to the dongle as
 * an input key code (DECK_CODE), which the dongle turns into the same key,
 * or for a key that opens an app, into a macro typing Win+R, the name and
 * Enter (dts/nexus_touchpad/dongle.dtsi, written from shortcuts.c).
 *
 * The game pad's buttons (gamepad.h) are held, not tapped: pad_key() sends
 * the press and the release as the finger lands and lifts.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "deck.h"
#include "dial.h"
#include "gamepad.h"
#include "ui.h"

#if NEXUS_DONGLE
#include <zephyr/input/input.h>
#else
#include <dt-bindings/zmk/keys.h>
#include <dt-bindings/zmk/modifiers.h>
#include <zmk/events/keycode_state_changed.h>
#endif

LOG_MODULE_REGISTER(deck_keys, LOG_LEVEL_INF);

#define HOLD_MS 20     /* a key down this long: every host sees it */
#define RUN_OPEN_MS 400 /* for the Run box to open before typing into it */

/* 16: a quick turn of the jog dial is a run of taps. */
K_MSGQ_DEFINE(key_q, sizeof(const struct shortcut *), 16, 4);

/* The jog dial's keys, as shortcuts so they go the same way (and through
 * the dongle as DIAL_CODE). */
#if NEXUS_DONGLE
#define DIAL_SC(name, key) {#name, 0, 0, 0, NULL},
#else
#define DIAL_SC(name, key) {#name, 0, 0, key, NULL},
#endif
static const struct shortcut dial_sc[] = {DIAL_KEYS(DIAL_SC)};
#undef DIAL_SC

#if NEXUS_DONGLE

static const struct device *const touch = DEVICE_DT_GET(DT_NODELABEL(touch));

/* The key's code: its page and place in deck_pages. */
static int deck_code(const struct shortcut *s) {
    if (s >= dial_sc && s < dial_sc + ARRAY_SIZE(dial_sc)) {
        return DIAL_CODE(s - dial_sc);
    }
    for (int p = 0; p < deck_page_count; p++) {
        const struct deck_page *pg = &deck_pages[p];

        if (s >= pg->keys && s < pg->keys + pg->n) {
            return DECK_CODE(p, s - pg->keys);
        }
    }
    return -1;
}

static void send(const struct shortcut *s) {
    int code = deck_code(s);

    if (code < 0) {
        return;
    }
    input_report_key(touch, code, 1, true, K_FOREVER);
    k_msleep(HOLD_MS);
    input_report_key(touch, code, 0, true, K_FOREVER);
}

#else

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

#endif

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

#if NEXUS_DONGLE
static void pad_send(enum pad_btn b, bool down) {
    /* The dongle turns it into a NEXUS action: games, never the computer. */
    input_report_key(touch, PAD_CODE(b), down, true, K_FOREVER);
}
#else
#define PAD_KEY(name, label, act, key) key,
static const uint32_t pad_keys[] = {PAD_BUTTONS(PAD_KEY)};
#undef PAD_KEY

static void pad_send(enum pad_btn b, bool down) {
    if (pad_keys[b]) {
        raise_zmk_keycode_state_changed_from_encoded(pad_keys[b], down, k_uptime_get());
    }
}
#endif

/*
 * The game pad's presses and releases, in order, sent from the system work
 * queue: the trackpad's movement goes from there too, so the two never report
 * at once, and ZMK's key path (HID, Bluetooth) runs on that queue's stack, not
 * the UI's. A press and its release are queued together at most 32 deep;
 * thumbs don't come close.
 */
K_MSGQ_DEFINE(pad_q, sizeof(uint8_t), 32, 1);

static void pad_work_fn(struct k_work *work) {
    uint8_t m;

    while (!k_msgq_get(&pad_q, &m, K_NO_WAIT)) {
        pad_send(m & 0x7F, m & 0x80);
    }
}

static K_WORK_DEFINE(pad_work, pad_work_fn);

void pad_key(enum pad_btn b, bool down) {
    uint8_t m = b | (down ? 0x80 : 0);

    if (b >= PAD_COUNT) {
        return;
    }
    if (k_msgq_put(&pad_q, &m, K_NO_WAIT)) {
        LOG_WRN("game pad busy: %s dropped", down ? "press" : "release");
    }
    k_work_submit(&pad_work);
}

void dial_key(enum dial_key k) {
    if (k < ARRAY_SIZE(dial_sc)) {
        deck_send(&dial_sc[k]);
    }
}

void deck_send(const struct shortcut *s) {
    if (k_msgq_put(&key_q, &s, K_NO_WAIT)) {
        LOG_WRN("busy: %s dropped", s->label);
    }
}
