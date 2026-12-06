/* Screen UI hook for the trackpad driver. No-op when the UI is off. */
#pragma once

#ifdef CONFIG_NEXUS_TOUCHPAD_UI
/* A finger is down: backlight to full, restart the idle timer. */
void ui_activity(void);
#else
static inline void ui_activity(void) {}
#endif
