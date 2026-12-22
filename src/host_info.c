/* The dongle's messages about its computer: see host_info.h. */
#define DT_DRV_COMPAT nexus_behavior_host_info

#include <zephyr/device.h>
#include <zephyr/kernel.h>

#include <drivers/behavior.h>
#include <zmk/behavior.h>

#include "host_info.h"
#include "ui.h"

static struct host_info coming; /* only the Bluetooth thread's */
static struct host_info whole;
static struct k_spinlock lock;

struct host_info host_info_get(void) {
    k_spinlock_key_t key = k_spin_lock(&lock);
    struct host_info h = whole;

    k_spin_unlock(&lock, key);
    return h;
}

void host_info_forget(void) {
    k_spinlock_key_t key = k_spin_lock(&lock);

    whole = (struct host_info){.link = false};
    k_spin_unlock(&lock, key);
}

static int on_pressed(struct zmk_behavior_binding *binding,
                      struct zmk_behavior_binding_event event) {
    if (host_info_take(&coming, event.position, binding->param1, binding->param2)) {
        k_spinlock_key_t key = k_spin_lock(&lock);
        /* The dongle repeats itself now and then, for a touchpad that has
         * just come back: nothing new is nothing to draw. */
        bool changed = whole.link != coming.link || whole.playing != coming.playing ||
                       whole.page != coming.page || strcmp(whole.title, coming.title) ||
                       strcmp(whole.artist, coming.artist);

        whole = coming;
        k_spin_unlock(&lock, key);
        if (changed) {
            ui_host_changed();
        }
    }
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_released(struct zmk_behavior_binding *binding,
                       struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api host_info_api = {
    .binding_pressed = on_pressed,
    .binding_released = on_released,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &host_info_api);
