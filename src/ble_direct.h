/* Bluetooth direct (ble_direct.c): the touchpad paired with computers (or
 * a TV) as a Bluetooth mouse and keyboard of its own, beside the dongle's
 * link. Five profiles, one computer each; one in use at a time. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct bt_conn;

#define BLE_DIRECT_PROFILES 5

enum ble_direct_state {
    BLE_DIRECT_OFF,       /* not chosen */
    BLE_DIRECT_PAIRING,   /* advertising, no computer paired yet */
    BLE_DIRECT_WAITING,   /* advertising for the paired computer */
    BLE_DIRECT_CONNECTED, /* its computer is there */
    BLE_DIRECT_FAILED,    /* couldn't advertise: ble_direct_error() */
    BLE_DIRECT_CLOSED,    /* no computer, its pairing window shut: choose it again */
};

#ifdef CONFIG_NEXUS_TOUCHPAD_BLE_DIRECT
#define NEXUS_BLE_DIRECT 1
/* Chosen on the Output screen (usb_direct.c) or not. */
void ble_direct_enable(bool on);
/* Its computer is connected, encrypted and listening. */
bool ble_direct_ready(void);
/* One of usb_direct.c's reports (its first byte the report ID). */
int ble_direct_send(const uint8_t *report, size_t len);
/* The profile in use (0 to BLE_DIRECT_PROFILES - 1): choosing another
 * drops the computer of the one before; choosing it again opens its
 * pairing window again. */
void ble_direct_set_profile(int profile);
int ble_direct_profile(void);
/* A computer is paired on profile. */
bool ble_direct_paired(int profile);
/* Forget profile's computer: the next one can pair there. */
void ble_direct_forget(int profile);
enum ble_direct_state ble_direct_state(void);
int ble_direct_error(void);
/* For the pairing guard (editor_ble.c): only the profile in use pairs,
 * and only while it has no computer; the dongle's identity always may. */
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
static inline void ble_direct_set_profile(int profile) {
    (void)profile;
}
static inline int ble_direct_profile(void) {
    return 0;
}
static inline bool ble_direct_paired(int profile) {
    (void)profile;
    return false;
}
static inline void ble_direct_forget(int profile) {
    (void)profile;
}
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
