#include "gestures.h"

#include <stdlib.h>
#include <string.h>

static bool further_than(struct gesture_point a, struct gesture_point b, int px) {
    int32_t dx = a.x - b.x, dy = a.y - b.y;

    return dx * dx + dy * dy > px * px;
}

static int32_t isqrt(int32_t v) {
    int32_t r = 0, b = 1 << 30;

    while (b > v) {
        b >>= 2;
    }
    while (b) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else {
            r >>= 1;
        }
        b >>= 2;
    }
    return r;
}

static int16_t gap_of(struct gesture_point a, struct gesture_point b) {
    int32_t dx = a.x - b.x, dy = a.y - b.y;

    return isqrt(dx * dx + dy * dy);
}

/* t is at or past the deadline, wrap-safe. */
static bool reached(uint32_t t, uint32_t deadline) {
    return (int32_t)(t - deadline) >= 0;
}

/* Size of one step, px: the larger of its two axes. */
static uint16_t step_of(int32_t dx, int32_t dy) {
    int32_t a = labs(dx), b = labs(dy);

    return a > b ? a : b;
}

/* b carries on from a: the same way within ~27 degrees, and past a tap's
 * wander. A flick does, even slowing down; a merge stays put, a ghost comes
 * back. */
static bool carries_on(int32_t ax, int32_t ay, int32_t bx, int32_t by) {
    int32_t dot = ax * bx + ay * by, cross = ax * by - ay * bx;

    return dot > 0 && 2 * labs(cross) <= dot && step_of(bx, by) > GESTURE_SLOP_PX;
}

static void let_go(struct gestures *g, struct gesture_out *out) {
    if (g->tap_held) {
        g->tap_held = false;
        out->release |= GESTURE_BTN_LEFT;
    }
}

void gestures_init(struct gestures *g, const struct gesture_cfg *cfg) {
    memset(g, 0, sizeof(*g));
    g->cfg = *cfg;
}

enum gesture_mode gestures_mode(const struct gestures *g) {
    if (g->pinching) {
        return MODE_ZOOM;
    }
    if (g->scrolling || g->gliding) {
        return MODE_SCROLL;
    }
    if (g->dragging) {
        return MODE_DRAG;
    }
    return g->touching ? MODE_POINT : MODE_IDLE;
}

/*
 * mover has moved and still hasn't: still is resting. Only once the pair has
 * been down GESTURE_REST_MS (a scrolling finger may start late) and while
 * still keeps being reported (one that vanished was merged, not resting).
 */
static bool rests(const struct gestures *g, const struct gesture_finger *mover,
                  const struct gesture_finger *still, uint32_t t) {
    if (t - g->pair_t < GESTURE_REST_MS || t - still->t > GESTURE_LOST_MS) {
        return false;
    }
    return (further_than(mover->pos, mover->from, GESTURE_REST_PX) &&
            !further_than(still->pos, still->from, GESTURE_SLOP_PX)) ||
           further_than(mover->pos, mover->from, 6 * GESTURE_REST_PX);
}

/* A second finger joined: from here on, watch what both do. */
static void pair_up(struct gestures *g, uint32_t t) {
    g->pair = PAIR_UNDECIDED;
    g->pair_t = t;
    g->f[0].from = g->f[0].pos;
    g->f[1].from = g->f[1].pos;
    g->fingers = 2;
    if (t - g->start_t < GESTURE_SETTLE_MS) {
        g->pend_dx = g->pend_dy = 0; /* likely the start of a two-finger gesture */
    }
}

static void touch_down(struct gestures *g, uint8_t n, const struct gesture_point *pts,
                       uint32_t t, struct gesture_out *out) {
    g->touching = true;
    g->moved = false;
    g->dragging = false;
    g->scrolling = false;
    g->pinching = false;
    g->gliding = false; /* a finger on the glass catches a coasting scroll */
    g->pair = PAIR_NONE;
    g->last_step = 0;
    g->start_t = t;
    g->fingers = 1;
    g->primary = pts[0].id & 1;
    g->start = g->ref = pts[0];
    g->pend_dx = g->pend_dy = 0;
    g->leap_dx = g->leap_dy = 0;
    memset(g->f, 0, sizeof(g->f));
    for (int i = 0; i < n; i++) {
        struct gesture_finger *f = &g->f[pts[i].id & 1];

        f->pos = f->from = pts[i];
        f->t = t;
        f->seen = true;
    }
    if (n == 2) {
        pair_up(g, t);
    }
    g->drag_armed = g->tap_held && n == 1 && !reached(t, g->tap_deadline) &&
                    !further_than(pts[0], g->last_tap, GESTURE_DOUBLE_PX);
    if (!g->drag_armed) {
        let_go(g, out); /* too late, too far, or two fingers: the tap was a click */
    }
}

static void touch_up(struct gestures *g, uint32_t t, struct gesture_out *out) {
    uint32_t held = t - g->start_t;

    g->touching = false;

    if (g->pinching) {
        g->pinching = false;
        out->release |= GESTURE_BTN_ZOOM;
        return;
    }
    if (g->scrolling) {
        g->scrolling = false;
        /* Still moving when the fingers came off: let it coast. */
        if (g->cfg.momentum && t - g->scroll_t <= GESTURE_GLIDE_FRESH_MS &&
            step_of(g->vx, g->vy) >= GESTURE_GLIDE_MIN_V) {
            g->gliding = true;
            g->glide_t = t;
            g->glide_rx = g->glide_ry = 0;
        }
        return;
    }

    /* Pointer movement still held back: send it, unless a second finger
     * never showed what it was doing and nothing moved (a two-finger tap).
     * A pointer move beside a finger that stayed still is sent too. */
    if (g->pair != PAIR_UNDECIDED ||
        (g->moved && !further_than(g->f[g->primary ^ 1].pos, g->f[g->primary ^ 1].from,
                                   GESTURE_SLOP_PX))) {
        out->dx = g->pend_dx;
        out->dy = g->pend_dy;
    }
    g->pend_dx = g->pend_dy = 0;

    if (g->dragging) {
        g->dragging = false;
        let_go(g, out);
        return;
    }
    if (g->moved) {
        let_go(g, out);
        return;
    }
    if (g->fingers == 1) {
        if (g->cfg.long_press_right && held >= GESTURE_LONG_MS) {
            let_go(g, out);
            out->click |= GESTURE_BTN_RIGHT;
        } else if (g->cfg.tap_to_click && held < GESTURE_TAP_MS) {
            if (g->tap_held) {
                /* Second tap: finish the first click, then a second one. */
                let_go(g, out);
                out->click |= GESTURE_BTN_LEFT;
            } else {
                g->tap_held = true;
                g->tap_deadline = t + GESTURE_DOUBLE_MS;
                g->last_tap = g->ref;
                out->press |= GESTURE_BTN_LEFT;
            }
        } else {
            let_go(g, out);
        }
        return;
    }
    let_go(g, out);
    if (held < GESTURE_MULTI_TAP_MS) {
        out->click |= GESTURE_BTN_RIGHT; /* two-finger tap */
    }
}

/* Coast: whole steps since the last one, slowing each step. */
static void glide(struct gestures *g, uint32_t t, struct gesture_out *out) {
    while (g->gliding && t - g->glide_t >= GESTURE_GLIDE_STEP_MS) {
        g->glide_t += GESTURE_GLIDE_STEP_MS;
        g->glide_rx += g->vx * GESTURE_GLIDE_STEP_MS;
        g->glide_ry += g->vy * GESTURE_GLIDE_STEP_MS;
        out->sx += g->glide_rx / 256;
        out->sy += g->glide_ry / 256;
        g->glide_rx %= 256;
        g->glide_ry %= 256;
        g->vx = g->vx * GESTURE_GLIDE_KEEP / 256;
        g->vy = g->vy * GESTURE_GLIDE_KEEP / 256;
        if (step_of(g->vx, g->vy) < GESTURE_GLIDE_STOP_V) {
            g->gliding = false;
        }
    }
}

/*
 * The scroll follows the average movement of the fingers still down (seen
 * within GESTURE_LOST_MS), each at its last known position. A finger the
 * chip skipped this report counts as still; its movement arrives when it is
 * reported again. When the set of fingers changes, re-anchor: no jump.
 */
static uint8_t scroll_fingers(const struct gestures *g, uint32_t t, int32_t *sx, int32_t *sy) {
    uint8_t mask = 0;

    *sx = *sy = 0;
    for (int i = 0; i < 2; i++) {
        const struct gesture_finger *f = &g->f[i];

        if (f->seen && t - f->t <= GESTURE_LOST_MS) {
            mask |= 1 << i;
            *sx += f->pos.x - f->from.x;
            *sy += f->pos.y - f->from.y;
        }
    }
    return mask;
}

static void scroll_anchor(struct gestures *g, uint32_t t) {
    g->s_active = scroll_fingers(g, t, &g->s_sumx, &g->s_sumy);
    g->s_rx = g->s_ry = 0;
}

static void start_scroll(struct gestures *g, int32_t ax, int32_t ay, uint32_t t,
                         struct gesture_out *out) {
    g->scrolling = true;
    g->moved = true;
    g->drag_armed = g->dragging = false;
    g->pend_dx = g->pend_dy = 0; /* the first finger's start was the scroll */
    g->vx = g->vy = 0;
    g->scroll_t = t;
    scroll_anchor(g, t);
    /* Lock to the axis the scroll starts on, unless it starts diagonal. */
    ax = labs(ax);
    ay = labs(ay);
    g->axis = ay >= 2 * ax ? AXIS_Y : ax >= 2 * ay ? AXIS_X : AXIS_FREE;
    let_go(g, out);
}

static void scroll_step(struct gestures *g, uint32_t t, struct gesture_out *out) {
    int32_t sumx, sumy;
    uint8_t mask = scroll_fingers(g, t, &sumx, &sumy);
    int cnt = (mask & 1) + (mask >> 1);

    if (mask != g->s_active || !cnt) {
        scroll_anchor(g, t);
        g->scroll_t = t;
        return;
    }

    g->s_rx += sumx - g->s_sumx;
    g->s_ry += sumy - g->s_sumy;
    g->s_sumx = sumx;
    g->s_sumy = sumy;

    int32_t dx = g->s_rx / cnt, dy = g->s_ry / cnt;

    g->s_rx -= dx * cnt;
    g->s_ry -= dy * cnt;
    if (g->axis == AXIS_Y) {
        dx = 0;
    } else if (g->axis == AXIS_X) {
        dy = 0;
    }
    out->sx = dx;
    out->sy = dy;

    uint32_t dt = t - g->scroll_t;

    if (dt > 0 && dt < 100) {
        /* Average with the last estimate: one lumpy report can't fling it. */
        g->vx = (g->vx + dx * 256 / (int32_t)dt) / 2;
        g->vy = (g->vy + dy * 256 / (int32_t)dt) / 2;
    } else {
        g->vx = g->vy = 0;
    }
    g->scroll_t = t;
}

static void start_pinch(struct gestures *g, struct gesture_out *out) {
    g->pinching = true;
    g->moved = true;
    g->drag_armed = g->dragging = false;
    g->pend_dx = g->pend_dy = 0;
    g->gap = gap_of(g->f[0].pos, g->f[1].pos);
    let_go(g, out);
    out->press |= GESTURE_BTN_ZOOM;
}

/* Pinching: the change in the gap between the fingers' last positions. */
static void pinch_step(struct gestures *g, struct gesture_out *out) {
    int16_t gap = gap_of(g->f[0].pos, g->f[1].pos);

    out->zoom = gap - g->gap;
    g->gap = gap;
}

void gestures_update(struct gestures *g, uint8_t n, const struct gesture_point *pts, uint32_t t,
                     struct gesture_out *out) {
    memset(out, 0, sizeof(*out));

    if (n == 0) {
        if (g->touching) {
            touch_up(g, t, out);
        } else if (g->tap_held && reached(t, g->tap_deadline)) {
            let_go(g, out);
        }
        glide(g, t, out);
        if (g->gliding) {
            out->wake_ms = GESTURE_GLIDE_STEP_MS;
        } else if (g->tap_held) {
            out->wake_ms = reached(t, g->tap_deadline) ? 1 : g->tap_deadline - t;
        }
        return;
    }

    if (!g->touching) {
        touch_down(g, n, pts, t, out);
        return;
    }

    /* Note where each reported finger is now. */
    bool reported[2] = {false, false};
    bool joined = false;

    for (int i = 0; i < n; i++) {
        uint8_t id = pts[i].id & 1;
        struct gesture_finger *f = &g->f[id];

        if (!f->seen) {
            f->seen = true;
            f->from = pts[i];
            f->last_step = 0;
            f->has_suspect = false;
            joined = id != g->primary;
        } else {
            uint16_t step = step_of(pts[i].x - f->pos.x, pts[i].y - f->pos.y);
            bool confirms =
                f->has_suspect &&
                (step_of(pts[i].x - f->suspect.x, pts[i].y - f->suspect.y) <= GESTURE_JUMP_PX ||
                 carries_on(f->suspect.x - f->pos.x, f->suspect.y - f->pos.y,
                            pts[i].x - f->suspect.x, pts[i].y - f->suspect.y));

            if (step > GESTURE_JUMP_PX && step > 3 * f->last_step && !confirms) {
                /* One report that leaps: a ghost or a merge. Hold it until
                 * the next report says whether the finger really is there. */
                f->suspect = pts[i];
                f->has_suspect = true;
                continue;
            }
            f->has_suspect = false;
            f->last_step = step;
        }
        f->pos = pts[i];
        f->t = t;
        reported[id] = true;
    }

    if (g->scrolling) {
        scroll_step(g, t, out);
        return;
    }
    if (g->pinching) {
        pinch_step(g, out);
        return;
    }
    if (joined && g->pair == PAIR_NONE) {
        pair_up(g, t);
    }

    uint8_t pid = g->primary, oid = pid ^ 1;
    struct gesture_finger *pf = &g->f[pid], *of = &g->f[oid];

    /* The pointer finger lifted (unreported for a while) and the other is
     * still down: it takes over from where it is. */
    if (g->pair != PAIR_NONE && !reported[pid] && reported[oid] &&
        t - pf->t > GESTURE_LOST_MS) {
        g->primary = oid;
        g->start = g->ref = of->pos;
        g->last_step = 0;
        g->pair = PAIR_REST;
        g->pend_dx = g->pend_dy = 0;
        return;
    }

    /* The second finger vanished before the pair was decided, while the
     * first moves on: the chip merged two fingers into one. Scroll with the
     * one it still reports. */
    if (g->pair == PAIR_UNDECIDED && !reported[oid] && t - of->t > GESTURE_LOST_MS &&
        further_than(pf->pos, pf->from, GESTURE_SLOP_PX)) {
        start_scroll(g, pf->pos.x - pf->from.x, pf->pos.y - pf->from.y, t, out);
        return;
    }

    int32_t px = pf->pos.x - pf->from.x, py = pf->pos.y - pf->from.y;
    int32_t ox = of->pos.x - of->from.x, oy = of->pos.y - of->from.y;

    if (g->pair == PAIR_UNDECIDED) {
        if (further_than(pf->pos, pf->from, GESTURE_SLOP_PX) &&
            further_than(of->pos, of->from, GESTURE_SLOP_PX)) {
            /* Shared movement (twice it, to stay in integers) against the
             * change in the gap between them. */
            int32_t cx = px + ox, cy = py + oy;
            int32_t c2 = cx * cx + cy * cy; /* (2 x shared)^2 */
            int32_t dg = abs(gap_of(pf->pos, of->pos) - gap_of(pf->from, of->from));

            if (c2 > 4 * GESTURE_SLOP_PX * GESTURE_SLOP_PX && c2 >= 4 * dg * dg &&
                4 * (px * ox + py * oy) > -c2) {
                start_scroll(g, cx, cy, t, out);
                return;
            }
            if (dg >= GESTURE_PINCH_PX && dg * dg >= c2) {
                start_pinch(g, out);
                return;
            }
        }
        if (rests(g, pf, of, t) || rests(g, of, pf, t)) {
            g->pair = PAIR_REST; /* one moves, one rests: the first finger points */
        }
    } else if (g->pair == PAIR_REST && reported[oid] &&
               further_than(of->pos, of->from, GESTURE_REST_PX) && px * ox + py * oy > 0) {
        /* The "resting" finger has started moving with the pointer finger
         * after all: it's a scroll. */
        start_scroll(g, px + ox, py + oy, t, out);
        return;
    }

    /* The pointer moves only on its own finger's reports. */
    if (!reported[pid]) {
        return;
    }

    struct gesture_point p = pf->pos;
    int16_t dx = p.x - g->ref.x, dy = p.y - g->ref.y;
    uint16_t step = step_of(dx, dy);

    g->ref = p;
    /* A held leap that this report carries on from was a fast flick: it
     * moves too. Otherwise it was a merge or a switch, and is dropped. */
    bool flick = (g->leap_dx || g->leap_dy) && carries_on(g->leap_dx, g->leap_dy, dx, dy);

    if (flick) {
        dx += g->leap_dx;
        dy += g->leap_dy;
        if (!g->moved) { /* the leap re-anchored the start: put it back */
            g->start.x -= g->leap_dx;
            g->start.y -= g->leap_dy;
        }
    }
    g->leap_dx = g->leap_dy = 0;
    if (!flick && step > GESTURE_JUMP_PX && step > 3 * g->last_step) {
        /* A leap no finger makes in one report: the chip merged two fingers
         * or switched to the other one, or a flick starts. Re-anchor, and
         * hold it one report to see which. */
        g->leap_dx = dx;
        g->leap_dy = dy;
        if (!g->moved) {
            g->start = p;
        }
        return;
    }
    g->last_step = step;
    out->step = step;

    if (!g->moved) {
        if (!further_than(p, g->start, GESTURE_SLOP_PX)) {
            return; /* still a tap's wander */
        }
        /* Past the slop: a move, from where the finger landed. The way here
         * counts too, so the pointer starts with the finger, not ~1 mm
         * behind it. */
        g->moved = true;
        dx = p.x - g->start.x;
        dy = p.y - g->start.y;
    }
    if (g->drag_armed) {
        g->dragging = true; /* a held tap becomes a drag, button already down */
    }
    /* Hold back while a second finger may still land, or hasn't yet shown
     * what it's doing. */
    if (t - g->start_t < GESTURE_SETTLE_MS || g->pair == PAIR_UNDECIDED) {
        g->pend_dx += dx;
        g->pend_dy += dy;
        return;
    }
    out->dx = dx + g->pend_dx;
    out->dy = dy + g->pend_dy;
    g->pend_dx = g->pend_dy = 0;
}
