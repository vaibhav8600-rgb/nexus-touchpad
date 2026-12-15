/*
 * Preferences the Settings page changes (ui.c keeps them in settings); the
 * trackpad reads them on every report, so a change applies at once. They
 * start at the Kconfig values.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define PREF_SPEED_MIN 50
#define PREF_SPEED_MAX 400
#define PREF_SCROLL_MIN 8 /* px per notch: lower is faster */
#define PREF_SCROLL_MAX 40

struct nexus_prefs {
    uint16_t speed;    /* pointer counts per 100 px of a slow finger */
    uint8_t scroll_px; /* finger travel per wheel notch */
    bool natural;      /* content follows the fingers */
    bool tap_to_click;
};

extern struct nexus_prefs nexus_prefs;

/* Left-handed: the scroll strip on the right edge. Kept apart from
 * nexus_prefs so the saved preferences keep their size and meaning. */
extern bool nexus_left_handed;

/* Palm guard (layout.h): ignore touches that land on the bottom edge. Saved
 * on its own too. */
extern bool nexus_palm_guard;

/* Smooth motion (trackpad.c): two thirds of each report now, a third with the next. */
extern bool nexus_smooth_motion;
