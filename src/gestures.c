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

void gestures_init(struct gestures *g, const struct gesture_cfg *cfg) {
    memset(g, 0, sizeof(*g));
    g->cfg = *cfg;
}

static void touch_down(struct gestures *g, uint8_t n, struct gesture_point c, uint32_t t) {
    g->touching = true;
    g->moved = false;
    g->start_t = t;
    g->fingers = n;
    g->prev_n = n;
    g->start = g->ref = c;
    g->drag_armed = g->has_last_tap && t - g->last_tap_t < GESTURE_DOUBLE_MS &&
                    !further_than(c, g->last_tap, GESTURE_DOUBLE_PX);
}

static void touch_up(struct gestures *g, uint32_t t, struct gesture_out *out) {
    uint32_t held = t - g->start_t;

    g->touching = false;

    if (g->dragging) {
        g->dragging = false;
        g->has_last_tap = false;
        out->release |= GESTURE_BTN_LEFT;
        return;
    }
    if (g->moved) {
        return;
    }
    if (g->fingers == 1) {
        if (g->cfg.long_press_right && held >= GESTURE_LONG_MS) {
            out->click |= GESTURE_BTN_RIGHT;
        } else if (g->cfg.tap_to_click && held < GESTURE_TAP_MS) {
            out->click |= GESTURE_BTN_LEFT;
            g->has_last_tap = true;
            g->last_tap_t = t;
            g->last_tap = g->ref;
        }
        return;
    }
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
        }
        return;
    }

    struct gesture_point c = centroid(n, pts);

    if (!g->touching) {
        touch_down(g, n, c, t);
        return;
    }
    if (n > g->fingers) {
        g->fingers = n;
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

    /* One finger that has only ever been one finger moves the pointer. A
     * finger left behind when a scroll ends does nothing. */
    if (n == 1 && g->fingers == 1) {
        if (g->drag_armed && !g->dragging) {
            g->dragging = true;
            out->press |= GESTURE_BTN_LEFT;
        }
        out->dx = dx;
        out->dy = dy;
    } else if (n == 2) {
        out->sx = dx;
        out->sy = dy;
    }
}
