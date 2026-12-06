/* Screen UI hooks for the trackpad driver. No-ops when the UI is off. */
#pragma once

#include <stdint.h>

#ifdef CONFIG_NEXUS_TOUCHPAD_UI
/* A finger is down: backlight to full, restart the idle timer. */
void ui_activity(void);
/* Soft buttons held now (GESTURE_BTN_* mask): redraw the ones that changed. */
void ui_buttons(uint8_t mask);
#else
static inline void ui_activity(void) {}
static inline void ui_buttons(uint8_t mask) { (void)mask; }
#endif
