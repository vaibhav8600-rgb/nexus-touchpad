/* Bluetooth direct (ble_direct.c): the touchpad paired with a computer as a
 * Bluetooth mouse and keyboard of its own, beside the dongle's link. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct bt_conn;

enum ble_direct_state {
    BLE_DIRECT_OFF,       /* not chosen */
    BLE_DIRECT_PAIRING,   /* advertising, no computer paired yet */
    BLE_DIRECT_WAITING,   /* advertising for the paired computer */
    BLE_DIRECT_CONNECTED, /* its computer is there */
    BLE_DIRECT_FAILED,    /* couldn't advertise: ble_direct_error() */
};

#ifdef CONFIG_NEXUS_TOUCHPAD_BLE_DIRECT
#define NEXUS_BLE_DIRECT 1
/* Chosen on the Output tile (usb_direct.c) or not. */
void ble_direct_enable(bool on);
/* Its computer is connected, encrypted and listening. */
bool ble_direct_ready(void);
/* One of usb_direct.c's reports (its first byte the report ID). */
int ble_direct_send(const uint8_t *report, size_t len);
/* Forget the paired computer: the next one can pair. */
void ble_direct_forget(void);
enum ble_direct_state ble_direct_state(void);
int ble_direct_error(void);
/* For the pairing guard (editor_ble.c): only an unpaired, chosen
 * touchpad pairs a computer; the dongle's identity always may. */
bool ble_direct_may_pair(struct bt_conn *conn);
#else
#define NEXUS_BLE_DIRECT 0
static inline void ble_direct_enable(bool on) {
    (void)on;
}
static inline bool ble_direct_ready(void) {
    return false;
}
static inline int ble_direct_send(const uint8_t *report, size_t len) {
    (void)report;
    (void)len;
    return -1;
}
static inline void ble_direct_forget(void) {}
static inline enum ble_direct_state ble_direct_state(void) {
    return BLE_DIRECT_OFF;
}
static inline int ble_direct_error(void) {
    return 0;
}
static inline bool ble_direct_may_pair(struct bt_conn *conn) {
    (void)conn;
    return true;
}
#endif
