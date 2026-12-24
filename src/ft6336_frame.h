/*
 * FT6336U touch frame parsing and finger tracking. Pure C so
 * tests/gestures_test.c can feed it bad frames.
 *
 * A frame is the 13 bytes from TD_STATUS (0x02): the point count, then for
 * each of two points XH XL YH YL WEIGHT MISC (P2's MISC is the 13th byte).
 * XH bits 7-6 are the event (0 down, 1 lift, 2 contact), YH bits 7-4 the
 * touch ID, MISC bits 7-4 the touch area.
 */
#pragma once

#include <stdint.h>

#define FT6336_FRAME_LEN 13
#define FT6336_EVENT_LIFT_UP 1
#define FT6336_ID_INVALID 0x0F

struct ft_point {
    int16_t x, y;
    uint8_t id;
    uint8_t weight, area; /* how hard and how big: a merged pair reads larger */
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
        pts[n].weight = p[4];
        pts[n].area = p[5] >> 4;
        n++;
    }
    return n;
}

/*
 * A ghost report. A self-capacitive panel sees rows and columns, so two
 * fingers at (x1, y1) and (x2, y2) also light the crossings (x1, y2) and
 * (x2, y1), and now and then the chip reports one: recorded as two points
 * sharing an exact x or y, like (306,397) (306,270) or (205,105) twice.
 * Real fingers almost never do (5 of 1266 two-point reports, all ghosts).
 */
static inline int ft6336_ghost(uint8_t n, const struct ft_point *pts) {
    return n == 2 && (pts[0].x == pts[1].x || pts[0].y == pts[1].y);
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

/*
 * A touch nobody made. With no hand near, this panel now and then reports one
 * point for a single scan (13 ms), at the same few places: recorded 14 times
 * round (416,149) and (117,156) on its side, mostly half a minute or more
 * apart. They opened the music screen from the dashboard, and can click. A light tap
 * can be as short, so only one out of the blue is dropped: a touch with none
 * in the last 1.5 s before it waits for its second scan. A tap lost to this
 * works the second time.
 */
#define FT6336_LONE_MS 1500
#define FT6336_TWO_SCANS_MS 20

struct ft_lone {
    struct ft_point at;
    uint32_t down_t, seen_t; /* when it landed; when a finger was last down */
    uint8_t held;            /* waiting for its second scan */
};

/* A frame with n fingers: true to leave it out for now. */
static inline int ft6336_lone(struct ft_lone *l, uint8_t n, const struct ft_point *pts,
                              uint32_t now) {
    if (n == 0) {
        if (l->held) {
            l->held = 0; /* gone after one scan: never was */
            l->seen_t = now;
        }
        return 0;
    }
    if (now - l->seen_t >= FT6336_LONE_MS) {
        if (!l->held) {
            l->held = 1;
            l->at = pts[0];
            l->down_t = now;
            return 1;
        }
        if (now - l->down_t < FT6336_TWO_SCANS_MS && ft6336_same(n, pts, 1, &l->at)) {
            return 1; /* the same scan, read again */
        }
    }
    l->held = 0;
    l->seen_t = now;
    return 0;
}

/*
 * Finger tracking. With two fingers down, the FT6336U reports both in only
 * about one report in four (measured on this panel): the rest report one
 * finger, and which one alternates. Its own IDs can also swap. So the
 * tracker remembers where each finger (ID 0 and 1) was last seen and gives
 * every point the ID of the nearer one: fingers move a few px per report
 * and never trade places. A second ID is only made when the chip reports
 * two points at once, so one finger moving fast never becomes two.
 */
struct ft_track {
    struct ft_point pos[2]; /* last seen, by ID */
    uint8_t known;          /* bit per ID seen this touch */
};

static inline int32_t ft6336_dist2(const struct ft_point *a, const struct ft_point *b) {
    int32_t dx = a->x - b->x, dy = a->y - b->y;

    return dx * dx + dy * dy;
}

static inline void ft6336_track(struct ft_track *t, uint8_t n, struct ft_point *pts) {
    if (n == 0) {
        t->known = 0;
        return;
    }
    if (!t->known) {
        /* A new touch: number the fingers as they come. */
        for (int i = 0; i < n; i++) {
            pts[i].id = i;
        }
    } else if (n == 1) {
        /* One point: the nearer of the fingers seen so far, or the only one. */
        if (t->known == 3) {
            pts[0].id = ft6336_dist2(&pts[0], &t->pos[1]) < ft6336_dist2(&pts[0], &t->pos[0]);
        } else {
            pts[0].id = t->known == 2;
        }
    } else if (t->known == 3) {
        /* Two points, two fingers known: the pairing that moves them least. */
        int32_t same = ft6336_dist2(&pts[0], &t->pos[0]) + ft6336_dist2(&pts[1], &t->pos[1]);
        int32_t swap = ft6336_dist2(&pts[0], &t->pos[1]) + ft6336_dist2(&pts[1], &t->pos[0]);

        pts[0].id = swap < same;
        pts[1].id = !pts[0].id;
    } else {
        /* A second finger: the point nearer the known one keeps its ID. */
        uint8_t k = t->known == 2;
        int near1 = ft6336_dist2(&pts[1], &t->pos[k]) < ft6336_dist2(&pts[0], &t->pos[k]);

        pts[near1].id = k;
        pts[!near1].id = !k;
    }
    for (int i = 0; i < n; i++) {
        t->pos[pts[i].id] = pts[i];
        t->known |= 1 << pts[i].id;
    }
}
