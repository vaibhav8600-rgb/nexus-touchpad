/* Screen UI hooks for the trackpad driver. No-ops when the UI is off. */
#pragma once

#include <stdbool.h>

#include "gestures.h"

#ifdef CONFIG_NEXUS_TOUCHPAD_UI
/* A finger is down: backlight to full, restart the idle timer. */
void ui_activity(void);
/* What the touch is doing: shown as a label in the status bar. */
void ui_mode(enum gesture_mode mode);
/* A finger is scrolling on the strip: it lights up. */
void ui_strip(bool active);
#else
static inline void ui_activity(void) {}
static inline void ui_mode(enum gesture_mode mode) { (void)mode; }
static inline void ui_strip(bool active) { (void)active; }
#endif
