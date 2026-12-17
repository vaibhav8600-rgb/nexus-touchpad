/*
 * Pointer shaping between the gesture engine and the gain: the finger's own
 * speed for acceleration, a stroke's held-back start paced out, and the
 * chip's 1 px noise kept from shivering the pointer. Plain C, tested on the
 * host (tests/gestures_test.c).
 *
 * Replayed strokes from probe logs (2026-12-15): the old gain went by each
 * report's size, per axis. The chip's steps come in lumps (2, 3, 7 px at a
 * steady hand) and the 60 ms second-finger wait came out in one report, so
 * a stroke started with a leap ~10x a normal step, diagonals bent ~3 deg,
 * and 1 px back-and-forth noise moved the pointer 2 counts at a time.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

struct pointer_shape {
    uint32_t speed;           /* finger speed, 1/100 px per 10 ms, over two reports */
    int16_t carry_x, carry_y; /* a stroke's held-back start still to go, touch px */
    int16_t turn_x, turn_y;   /* a 1 px turn waiting for the next report */
    int8_t dir_x, dir_y;      /* the way each axis last moved: -1, 0, 1 */
};

/*
 * Acceleration level, 1/100 px per 10 ms, from the finger's own step this
 * report (0 when it didn't point) averaged with the last: one level for
 * both axes, so the direction holds. Less half a px/10 ms, it matches the
 * old per-report level at a steady speed. dt: ms since the last report.
 *
 * One report counts for at most twice the recent speed (or 7.5 px/10 ms):
 * the chip's catch-up after a stall (4, 17, 2 px) still moves in full, but
 * no longer spikes the gain. Four probe logs: biggest leap 486 -> 101
 * counts, steady speed 99%.
 */
#define POINTER_SPEED_FLOOR 750

static inline int32_t pointer_accel(struct pointer_shape *s, uint16_t step, uint32_t dt,
                                    int32_t cap_px) {
    uint32_t now = (uint32_t)step * 1000 / (dt ? dt : 1);
    uint32_t lim = s->speed * 2 > POINTER_SPEED_FLOOR ? s->speed * 2 : POINTER_SPEED_FLOOR;

    s->speed = (s->speed + (now < lim ? now : lim)) / 2;

    int32_t a = (int32_t)s->speed - 50;

    return a < 0 ? 0 : a > cap_px * 100 ? cap_px * 100 : a;
}

/*
 * The movement held back at a stroke's start goes out over a few reports,
 * at most 1.5 of the finger's steps each, not in one leap; a steady stroke
 * passes untouched. flush: everything left goes now (a lift, a drag's
 * release).
 */
static inline void pointer_pace(struct pointer_shape *s, int16_t *dx, int16_t *dy, uint16_t step,
                                bool flush) {
    int32_t cx = s->carry_x + *dx, cy = s->carry_y + *dy;
    int32_t len = abs(cx) > abs(cy) ? abs(cx) : abs(cy), lim = step * 3 / 2 + 2;

    if (!flush && len > lim) {
        cx = cx * lim / len;
        cy = cy * lim / len;
    }
    s->carry_x = (int16_t)(s->carry_x + *dx - cx); /* touch px: a few hundred at most */
    s->carry_y = (int16_t)(s->carry_y + *dy - cy);
    *dx = (int16_t)cx;
    *dy = (int16_t)cy;
}

/* A 1 px turn waits for the next report, which either confirms it or
 * cancels it out: the chip's +-1 px noise no longer shivers the pointer. */
static inline int16_t pointer_turn(int16_t d, int16_t *held, int8_t *dir) {
    d += *held;
    *held = 0;
    if (d && *dir && (d > 0) != (*dir > 0) && abs(d) <= 1) {
        *held = d;
        return 0;
    }
    if (d) {
        *dir = d > 0 ? 1 : -1;
    }
    return d;
}

/* A scroll or pinch took over: what the pointer still had to go is dropped,
 * so the pointer stays put under the scroll, as it did before. */
static inline void pointer_drop(struct pointer_shape *s) {
    s->carry_x = s->carry_y = s->turn_x = s->turn_y = 0;
}
