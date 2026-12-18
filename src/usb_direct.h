/* USB direct (usb_direct.c): with no dongle, the touchpad is a USB mouse and
 * keyboard of its own. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
#include <zephyr/usb/usb_device.h>

/* The touchpad is talking to the computer over USB, not the dongle. */
bool usb_direct_active(void);
/* USB's state, from usb_enable() (deck.c starts USB). */
void usb_direct_status(enum usb_dc_status_code status, const uint8_t *param);
#else
static inline bool usb_direct_active(void) {
    return false;
}
#endif
