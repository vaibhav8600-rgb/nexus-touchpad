/*
 * Trackpad gesture engine. Pure C, no Zephyr: touch frames in, mouse intents
 * out, so tests/gestures_test.c can drive it on any host.
 *
 * Rules (timings as the NEXUS Remote phone app, gestures.ts):
 *   1 finger moves the pointer, 2 fingers scroll,
 *   tap = left click, hold still >= 550 ms = right click,
 *   2-finger tap = right click, tap then touch-and-drag = drag.
 *
 * A tap presses left at once but holds it for GESTURE_DOUBLE_MS: touch
 * again nearby in that time and the drag continues the same press, as on a
 * laptop. Sending a whole click first would make the host see a
 * double-click (a window title bar maximises instead of moving).
 *
 * Once a touch has had two fingers it scrolls until every finger lifts:
 * the FT6336U often loses one of two close fingers for a frame or two.
 * The pointer is locked for all of it, including the first GESTURE_SETTLE_MS
 * of every touch: movement then is held back, and thrown away if a second
 * finger lands, so starting a scroll never nudges the pointer.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define GESTURE_BTN_LEFT 0x1
#define GESTURE_BTN_RIGHT 0x2
#define GESTURE_BTN_MIDDLE 0x4

#define GESTURE_SLOP_PX 8      /* a tap may wander this far */
#define GESTURE_TAP_MS 250
#define GESTURE_MULTI_TAP_MS 400 /* two fingers land and lift less crisply */
#define GESTURE_DOUBLE_MS 250  /* tap, then touch again within this: drag. Also how
                                * long a tap's click is held before it lets go. */
#define GESTURE_DOUBLE_PX 64   /* ~10 mm: how near the second touch must land */
#define GESTURE_LONG_MS 550
#define GESTURE_SETTLE_MS 60   /* second finger of a scroll lands within this */

struct gesture_point {
    int16_t x, y;
};

struct gesture_cfg {
    bool tap_to_click;
    bool long_press_right;
};

/*
 * One frame's output. Buttons are GESTURE_BTN_* masks. Send in this order:
 * release, press, movement, then click (press and release). wake_ms: with
 * no finger down, call gestures_update again after this long (a held tap
 * is waiting to let go); 0 = not needed.
 */
struct gesture_out {
    int16_t dx, dy; /* pointer, touch px */
    int16_t sx, sy; /* two-finger scroll, touch px */
    uint8_t press, release, click;
    uint16_t wake_ms;
};

struct gestures {
    struct gesture_cfg cfg;
    bool touching, moved, drag_armed, dragging;
    bool tap_held; /* left is down from a tap, waiting for a second touch */
    uint8_t fingers; /* most fingers down at once this touch */
    uint8_t prev_n;
    uint32_t start_t, tap_deadline;
    struct gesture_point start, ref, last_tap;
    int16_t pend_dx, pend_dy; /* pointer movement held back while settling */
};

/*
 * Scroll movement in touch px (y grows downward) to HID wheel (+ = up) and
 * pan (+ = right). Natural: the content follows the fingers, so fingers up
 * scroll the view down and fingers left pan it right. Not natural: the
 * opposite, like a mouse wheel.
 */
static inline void gesture_scroll_dir(int16_t sx, int16_t sy, bool natural, int16_t *pan,
                                      int16_t *wheel) {
    int s = natural ? 1 : -1;

    *wheel = s * sy;
    *pan = -s * sx;
}

void gestures_init(struct gestures *g, const struct gesture_cfg *cfg);

/* n fingers (0-2) at pts, time t in ms. out is overwritten. */
void gestures_update(struct gestures *g, uint8_t n, const struct gesture_point *pts, uint32_t t,
                     struct gesture_out *out);
