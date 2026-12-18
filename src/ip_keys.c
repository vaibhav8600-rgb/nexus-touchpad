/*
 * On the NEXUS dongle: presses the keys the touchpad sends on its lanes
 * (NEXUS_LANE_CODE + lane, the value a HID usage, 0 to release; deck.h).
 * The touchpad's shortcut buttons can then be any key, changed on the
 * touchpad, without the dongle knowing them. Other events go on.
 */
#define DT_DRV_COMPAT nexus_input_processor_keys

#include <zephyr/device.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>

#include <drivers/input_processor.h>
#include <zmk/events/keycode_state_changed.h>

#include "deck.h"

/* What each lane holds, to release it. The input split releases a
 * peripheral's held codes when it drops, so nothing stays down. */
static uint32_t held[NEXUS_LANES];

static bool usable(uint32_t usage) {
    uint32_t page = usage >> 16;

    return (usage & 0xFFFF) && (page == 0x07 || page == 0x0C);
}

static int ip_keys_handle_event(const struct device *dev, struct input_event *event,
                                uint32_t param1, uint32_t param2,
                                struct zmk_input_processor_state *state) {
    int lane = event->code - NEXUS_LANE_CODE;
    int64_t now = k_uptime_get();

    if (event->type != INPUT_EV_KEY || lane < 0 || lane >= NEXUS_LANES) {
        return ZMK_INPUT_PROC_CONTINUE;
    }
    if (held[lane]) {
        raise_zmk_keycode_state_changed_from_encoded(held[lane], false, now);
        held[lane] = 0;
    }
    if (event->value && usable(event->value)) {
        held[lane] = event->value;
        raise_zmk_keycode_state_changed_from_encoded(held[lane], true, now);
    }
    return ZMK_INPUT_PROC_STOP;
}

static const struct zmk_input_processor_driver_api ip_keys_api = {
    .handle_event = ip_keys_handle_event,
};

#define IP_KEYS_INST(n)                                                                            \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL,                                  \
                          CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &ip_keys_api);

DT_INST_FOREACH_STATUS_OKAY(IP_KEYS_INST)
