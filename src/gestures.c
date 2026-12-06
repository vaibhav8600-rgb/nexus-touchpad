#include "gestures.h"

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

/* t is at or past the deadline, wrap-safe. */
static bool reached(uint32_t t, uint32_t deadline) {
    return (int32_t)(t - deadline) >= 0;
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

static void touch_down(struct gestures *g, uint8_t n, struct gesture_point c, uint32_t t,
                       struct gesture_out *out) {
    g->touching = true;
    g->moved = false;
    g->dragging = false;
    g->start_t = t;
    g->fingers = n;
    g->prev_n = n;
    g->start = g->ref = c;
    g->pend_dx = g->pend_dy = 0;
    g->drag_armed = g->tap_held && n == 1 && !reached(t, g->tap_deadline) &&
                    !further_than(c, g->last_tap, GESTURE_DOUBLE_PX);
    if (!g->drag_armed) {
        let_go(g, out); /* too late, too far, or two fingers: the tap was a click */
    }
}

static void touch_up(struct gestures *g, uint32_t t, struct gesture_out *out) {
    uint32_t held = t - g->start_t;

    g->touching = false;

    /* A one-finger flick shorter than the settle time: send what was held. */
    if (g->fingers == 1) {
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

void gestures_update(struct gestures *g, uint8_t n, const struct gesture_point *pts, uint32_t t,
                     struct gesture_out *out) {
    memset(out, 0, sizeof(*out));

    if (n == 0) {
        if (g->touching) {
            touch_up(g, t, out);
        } else if (g->tap_held && reached(t, g->tap_deadline)) {
            let_go(g, out);
        }
        if (g->tap_held) {
            out->wake_ms = reached(t, g->tap_deadline) ? 1 : g->tap_deadline - t;
        }
        return;
    }

    struct gesture_point c = centroid(n, pts);

    if (!g->touching) {
        touch_down(g, n, c, t, out);
        return;
    }
    if (n > g->fingers) {
        g->fingers = n;
        let_go(g, out); /* a second finger: scrolling, not dragging */
        g->drag_armed = g->dragging = false;
        g->pend_dx = g->pend_dy = 0; /* the first finger's start was a scroll */
    }
    /* A finger landing or lifting moves the centroid: restart from here, or
     * the pointer would jump. */
    if (n != g->prev_n) {
        g->prev_n = n;
        g->ref = g->start = c;
        return;
    }

    int16_t dx = c.x - g->ref.x, dy = c.y - g->ref.y;

    g->ref = c;
    if (!g->moved && further_than(c, g->start, GESTURE_SLOP_PX)) {
        g->moved = true;
    }
    if (!g->moved) {
        return;
    }

    if (g->fingers == 1) {
        /* One finger that has only ever been one finger: the pointer. A
         * held tap becomes a drag, with the button already down. */
        if (g->drag_armed) {
            g->dragging = true;
        }
        /* Hold back the first moments: a second finger may still land. */
        if (t - g->start_t < GESTURE_SETTLE_MS) {
            g->pend_dx += dx;
            g->pend_dy += dy;
            return;
        }
        out->dx = dx + g->pend_dx;
        out->dy = dy + g->pend_dy;
        g->pend_dx = g->pend_dy = 0;
    } else {
        /* Two fingers at any point this touch: scroll, even through frames
         * where the chip reports only one. */
        out->sx = dx;
        out->sy = dy;
    }
}
