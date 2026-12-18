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
/* The choice on the Output tile. USB: whenever plugged into a computer, even
 * with the dongle there (which then gets nothing). Dongle: USB only while
 * there is no dongle. */
void usb_direct_prefer(bool usb);
bool usb_direct_preferred(void);
/* Plugged into a computer that has set it up. */
bool usb_direct_plugged(void);
#else
static inline bool usb_direct_active(void) {
    return false;
}
static inline void usb_direct_prefer(bool usb) {
    (void)usb;
}
static inline bool usb_direct_preferred(void) {
    return false;
}
static inline bool usb_direct_plugged(void) {
    return false;
}
#endif
