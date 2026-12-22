/* The dongle's messages about its computer: see host_info.h. */
#define DT_DRV_COMPAT nexus_behavior_host_info

#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <stdlib.h>

#include <drivers/behavior.h>
#include <zmk/behavior.h>

#include "host_info.h"
#include "ui.h"

#define ASK_MS 1000 /* quiet this long with blocks missing: ask */

static struct host_info coming = HOST_NOTHING; /* only the Bluetooth thread's */
static struct host_info whole = HOST_NOTHING;
static struct k_spinlock lock;
static struct host_cover cover; /* written by the Bluetooth thread alone */

static const struct device *const touch = DEVICE_DT_GET(DT_NODELABEL(touch));

/* The dongle has a cover this touchpad hasn't all of: ask, and again until
 * it is whole. Blocks on their way put it off (on_released). While the
 * touchpad's input goes elsewhere, the gate (ip_usb_gate.c) stops the ask. */
static void ask_work_fn(struct k_work *work) {
    struct host_info h = host_info_get();
    int n = host_cover_missing(&cover), here = h.fine ? COVER_BLOCKS : h.ready ? COVER_SMALL : 0;

    if (h.link && h.cover && h.cover == cover.id && n < here) {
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
    struct host_info gone = HOST_NOTHING;
    k_spinlock_key_t key = k_spin_lock(&lock);

    gone.clock = whole.clock;
    gone.day = whole.day;
    gone.at = whole.at;
    whole = gone;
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
    uint32_t s = since(&whole);

    if (whole.playing) {
        whole.pos = MIN(whole.pos + s, whole.len);
    }
    whole.clock = host_clock(&whole, k_uptime_get_32(), &whole.day);
    whole.at = k_uptime_get_32();
    whole.playing = playing;
    k_spin_unlock(&lock, key);
}

void host_info_volume(uint8_t volume) {
    k_spinlock_key_t key = k_spin_lock(&lock);

    whole.volume = volume;
    k_spin_unlock(&lock, key);
}

static int on_pressed(struct zmk_behavior_binding *binding,
                      struct zmk_behavior_binding_event event) {
    if (host_info_take(&coming, event.position, binding->param1, binding->param2)) {
        coming.at = k_uptime_get_32();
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
        if (changed) {
            ui_host_changed();
        }
    }
    return ZMK_BEHAVIOR_OPAQUE;
}

/* A block of the cover: to tp_host, or to tp_c1 and on (host_info.h). */
static int on_released(struct zmk_behavior_binding *binding,
                       struct zmk_behavior_binding_event event) {
    const char *to = binding->behavior_dev;
    uint32_t n = event.position + (to[3] == 'c' ? (to[4] - '0') * 256 : 0);

    if (host_cover_take(&cover, n, binding->param1, binding->param2)) {
        ui_host_changed();
    }
    if (host_cover_missing(&cover) < COVER_BLOCKS) {
        k_work_reschedule(&ask_work, K_MSEC(ASK_MS));
    }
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
