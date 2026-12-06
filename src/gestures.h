/*
 * Trackpad gesture engine. Pure C, no Zephyr: touch frames in, mouse intents
 * out, so tests/gestures_test.c can drive it on any host.
 *
 * Rules (timings as the NEXUS Remote phone app, gestures.ts):
 *   tap = left click, hold still >= 550 ms = right click,
 *   2-finger tap = right click, tap then touch-and-drag = drag.
 *
 * The pointer belongs to the first finger of a touch, followed by its touch
 * ID, until that finger lifts; then the finger still down takes over where
 * it is, without a jump. A second finger that rests while the first moves
 * changes nothing. Two fingers that move together scroll, and keep
 * scrolling until every finger lifts (the FT6336U often loses one of two
 * close fingers for a few frames).
 *
 * The FT6336U can also report one point that leaps to the other finger, or
 * halfway, when two are close. A leap no finger makes in one report
 * (GESTURE_JUMP_PX, and well beyond the last step) is ignored.
 *
 * A tap presses left at once but holds it for GESTURE_DOUBLE_MS: touch
 * again nearby in that time and the drag continues the same press, as on a
 * laptop. Sending a whole click first would make the host see a
 * double-click (a window title bar maximises instead of moving).
 *
 * Pointer movement is held back for the first GESTURE_SETTLE_MS of a touch,
 * and while a second finger has not yet shown whether it is resting or
 * scrolling: thrown away if it turns into a scroll, sent if not. So
 * starting a scroll never nudges the pointer.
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
#define GESTURE_REST_PX 24     /* one finger of a pair moved this far, the other
                                * hasn't: it's resting, the first finger points */
#define GESTURE_JUMP_PX 40     /* ~6 mm in one report: no real finger, a chip glitch */
#define GESTURE_LOST_FRAMES 3  /* first finger unreported this long: it lifted */

struct gesture_point {
    int16_t x, y;
    uint8_t id; /* touch ID: which finger */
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

enum gesture_pair { PAIR_NONE, PAIR_UNDECIDED, PAIR_REST };

struct gestures {
    struct gesture_cfg cfg;
    bool touching, moved, drag_armed, dragging;
    bool tap_held;  /* left is down from a tap, waiting for a second touch */
    bool scrolling; /* this touch is a two-finger scroll, until every finger lifts */
    uint8_t pair;   /* enum gesture_pair: what the second finger is doing */
    uint8_t fingers; /* most fingers down at once this touch */
    uint8_t primary; /* touch ID of the finger that moves the pointer */
    uint8_t missing; /* frames the primary has gone unreported */
    uint8_t prev_n;  /* fingers last frame, while scrolling */
    uint16_t last_step; /* the pointer finger's last step, px, for the jump guard */
    uint32_t start_t, tap_deadline;
    struct gesture_point start, ref, last_tap;
    struct gesture_point p_from, o_from; /* where each finger of a pair started */
    struct gesture_point sref;           /* scroll reference */
    int16_t pend_dx, pend_dy; /* pointer movement held back */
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
