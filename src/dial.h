/*
 * The jog dial: a shortcut pad page, a ring turned with one finger. Scroll,
 * Tabs, Volume and Zoom; tap its centre to change.
 *
 * Angles are in 1/1024 of a turn, clockwise from 12 o'clock (y grows
 * downwards, as on the glass), integer only. The maths here is plain C,
 * tested on the host (tests/gestures_test.c).
 *
 * DIAL_KEYS is read by tools/gen_deck_dtsi.py too (the dongle binds each code
 * to the same key): keep one F(...) per line.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* F(name, ZMK key): tapped once per click. Keys are ZMK's
 * (dt-bindings/zmk/keys.h): only keys.c expands them. */
#define DIAL_KEYS(F)                                                                           \
    F(TAB_NEXT, LC(TAB))                                                                       \
    F(TAB_PREV, LC(LS(TAB)))                                                                   \
    F(VOL_UP, C_VOL_UP)                                                                        \
    F(VOL_DOWN, C_VOL_DN)

#define DIAL_ENUM(name, key) DIAL_##name,
enum dial_key { DIAL_KEYS(DIAL_ENUM) DIAL_KEY_COUNT };
#undef DIAL_ENUM

/* To the dongle: input key codes below the shortcut pad's 0x2c0. */
#define DIAL_CODE_BASE 0x2a0
#define DIAL_CODE(k) (DIAL_CODE_BASE + (k))

/* Tap a dial key, on the shortcut pad's key thread: returns at once. */
void dial_key(enum dial_key k);
/* Scroll by v sixteenths of a notch (positive: up), from any thread. */
void trackpad_dial_wheel(int16_t v);
/* Hold Ctrl (as the pinch does) while the dial zooms. */
void trackpad_dial_ctrl(bool held);

#define DIAL_TURN 1024

/* The angle of (dx, dy) from the centre, 0-1023, within ~0.5 degree. */
static inline int dial_angle(int dx, int dy) {
    int x = dx, y = -dy; /* y up */
    int ax = abs(x), ay = abs(y);

    if (!ax && !ay) {
        return 0;
    }
    /* atan of t = min/max, t in 256ths, in 1024ths of a turn:
     * 128 t + 40 t (1 - t), off by under 0.6 degree. */
    int t = (ax < ay ? ax : ay) * 256 / (ax > ay ? ax : ay);
    int a = (128 * t + 40 * t * (256 - t) / 256) / 256;
    int o = ay >= ax ? a : 256 - a; /* from the y axis */

    if (x >= 0) {
        return y >= 0 ? o : 512 - o;
    }
    return y < 0 ? 512 + o : (1024 - o) & (DIAL_TURN - 1);
}

/* From angle a to b the short way round: -512..511, clockwise positive. */
static inline int dial_delta(int a, int b) {
    int d = (b - a) & (DIAL_TURN - 1);

    return d >= 512 ? d - DIAL_TURN : d;
}

/* sin of angle a, times 4096. */
static inline int dial_sin(int a) {
    static const int16_t q[65] = {
        0,    101,  201,  301,  401,  501,  601,  700,  799,  897,  995,  1092, 1189,
        1285, 1380, 1474, 1567, 1660, 1751, 1842, 1931, 2019, 2106, 2191, 2276, 2359,
        2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035, 3102, 3166, 3229, 3290,
        3349, 3406, 3461, 3513, 3564, 3612, 3659, 3703, 3745, 3784, 3822, 3857, 3889,
        3920, 3948, 3973, 3996, 4017, 4036, 4052, 4065, 4076, 4085, 4091, 4095, 4096};
    int f, s;

    a &= DIAL_TURN - 1;
    f = a & 255;
    if (a & 256) {
        f = 256 - f; /* the second and fourth quarters run back */
    }
    s = f >= 256 ? q[64] : q[f >> 2] + (q[(f >> 2) + 1] - q[f >> 2]) * (f & 3) / 4;
    return a & 512 ? -s : s;
}

/* The point at angle a, r16 / 16 px from (cx16, cy16), in 1/16 px. */
static inline void dial_point(int a, int r16, int cx16, int cy16, int *x16, int *y16) {
    *x16 = cx16 + r16 * dial_sin(a) / 4096;
    *y16 = cy16 - r16 * dial_sin(a + 256) / 4096;
}
