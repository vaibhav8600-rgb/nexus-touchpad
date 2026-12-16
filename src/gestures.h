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
 * changes nothing.
 *
 * Two fingers moving the same way scroll; moving apart or together, they
 * pinch (zoom). Either lasts until every finger lifts. A scroll that starts
 * mostly vertical or mostly horizontal stays on that axis, and one that
 * ends while still moving glides on and slows down (momentum), until it
 * stops or a finger touches again.
 *
 * With two fingers down the FT6336U reports both in only about one report
 * in four; the others carry one finger, alternating. So every decision and
 * every scroll step uses each finger's last known position (struct
 * gesture_finger), not just the fingers in the current report: a scroll is
 * the fingers' average movement, which catches up as each is reported.
 * Points must come with stable IDs (0 and 1, ft6336_track).
 *
 * The FT6336U can also report one point that leaps to the other finger, or
 * halfway, when two are close. A leap no finger makes in one report
 * (GESTURE_JUMP_PX, and well beyond the last step) is ignored unless the
 * next report confirms it: lands near it, or carries on the same way (a
 * fast flick, whose every report leaps). A leap the pointer then sees is
 * held one report too: a flick carries on and moves it all, a merge stays
 * put or comes back and is dropped.
 *
 * Deciding what a pair is doing, from recorded touches: both moving
 * together scroll even if one starts ~50 ms late; a pinch needs the gap to
 * change clearly more than the fingers move together; a finger only counts
 * as resting once it has stayed still, and kept being reported, for
 * GESTURE_REST_MS; and a second finger that stops being reported before any
 * of that was decided was merged into the first by the chip, so the touch
 * scrolls.
 *
 * A tap presses left at once but holds it for GESTURE_DOUBLE_MS: touch
 * again nearby in that time and the drag continues the same press, as on a
 * laptop. Sending a whole click first would make the host see a
 * double-click (a window title bar maximises instead of moving).
 *
 * Pointer movement is held back for the first GESTURE_SETTLE_MS of a touch,
 * and while a second finger has not yet shown whether it is resting,
 * scrolling or pinching: thrown away if it turns into a scroll or pinch,
 * sent if not. So starting a two-finger gesture never nudges the pointer.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define GESTURE_BTN_LEFT 0x1
#define GESTURE_BTN_RIGHT 0x2
#define GESTURE_BTN_MIDDLE 0x4
#define GESTURE_BTN_ZOOM 0x8   /* held for a pinch; the listener turns it into Ctrl */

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
#define GESTURE_REST_MS 120    /* ...but only after the pair has been down this long:
                                * a scrolling finger can start ~50 ms after the other */
#define GESTURE_PINCH_PX 16    /* the fingers' gap changed this much: a pinch */
#define GESTURE_JUMP_PX 40     /* ~6 mm in one report: no real finger, a chip glitch */
#define GESTURE_LOST_MS 100    /* a finger unreported this long has lifted (the chip
                                * skips a finger for up to ~8 reports, ~100 ms) */

/* Momentum. Velocities are px/ms x 256. */
#define GESTURE_GLIDE_STEP_MS 10
#define GESTURE_GLIDE_KEEP 235     /* velocity kept per step, /256: ~0.92 */
#define GESTURE_GLIDE_MIN_V 64     /* 0.25 px/ms (~40 mm/s) at lift to glide at all */
#define GESTURE_GLIDE_STOP_V 8     /* below 0.03 px/ms the glide ends */
#define GESTURE_GLIDE_FRESH_MS 50  /* fingers still for longer before lifting: no glide */

struct gesture_point {
    int16_t x, y;
    uint8_t id; /* touch ID: which finger */
};

struct gesture_cfg {
    bool tap_to_click;
    bool long_press_right;
    bool momentum;
};

/*
 * One frame's output. Buttons are GESTURE_BTN_* masks. Send in this order:
 * release, press, movement, then click (press and release). wake_ms: with
 * no finger down, call gestures_update again after this long (a held tap
 * waiting to let go, or a scroll still gliding); 0 = not needed.
 */
struct gesture_out {
    int16_t dx, dy; /* pointer, touch px */
    int16_t sx, sy; /* scroll, touch px */
    int16_t zoom;   /* pinch: change in the fingers' gap, px (+ = apart = zoom in) */
    uint8_t press, release, click;
    uint16_t wake_ms;
    uint16_t step;  /* the pointing finger's own move this report, px (larger axis) */
};

enum gesture_pair { PAIR_NONE, PAIR_UNDECIDED, PAIR_REST };

/* One finger of this touch, by ID: where it is, where it started its part in
 * a pair, and when the chip last reported it. A report that leaps far from
 * it is held as a suspect and only believed if the next one agrees. */
struct gesture_finger {
    struct gesture_point pos, from, suspect;
    uint32_t t;
    uint16_t last_step;
    bool seen, has_suspect;
};
enum gesture_axis { AXIS_FREE, AXIS_X, AXIS_Y };

/* What the touch is doing now, for the screen. */
enum gesture_mode { MODE_IDLE, MODE_POINT, MODE_DRAG, MODE_SCROLL, MODE_ZOOM };

struct gestures {
    struct gesture_cfg cfg;
    bool touching, moved, drag_armed, dragging;
    bool tap_held;  /* left is down from a tap, waiting for a second touch */
    bool scrolling; /* this touch is a two-finger scroll, until every finger lifts */
    bool pinching;  /* this touch is a pinch, until every finger lifts */
    bool gliding;   /* a scroll is coasting after the fingers lifted */
    uint8_t pair;   /* enum gesture_pair: what the second finger is doing */
    uint8_t axis;   /* enum gesture_axis: the scroll's locked axis */
    uint8_t fingers; /* fingers seen this touch (1 or 2) */
    uint8_t primary; /* touch ID of the finger that moves the pointer */
    uint16_t last_step; /* the pointer finger's last step, px, for the jump guard */
    uint32_t start_t, tap_deadline;
    uint32_t pair_t;                     /* when the second finger joined */
    struct gesture_point start, ref, last_tap;
    struct gesture_finger f[2];          /* by touch ID */
    uint8_t s_active;                    /* scroll: fingers averaged (bit per ID) */
    int32_t s_sumx, s_sumy;              /* scroll: their summed movement so far */
    int32_t s_rx, s_ry;                  /* scroll: movement not yet sent (x fingers) */
    int16_t gap;                         /* pinch: the fingers' gap last frame */
    int16_t pend_dx, pend_dy; /* pointer movement held back */
    int16_t leap_dx, leap_dy; /* a pointer leap held one report: a flick, or a merge */
    int32_t vx, vy;           /* scroll velocity, px/ms x 256 */
    uint32_t scroll_t;        /* last scroll frame */
    uint32_t glide_t;
    int32_t glide_rx, glide_ry; /* glide distance not yet whole px, x 256 */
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

enum gesture_mode gestures_mode(const struct gestures *g);
