/*
 * Sends the shortcut pad's keys: a key with its modifiers, or Win+R, a name
 * typed into the Run box and Enter. On its own thread, as it sleeps between
 * keys: the screen and the trackpad don't wait for it.
 *
 * As a NEXUS dongle peripheral it can't type itself: each key and modifier
 * goes to the dongle as a press on a lane (NEXUS_LANE_CODE in deck.h), which
 * the dongle presses as that key (src/ip_keys.c). The jog dial's keys too.
 *
 * The game pad's buttons (gamepad.h) are held, not tapped: pad_key() sends
 * the press and the release as the finger lands and lifts. The TV remote's
 * (remote.h) too, as keys: through the dongle on the last lane.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <dt-bindings/zmk/keys.h>
#include <dt-bindings/zmk/modifiers.h>

#include "deck.h"
#include "dial.h"
#include "gamepad.h"
#include "music.h"
#include "remote.h"
#include "ui.h"

#if NEXUS_DONGLE
#include <zephyr/input/input.h>
#else
#include <zmk/events/keycode_state_changed.h>
#endif

LOG_MODULE_REGISTER(deck_keys, LOG_LEVEL_INF);

#define HOLD_MS 20     /* a key down this long: every host sees it */
#define RUN_OPEN_MS 400 /* for the Run box to open before typing into it */

/* 16: a quick turn of the jog dial is a run of taps. A button is copied in,
 * so an edit while it is still typing can't change it halfway. */
K_MSGQ_DEFINE(key_q, sizeof(struct shortcut), 16, 4);

/* The jog dial's keys, as shortcuts so they go the same way. */
#define DIAL_SC(name, key) {#name, 0, 0, key},
static const struct shortcut dial_sc[] = {DIAL_KEYS(DIAL_SC)};
#undef DIAL_SC

#if NEXUS_DONGLE

static const struct device *const touch = DEVICE_DT_GET(DT_NODELABEL(touch));

/* The key's modifiers, left Ctrl first, then the key, each on a lane: down
 * in that order, up the other way. */
static void lanes(uint32_t key, bool down) {
    uint32_t usage[NEXUS_LANES];
    int n = 0;

    for (int m = 0; m < 8 && n < NEXUS_LANES - 1; m++) {
        if (SELECT_MODS(key) & BIT(m)) {
            usage[n++] = (0x07 << 16) | (0xE0 + m); /* HID: LCtrl is 0xE0 */
        }
    }
    usage[n++] = STRIP_MODS(key);
    for (int i = 0; i < n; i++) {
        int l = down ? i : n - 1 - i;

        input_report(touch, INPUT_EV_KEY, NEXUS_LANE_CODE + l, down ? usage[l] : 0, true,
                     K_FOREVER);
    }
}

static void tap_for(uint32_t key, int ms) {
    lanes(key, true);
    k_msleep(ms);
    lanes(key, false);
    k_msleep(ms);
}

#else

static void tap_for(uint32_t key, int ms) {
    raise_zmk_keycode_state_changed_from_encoded(key, true, k_uptime_get());
    k_msleep(ms);
    raise_zmk_keycode_state_changed_from_encoded(key, false, k_uptime_get());
    k_msleep(ms);
}

#endif

static void tap(uint32_t key) {
    tap_for(key, HOLD_MS);
}

/* The music screen's slider: presses still to go, up or (negative) down. A
 * shortcut with no key and no name is its turn on the queue. */
#define VOLUME_MS 12 /* a press for each 2%: quick, and still a report each way */
static atomic_t volume_owed;

static void send_volume(void) {
    int n;

    while ((n = atomic_get(&volume_owed)) != 0) {
        tap_for(n > 0 ? C_VOL_UP : C_VOL_DN, VOLUME_MS);
        atomic_add(&volume_owed, n > 0 ? -1 : 1);
    }
}

/* The key that types c on a US layout, or 0: every character of
 * DECK_RUN_CHARS (deck.h). */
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
    /* the remote's keyboard has these too */
    case ';':
        return SEMI;
    case '(':
        return LS(N9);
    case ')':
        return LS(N0);
    case '@':
        return LS(N2);
    case '"':
        return LS(SQT);
    case ',':
        return COMMA;
    case '!':
        return LS(N1);
    case '\'':
        return SQT;
    default:
        return 0;
    }
}

static void send(const struct shortcut *s) {
    if (!s->run[0] && !s->key) {
        send_volume();
        return;
    }
    if (!s->run[0]) {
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
    struct shortcut s;

    for (;;) {
        k_msgq_get(&key_q, &s, K_FOREVER);
        send(&s);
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

#define RM_KEY(name, key) key,
static const uint32_t remote_keys[] = {REMOTE_BUTTONS(RM_KEY)};
#undef RM_KEY

/* One remote button at a time (one finger): the dongle gets it on the last
 * lane, which a shortcut only reaches with seven modifiers. */
static void remote_send(enum rm_btn b, bool down) {
#if NEXUS_DONGLE
    input_report(touch, INPUT_EV_KEY, NEXUS_LANE_CODE + NEXUS_LANES - 1,
                 down ? STRIP_MODS(remote_keys[b]) : 0, true, K_FOREVER);
#else
    raise_zmk_keycode_state_changed_from_encoded(remote_keys[b], down, k_uptime_get());
#endif
}

#define RM_BASE 32 /* the remote's buttons on the queue, after the game pad's */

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
        if ((m & 0x7F) >= RM_BASE) {
            remote_send((m & 0x7F) - RM_BASE, m & 0x80);
        } else {
            pad_send(m & 0x7F, m & 0x80);
        }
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

void remote_key(enum rm_btn b, bool down) {
    uint8_t m = (RM_BASE + b) | (down ? 0x80 : 0);

    if (b >= RM_COUNT) {
        return;
    }
    if (k_msgq_put(&pad_q, &m, K_NO_WAIT)) {
        LOG_WRN("remote busy: %s dropped", down ? "press" : "release");
    }
    k_work_submit(&pad_work);
}

void remote_type(char c) {
    struct shortcut s = {.key = c == '\b' ? BSPC : char_key(c)};

    if (s.key) {
        deck_send(&s);
    }
}

void remote_tap(enum rm_btn b) {
    struct shortcut s = {.key = b < RM_COUNT ? remote_keys[b] : 0};

    if (s.key) {
        deck_send(&s);
    }
}

void dial_key(enum dial_key k) {
    if (k < ARRAY_SIZE(dial_sc)) {
        deck_send(&dial_sc[k]);
    }
}

void music_key(enum music_key k) {
    /* No computer has a key for the last two: the companion listens for these
     * (docs/host-link.md in the NEXUS repo), and says when it does. */
    static const uint32_t keys[MUSIC_KEYS] = {C_PREVIOUS, C_PLAY_PAUSE, C_NEXT,
                                              LC(LA(LS(F23))), LC(LA(LS(F24)))};

    if (k < MUSIC_KEYS) {
        deck_send(&(struct shortcut){.label = "Music", .key = keys[k]});
    }
}

void music_volume(int presses) {
    static const struct shortcut turn = {.label = "Volume"};

    if (presses && !atomic_add(&volume_owed, presses) && k_msgq_put(&key_q, &turn, K_NO_WAIT)) {
        atomic_set(&volume_owed, 0); /* no turn to be had: forget it, or none ever comes */
    }
}

void deck_send(const struct shortcut *s) {
    if (k_msgq_put(&key_q, s, K_NO_WAIT)) {
        LOG_WRN("busy: %s dropped", s->label);
    }
}
