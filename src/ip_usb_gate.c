/*
 * On the touchpad, in front of its link to the dongle (the input split in
 * nexus_touchpad_dongle.overlay): while USB or Bluetooth direct is in
 * charge (usb_direct.c), the touchpad's events stop here, so the dongle's computer
 * never gets them twice. The link itself stays up, and the dongle still hears
 * whether to send the music's levels (HOST_WAVE): not then.
 */
#define DT_DRV_COMPAT nexus_input_processor_usb_gate

#include <zephyr/device.h>
#include <zephyr/input/input.h>

#include <drivers/input_processor.h>

#include "host_info.h"
#include "usb_direct.h"

static int usb_gate_handle_event(const struct device *dev, struct input_event *event,
                                 uint32_t param1, uint32_t param2,
                                 struct zmk_input_processor_state *state) {
    bool wave = event->type == INPUT_EV_MSC && event->code == HOST_WAVE;

    return usb_direct_out() == OUT_DONGLE || wave ? ZMK_INPUT_PROC_CONTINUE : ZMK_INPUT_PROC_STOP;
}

static const struct zmk_input_processor_driver_api usb_gate_api = {
    .handle_event = usb_gate_handle_event,
};

#define USB_GATE_INST(n)                                                                           \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL,                                  \
                          CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &usb_gate_api);

DT_INST_FOREACH_STATUS_OKAY(USB_GATE_INST)
