/*
 * FT6336U touch frame parsing. Pure C so tests/gestures_test.c can feed it
 * bad frames.
 *
 * A frame is the 11 bytes from TD_STATUS (0x02): the point count, then for
 * each of two points XH XL YH YL WEIGHT MISC (P2 has no WEIGHT/MISC read).
 * XH bits 7-6 are the event (0 down, 1 lift, 2 contact), YH bits 7-4 the
 * touch ID.
 */
#pragma once

#include <stdint.h>

#define FT6336_FRAME_LEN 11
#define FT6336_EVENT_LIFT_UP 1
#define FT6336_ID_INVALID 0x0F

struct ft_point {
    int16_t x, y;
    uint8_t id;
};

/*
 * The fingers really down in a frame, into pts (room for two). Skips
 * lifted points and invalid IDs, and treats a count over two as garbage:
 * the chip can only track two, and noise there would jump the pointer.
 */
static inline uint8_t ft6336_parse(const uint8_t *buf, struct ft_point *pts) {
    uint8_t points = buf[0] & 0x0F;
    uint8_t n = 0;

    if (points > 2) {
        return 0;
    }
    for (int i = 0; i < points; i++) {
        const uint8_t *p = &buf[1 + 6 * i];
        uint8_t id = p[2] >> 4;

        if ((p[0] >> 6) == FT6336_EVENT_LIFT_UP || id == FT6336_ID_INVALID) {
            continue;
        }
        pts[n].x = ((p[0] & 0x0F) << 8) | p[1];
        pts[n].y = ((p[2] & 0x0F) << 8) | p[3];
        pts[n].id = id;
        n++;
    }
    return n;
}

/* Same fingers at the same places: the chip has not reported anything new. */
static inline int ft6336_same(uint8_t n, const struct ft_point *a, uint8_t m,
                              const struct ft_point *b) {
    if (n != m) {
        return 0;
    }
    for (int i = 0; i < n; i++) {
        if (a[i].x != b[i].x || a[i].y != b[i].y || a[i].id != b[i].id) {
            return 0;
        }
    }
    return 1;
}
