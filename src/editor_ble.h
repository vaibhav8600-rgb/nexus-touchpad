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

/* Why the window closed, or why it is still waiting, for the screen. */
enum editor_ble_why {
    EDITOR_BLE_WHY_NONE,
    EDITOR_BLE_WHY_STOPPED, /* Stop on the glass */
    EDITOR_BLE_WHY_TIMEOUT, /* two minutes, no computer */
    EDITOR_BLE_WHY_IDLE,    /* a computer said nothing for two minutes */
    EDITOR_BLE_WHY_CODE,    /* three wrong codes */
    EDITOR_BLE_WHY_DONGLE,  /* the dongle's link went */
    EDITOR_BLE_WHY_DONE,    /* an unlocked computer left */
    EDITOR_BLE_WHY_FAILED,  /* advertising wouldn't start again */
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
enum editor_ble_why editor_ble_why(void);
/* Computers that connected and left without unlocking, this window. */
uint8_t editor_ble_drops(void);
/* A computer couldn't encrypt with a key the touchpad doesn't have: it was
 * paired with this touchpad before (on its own, over Bluetooth) and must
 * forget it. */
bool editor_ble_old_pairing(void);
#endif
