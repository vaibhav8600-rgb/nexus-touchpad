#include "gestures.h"

#include <stdlib.h>
#include <string.h>

static struct gesture_point centroid(uint8_t n, const struct gesture_point *pts) {
    struct gesture_point c = pts[0];

    if (n == 2) {
        c.x = (pts[0].x + pts[1].x) / 2;
        c.y = (pts[0].y + pts[1].y) / 2;
    }
    return c;
}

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

static int find(uint8_t n, const struct gesture_point *pts, uint8_t id) {
    for (int i = 0; i < n; i++) {
        if (pts[i].id == id) {
            return i;
        }
    }
    return -1;
}

static void let_go(struct gestures *g, struct gesture_out *out) {
    if (g->tap_held) {
        g->tap_held = false;
        out->release |= GESTURE_BTN_LEFT;
    }
}

static void pair_up(struct gestures *g, struct gesture_point p, struct gesture_point o) {
    g->pair = PAIR_UNDECIDED;
    g->p_from = p;
    g->o_from = o;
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

static void touch_down(struct gestures *g, uint8_t n, const struct gesture_point *pts,
                       uint32_t t, struct gesture_out *out) {
    g->touching = true;
    g->moved = false;
    g->dragging = false;
    g->scrolling = false;
    g->pinching = false;
    g->gliding = false; /* a finger on the glass catches a coasting scroll */
    g->pair = PAIR_NONE;
    g->missing = 0;
    g->last_step = 0;
    g->start_t = t;
    g->fingers = n;
    g->primary = pts[0].id;
    g->start = g->ref = pts[0];
    g->pend_dx = g->pend_dy = 0;
    if (n == 2) {
        pair_up(g, pts[0], pts[1]);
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
     * never showed what it was doing (then it was a two-finger tap). */
    if (g->pair != PAIR_UNDECIDED) {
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
        out->click |= g->fingers == 2 ? GESTURE_BTN_RIGHT : GESTURE_BTN_MIDDLE;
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

static void start_scroll(struct gestures *g, uint8_t n, const struct gesture_point *pts,
                         int32_t ax, int32_t ay, uint32_t t, struct gesture_out *out) {
    g->scrolling = true;
    g->moved = true;
    g->drag_armed = g->dragging = false;
    g->pend_dx = g->pend_dy = 0; /* the first finger's start was the scroll */
    g->sref = centroid(n, pts);
    g->prev_n = n;
    g->vx = g->vy = 0;
    g->scroll_t = t;
    /* Lock to the axis the scroll starts on, unless it starts diagonal. */
    ax = labs(ax);
    ay = labs(ay);
    g->axis = ay >= 2 * ax ? AXIS_Y : ax >= 2 * ay ? AXIS_X : AXIS_FREE;
    let_go(g, out);
}

/* Scrolling: the fingers' centre, whichever of them the chip reports. A
 * finger appearing or vanishing moves the centre, so re-anchor then. */
static void scroll_step(struct gestures *g, uint8_t n, const struct gesture_point *pts,
                        uint32_t t, struct gesture_out *out) {
    struct gesture_point c = centroid(n, pts);

    if (n != g->prev_n) {
        g->prev_n = n;
        g->sref = c;
        return;
    }

    int32_t dx = g->axis == AXIS_Y ? 0 : c.x - g->sref.x;
    int32_t dy = g->axis == AXIS_X ? 0 : c.y - g->sref.y;
    uint32_t dt = t - g->scroll_t;

    g->sref = c;
    out->sx = dx;
    out->sy = dy;
    if (dt > 0 && dt < 100) {
        /* Average with the last estimate: one noisy report can't fling it. */
        g->vx = (g->vx + dx * 256 / (int32_t)dt) / 2;
        g->vy = (g->vy + dy * 256 / (int32_t)dt) / 2;
    } else {
        g->vx = g->vy = 0;
    }
    g->scroll_t = t;
}

static void start_pinch(struct gestures *g, uint8_t n, struct gesture_point p,
                        struct gesture_point o, struct gesture_out *out) {
    g->pinching = true;
    g->moved = true;
    g->drag_armed = g->dragging = false;
    g->pend_dx = g->pend_dy = 0;
    g->gap = gap_of(p, o);
    g->prev_n = n;
    let_go(g, out);
    out->press |= GESTURE_BTN_ZOOM;
}

/* Pinching: the change in the gap between the two fingers. A frame with
 * one finger has no gap; re-anchor when the second comes back. */
static void pinch_step(struct gestures *g, uint8_t n, const struct gesture_point *pts,
                       struct gesture_out *out) {
    if (n != 2) {
        g->prev_n = n;
        return;
    }

    int16_t gap = gap_of(pts[0], pts[1]);

    if (g->prev_n == 2) {
        out->zoom = gap - g->gap;
    }
    g->gap = gap;
    g->prev_n = n;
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
    if (n > g->fingers) {
        g->fingers = n;
    }
    if (g->scrolling) {
        scroll_step(g, n, pts, t, out);
        return;
    }
    if (g->pinching) {
        pinch_step(g, n, pts, out);
        return;
    }

    int ip = find(n, pts, g->primary);

    if (ip < 0) {
        /* The pointer finger isn't reported. A frame or two: the chip lost
         * it, so wait. Longer: it lifted and another finger is still down,
         * which takes over from where it is. */
        if (++g->missing >= GESTURE_LOST_FRAMES) {
            g->primary = pts[0].id;
            g->start = g->ref = pts[0];
            g->missing = 0;
            g->last_step = 0;
            g->pair = PAIR_NONE;
            g->pend_dx = g->pend_dy = 0;
        }
        return;
    }
    g->missing = 0;

    struct gesture_point p = pts[ip];
    int io = n == 2 ? 1 - ip : -1;

    if (io >= 0 && g->pair == PAIR_NONE) {
        pair_up(g, p, pts[io]);
        if (t - g->start_t < GESTURE_SETTLE_MS) {
            g->pend_dx = g->pend_dy = 0; /* likely the start of a two-finger gesture */
        }
    } else if (io < 0) {
        g->pair = PAIR_NONE; /* the other finger lifted */
    }

    if (g->pair == PAIR_UNDECIDED) {
        struct gesture_point o = pts[io];
        int32_t px = p.x - g->p_from.x, py = p.y - g->p_from.y;
        int32_t ox = o.x - g->o_from.x, oy = o.y - g->o_from.y;
        bool both = further_than(p, g->p_from, GESTURE_SLOP_PX) &&
                    further_than(o, g->o_from, GESTURE_SLOP_PX);

        if (both && px * ox + py * oy > 0) {
            start_scroll(g, n, pts, px + ox, py + oy, t, out);
            return;
        }
        if (both && abs(gap_of(p, o) - gap_of(g->p_from, g->o_from)) >= GESTURE_PINCH_PX) {
            start_pinch(g, n, p, o, out);
            return;
        }
        if (further_than(p, g->p_from, GESTURE_REST_PX) ||
            further_than(o, g->o_from, GESTURE_REST_PX)) {
            g->pair = PAIR_REST; /* one moves, one rests: the first finger points */
        }
    }

    int16_t dx = p.x - g->ref.x, dy = p.y - g->ref.y;
    uint16_t step = step_of(dx, dy);

    g->ref = p;
    if (step > GESTURE_JUMP_PX && step > 3 * g->last_step) {
        /* A leap no finger makes in one report: the chip merged two fingers
         * or switched to the other one. Re-anchor, don't move. */
        if (!g->moved) {
            g->start = p;
        }
        return;
    }
    g->last_step = step;

    if (!g->moved && further_than(p, g->start, GESTURE_SLOP_PX)) {
        g->moved = true;
    }
    if (!g->moved) {
        return;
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
