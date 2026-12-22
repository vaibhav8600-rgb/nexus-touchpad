/* Screen UI hooks for the trackpad driver. No-ops when the UI is off. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gestures.h"

/* Who the touchpad talks to. On its own it is the computer's Bluetooth or
 * USB device (ZMK's endpoints, profiles, HID). As a NEXUS dongle peripheral
 * (CONFIG_NEXUS_TOUCHPAD_DONGLE) the dongle is its only link, and none of
 * that is built. */
#define NEXUS_DONGLE IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_DONGLE)
#define NEXUS_HOST_BLE (IS_ENABLED(CONFIG_ZMK_BLE) && !NEXUS_DONGLE)

enum ui_touch { UI_DOWN, UI_MOVE, UI_UP };

#ifdef CONFIG_NEXUS_TOUCHPAD_UI
/* A finger is down: backlight to full, restart the idle timer. True if the
 * screen was off: that touch should only wake it. */
bool ui_activity(void);
/* What the touch is doing: shown in the pill at the top. */
void ui_mode(enum gesture_mode mode);
/* A finger is scrolling on the strip: it lights up. */
void ui_strip(bool active);
/* The control center: open it, and whether it is open. */
void ui_panel_show(void);
bool ui_panel_shown(void);
/* The shortcut pad, pulled down from the top left corner. Its touches go
 * through ui_panel_touch, as the control center's do. */
void ui_deck_show(void);
/* A finger (touch ID id) that landed while it was open: taps, the
 * brightness slider, the game pad's buttons. Every such finger comes here;
 * only the game pad uses more than the first. x and y are ignored on UI_UP. */
void ui_panel_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y);
/* The shortcut pages were edited: the UI takes them in (deck_take_staged)
 * and redraws, between its own draws. */
void ui_deck_changed(void);
/* The Bluetooth editor's window changed (editor_ble.c): its screen redraws. */
void ui_link_changed(void);
/* Who the touchpad talks to changed (usb_direct.c): the status redraws. */
void ui_status_changed(void);
/* The song or the app on the dongle's computer changed (host_info.c). */
void ui_host_changed(void);
#else
static inline bool ui_activity(void) { return false; }
static inline void ui_mode(enum gesture_mode mode) { (void)mode; }
static inline void ui_strip(bool active) { (void)active; }
static inline void ui_panel_show(void) {}
static inline bool ui_panel_shown(void) { return false; }
static inline void ui_deck_show(void) {}
static inline void ui_deck_changed(void) {}
static inline void ui_link_changed(void) {}
static inline void ui_status_changed(void) {}
static inline void ui_host_changed(void) {}
static inline void ui_panel_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    (void)id;
    (void)phase;
    (void)x;
    (void)y;
}
#endif
