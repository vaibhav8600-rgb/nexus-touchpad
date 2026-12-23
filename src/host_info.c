/* The dongle's messages about its computer: see host_info.h. And the lines
 * of a computer the touchpad is connected to itself: host_lines.h. One of
 * the two is listened to at a time, the one the input goes to. */
#define DT_DRV_COMPAT nexus_behavior_host_info

#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <stdlib.h>

#include <drivers/behavior.h>
#include <zmk/behavior.h>

#include "host_info.h"
#include "host_lines.h"
#include "ui.h"
#include "usb_direct.h"

#define ASK_MS 1000   /* quiet this long with blocks missing: ask */
#define STALE_MS 5000 /* a companion says something every second, or is gone */
#define WAVE_MS 500   /* how loud it was this long ago says nothing */
#define TELL_MS 100   /* its round is in by then: drawn once, not line by line */

/* Held by whoever writes: the Bluetooth and the USB thread, or a switch. */
static K_MUTEX_DEFINE(writing);
static struct host_info coming = HOST_NOTHING; /* the dongle's, until it is whole */
static struct host_line said;                  /* the computer's */
static struct host_cover cover;

static struct host_info whole = HOST_NOTHING; /* what is known, under lock */
static struct k_spinlock lock;

static const struct device *const touch = DEVICE_DT_GET(DT_NODELABEL(touch));

static bool wave_wanted;
static atomic_t wave, wave_at; /* the last, and when */
static atomic_t wave_told;     /* when the dongle was asked for it, or to stop */

static void wave_heard(uint32_t v) {
    atomic_set(&wave, v);
    atomic_set(&wave_at, k_uptime_get_32());
}

static bool wave_old(uint32_t ms) {
    return k_uptime_get_32() - (uint32_t)atomic_get(&wave_at) > ms;
}

uint32_t host_info_wave(void) {
    return wave_old(WAVE_MS) ? 0 : atomic_get(&wave);
}

static void wave_ask(bool on) {
    atomic_set(&wave_told, k_uptime_get_32());
    input_report(touch, INPUT_EV_MSC, HOST_WAVE, on, false, K_NO_WAIT);
}

void host_info_wave_on(bool on) {
    if (on != wave_wanted) {
        wave_wanted = on;
        if (usb_direct_out() == OUT_DONGLE) {
            wave_ask(on);
        }
    }
}

/* The dongle has a cover this touchpad hasn't all of: ask, and again until
 * it is whole. Blocks on their way put it off (on_released). */
static void ask_work_fn(struct k_work *work) {
    struct host_info h = host_info_get();
    int n = host_cover_missing(&cover), here = h.fine ? COVER_BLOCKS : h.ready ? COVER_SMALL : 0;

    if (usb_direct_out() == OUT_DONGLE && h.link && h.cover && h.cover == cover.id && n < here) {
        input_report(touch, INPUT_EV_MSC, HOST_ASK, (uint32_t)h.cover << 16 | n, false, K_NO_WAIT);
        k_work_schedule(k_work_delayable_from_work(work), K_MSEC(ASK_MS));
    }
}

static K_WORK_DELAYABLE_DEFINE(ask_work, ask_work_fn);

struct host_info host_info_get(void) {
    k_spinlock_key_t key = k_spin_lock(&lock);
    struct host_info h = whole;

    k_spin_unlock(&lock, key);
    return h;
}

void host_info_forget(void) {
    k_spinlock_key_t key = k_spin_lock(&lock);

    if (usb_direct_out() == OUT_DONGLE) {
        host_forget(&whole);
    }
    k_spin_unlock(&lock, key);
}

const struct host_cover *host_info_cover(void) {
    uint16_t id = host_info_get().cover;

    return id && id == cover.id && host_cover_px(&cover) ? &cover : NULL;
}

/* Seconds since h was right. */
static uint32_t since(const struct host_info *h) {
    return (k_uptime_get_32() - h->at) / MSEC_PER_SEC;
}

void host_info_play(bool playing) {
    k_spinlock_key_t key = k_spin_lock(&lock);

    host_settle(&whole, k_uptime_get_32());
    whole.playing = playing;
    k_spin_unlock(&lock, key);
}

void host_info_volume(uint8_t volume) {
    k_spinlock_key_t key = k_spin_lock(&lock);

    whole.volume = volume;
    k_spin_unlock(&lock, key);
}

/* --- the computer's lines -------------------------------------------------- */

static void tell_fn(struct k_work *work) {
    ui_host_changed();
}
static K_WORK_DELAYABLE_DEFINE(tell, tell_fn);

/* Whoever talked is not listened to any more, or has stopped: what it said
 * goes. The time stays; the weather, and the time again, as the dongle says
 * them, if it still does. */
static void reset_fn(struct k_work *work) {
    k_mutex_lock(&writing, K_FOREVER);
    said = (struct host_line){0};

    k_spinlock_key_t key = k_spin_lock(&lock);

    host_forget(&whole);
    if (coming.link && k_uptime_get_32() - coming.at < 3 * STALE_MS) {
        host_ambient(&whole, &coming);
    }
    k_spin_unlock(&lock, key);
    k_mutex_unlock(&writing);
    ui_host_changed();
}
static K_WORK_DELAYABLE_DEFINE(reset, reset_fn);

void host_info_switch(void) {
    k_work_cancel_delayable(&reset); /* the one before's */
    reset_fn(NULL);
    if (wave_wanted) { /* a computer of its own says it itself */
        wave_ask(usb_direct_out() == OUT_DONGLE);
    }
}

void host_info_direct(int from, const char *text, size_t len) {
    k_mutex_lock(&writing, K_FOREVER);
    for (size_t i = 0; from == (int)usb_direct_out() && i < len; i++) {
        enum host_heard heard = HEARD;

        if (!host_line_byte(&said, text[i])) {
            continue;
        }
        if (said.s[0] == 'J') {
            heard = host_line_cover(&cover, said.s[1] == ' ' ? said.s + 2 : "") ? HEARD_NEWS
                                                                                 : HEARD;
        } else if (said.s[0] == 'Z') {
            if (host_line_wave(said.s) >= 0) {
                wave_heard(host_line_wave(said.s));
            }
        } else {
            k_spinlock_key_t key = k_spin_lock(&lock);

            heard = host_line(&whole, &cover, said.s, k_uptime_get_32());
            k_spin_unlock(&lock, key);
        }
        if (heard != HEARD_NOTHING) {
            k_work_reschedule(&reset, K_MSEC(STALE_MS));
        }
        if (heard == HEARD_NEWS) {
            k_work_schedule(&tell, K_MSEC(TELL_MS));
        }
    }
    k_mutex_unlock(&writing);
}

/* --- the dongle's messages -------------------------------------------------- */

/* The last of a message is in: it is whole. */
static void dongle_said(void) {
    coming.at = k_uptime_get_32();
    if (usb_direct_out() != OUT_DONGLE) { /* a computer of its own; this keeps the time */
        k_spinlock_key_t key = k_spin_lock(&lock);
        bool quiet = !whole.link;

        if (quiet) {
            host_ambient(&whole, &coming);
        }
        k_spin_unlock(&lock, key);
        if (quiet) {
            ui_host_changed();
        }
        return;
    }
    if (coming.cover != cover.id) { /* the UI has stopped showing the old one: its number */
        cover.id = 0;
        memset(cover.got, 0, sizeof(cover.got));
    }

    k_spinlock_key_t key = k_spin_lock(&lock);
    /* The dongle repeats itself now and then, for a touchpad that has
     * just come back: nothing new is nothing to draw. */
    int due = whole.pos + (whole.playing ? since(&whole) : 0);
    struct host_info was = whole;

    /* What moves by itself is no change while it is where it should be. */
    if (abs(coming.pos - due) <= 1) {
        was.pos = coming.pos;
    }
    if ((was.clock == HOST_CLOCK_NONE) == (coming.clock == HOST_CLOCK_NONE)) {
        was.clock = coming.clock;
    }
    was.at = coming.at;

    bool changed = memcmp(&was, &coming, sizeof(was)) != 0;

    whole = coming;
    k_spin_unlock(&lock, key);
    cover.id = coming.cover;
    k_work_schedule(&ask_work, K_NO_WAIT);
    if (wave_wanted && wave_old(4 * WAVE_MS)) {
        wave_ask(true); /* it has not heard, or has restarted */
    }
    if (changed) {
        ui_host_changed();
    }
}

static int on_pressed(struct zmk_behavior_binding *binding,
                      struct zmk_behavior_binding_event event) {
    if (event.position == 0x26) {
        if (wave_wanted && usb_direct_out() == OUT_DONGLE) {
            wave_heard(binding->param1);
        } else if (k_uptime_get_32() - (uint32_t)atomic_get(&wave_told) > 4 * WAVE_MS) {
            wave_ask(false); /* it has not heard that either */
        }
        return ZMK_BEHAVIOR_OPAQUE;
    }
    k_mutex_lock(&writing, K_FOREVER);
    if (host_info_take(&coming, event.position, binding->param1, binding->param2)) {
        dongle_said();
    }
    k_mutex_unlock(&writing);
    return ZMK_BEHAVIOR_OPAQUE;
}

/* A block of the cover: to tp_host, or to tp_c1 and on (host_info.h). */
static int on_released(struct zmk_behavior_binding *binding,
                       struct zmk_behavior_binding_event event) {
    const char *to = binding->behavior_dev;
    uint32_t n = event.position + (to[3] == 'c' ? (to[4] - '0') * 256 : 0);

    k_mutex_lock(&writing, K_FOREVER);
    if (usb_direct_out() == OUT_DONGLE) {
        if (host_cover_take(&cover, n, binding->param1, binding->param2)) {
            ui_host_changed();
        }
        if (host_cover_missing(&cover) < COVER_BLOCKS) {
            k_work_reschedule(&ask_work, K_MSEC(ASK_MS));
        }
    }
    k_mutex_unlock(&writing);
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api host_info_api = {
    .binding_pressed = on_pressed,
    .binding_released = on_released,
};

#define HOST_INFO_INST(n)                                                                      \
    BEHAVIOR_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL,                            \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &host_info_api);

DT_INST_FOREACH_STATUS_OKAY(HOST_INFO_INST)
