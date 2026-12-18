/* Direct output (usb_direct.c): the touchpad as a mouse and keyboard of a
 * computer itself, over USB or Bluetooth (ble_direct.c), instead of
 * through the dongle. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where the touchpad's input goes. Also the Output screen's choices. */
enum nexus_out { OUT_DONGLE, OUT_USB, OUT_BLE, OUT_COUNT };

#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
#include <zephyr/usb/usb_device.h>

/* Where it goes now. */
enum nexus_out usb_direct_out(void);
/* The choice on the Output screen. USB: whenever plugged into a computer.
 * Bluetooth: whenever its paired computer is connected. Otherwise (and for
 * Dongle) the dongle, or USB while there is no dongle. */
void usb_direct_choose(enum nexus_out choice);
enum nexus_out usb_direct_choice(void);
/* Plugged into a computer that has set it up. */
bool usb_direct_plugged(void);
/* On USB power (a computer or a charger): the screen's "Plugged in", and
 * no deep sleep. ZMK's own check isn't built for a dongle peripheral. */
bool usb_direct_powered(void);
/* USB's state, from usb_enable() (deck.c starts USB). */
void usb_direct_status(enum usb_dc_status_code status, const uint8_t *param);
/* For ble_direct.c: decide again (its computer came or went), the reports'
 * layout, and the scroll resolution its computer set. */
void usb_direct_recheck(void);
extern const uint8_t usb_direct_report_desc[];
extern const size_t usb_direct_report_desc_len;
void usb_direct_set_res(enum nexus_out out, uint8_t res);
uint8_t usb_direct_res(enum nexus_out out);
#else
static inline enum nexus_out usb_direct_out(void) {
    return OUT_DONGLE;
}
static inline void usb_direct_choose(enum nexus_out choice) {
    (void)choice;
}
static inline enum nexus_out usb_direct_choice(void) {
    return OUT_DONGLE;
}
static inline bool usb_direct_plugged(void) {
    return false;
}
static inline bool usb_direct_powered(void) {
    return false;
}
#endif
