/* The shortcut editor over Bluetooth (editor_ble.c), for the screen. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum editor_ble_state {
    EDITOR_BLE_OFF,       /* closed */
    EDITOR_BLE_WAITING,   /* advertising, showing the code */
    EDITOR_BLE_CONNECTED, /* a computer, not unlocked yet */
    EDITOR_BLE_EDITING,   /* unlocked */
};

#ifdef CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE
/* Open the window (two minutes, a new code): 0, or -ENOTCONN without the
 * dongle, or Bluetooth's error. */
int editor_ble_open(void);
void editor_ble_close(void);
enum editor_ble_state editor_ble_state(void);
uint32_t editor_ble_code(void);
/* The dongle's link is up (ZMK's own flag is wrong after a computer left). */
bool editor_ble_dongle_up(void);
#endif
