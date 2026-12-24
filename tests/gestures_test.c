/* Host test for src/gestures.c. CI: gcc -Wall -Werror -Isrc tests/gestures_test.c src/gestures.c */
#include <stdio.h>
#include <string.h>

#include "ft6336_frame.h"
#include "gestures.h"
#include "dial.h"
#include "layout.h"
#include "pointer.h"

uint8_t nexus_orient; /* layout.h: trackpad.c's, portrait */

struct totals {
    int dx, dy, sx, sy, zoom;
    uint8_t press, release, click;
    uint16_t wake; /* last frame's wake_ms */
};

static struct gestures g;
static struct totals sum;

static void setup(bool tap, bool long_press, bool momentum) {
    struct gesture_cfg cfg = {
        .tap_to_click = tap, .long_press_right = long_press, .momentum = momentum};

    gestures_init(&g, &cfg);
    memset(&sum, 0, sizeof(sum));
}

/* Momentum off: the scroll totals below then only count finger movement. */
static void reset(bool tap, bool long_press) {
    setup(tap, long_press, false);
}

static void apply(uint8_t n, const struct gesture_point *pts, uint32_t t) {
    struct gesture_out out;

    gestures_update(&g, n, pts, t, &out);
    sum.dx += out.dx;
    sum.dy += out.dy;
    sum.sx += out.sx;
    sum.sy += out.sy;
    sum.zoom += out.zoom;
    sum.press |= out.press;
    sum.release |= out.release;
    sum.click |= out.click;
    sum.wake = out.wake_ms;
}

/* Finger 0 at (x1, y1) and, if n is 2, finger 1 at (x2, y2). */
static void frame(uint8_t n, int x1, int y1, int x2, int y2, uint32_t t) {
    struct gesture_point pts[2] = {{x1, y1, 0}, {x2, y2, 1}};

    apply(n, pts, t);
}

/* Only one finger reported, with touch ID id. */
static void one(uint8_t id, int x, int y, uint32_t t) {
    struct gesture_point p = {x, y, id};

    apply(1, &p, t);
}

/* A quick tap at (x, y): down at t, up at t + 80. */
static void tap(int x, int y, uint32_t t) {
    frame(1, x, y, 0, 0, t);
    frame(0, 0, 0, 0, 0, t + 80);
}

#define CHECK(name, cond)                                                                          \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            printf("FAIL %s: %s\n", name, #cond);                                                  \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    /* Tap: left goes down at once and is held for the double-tap window,
     * then let go. */
    reset(true, true);
    frame(1, 100, 100, 0, 0, 0);
    frame(1, 101, 100, 0, 0, 50);
    frame(0, 0, 0, 0, 0, 100);
    CHECK("tap press", sum.press == GESTURE_BTN_LEFT && sum.release == 0 && sum.click == 0 &&
                           sum.wake == GESTURE_DOUBLE_MS && sum.dx == 0);
    frame(0, 0, 0, 0, 0, 200);
    CHECK("tap still held", sum.release == 0 && sum.wake == 150);
    frame(0, 0, 0, 0, 0, 100 + GESTURE_DOUBLE_MS);
    CHECK("tap let go", sum.release == GESTURE_BTN_LEFT && sum.wake == 0);

    /* Drag one finger 30 px right: pointer moves once past the slop, no click. */
    reset(true, true);
    for (int i = 0; i <= 6; i++) {
        frame(1, 100 + 5 * i, 200, 0, 0, i * 10);
    }
    frame(0, 0, 0, 0, 0, 80);
    /* Steps of 5: the second one (10 px from start) crosses the slop and
     * brings the way from where the finger landed: all 30 px, none lost. */
    CHECK("move", sum.dx == 30 && sum.dy == 0 && sum.click == 0 && sum.press == 0);

    /* Hold still 600 ms: right click. */
    reset(true, true);
    frame(1, 50, 50, 0, 0, 0);
    frame(1, 52, 51, 0, 0, 300);
    frame(0, 0, 0, 0, 0, 600);
    CHECK("long press", sum.click == GESTURE_BTN_RIGHT && sum.press == 0);

    /* Same hold with long-press off: nothing. */
    reset(true, false);
    frame(1, 50, 50, 0, 0, 0);
    frame(0, 0, 0, 0, 0, 600);
    CHECK("long press off", sum.click == 0 && sum.press == 0);

    /* Two fingers drag up 40 px together: scroll only. It starts once both
     * have moved past the slop (frame 2, 10 px); frames 3-8 scroll. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        frame(2, 100, 300 - 5 * i, 160, 300 - 5 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 100);
    CHECK("scroll", sum.sy == -30 && sum.sx == 0 && sum.dx == 0 && sum.dy == 0 &&
                        sum.click == 0);

    /* The chip skips one of the two fingers for three frames mid-scroll:
     * the scroll is the fingers' average movement from their last known
     * positions, so the skipped finger's 20 px arrive when it's back and
     * nothing is lost. Scroll starts at frame 2; frames 3-8 bring each
     * finger 30 px up: -30. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        uint8_t n = (i >= 4 && i <= 6) ? 1 : 2;

        frame(n, 100, 300 - 5 * i, 160, 300 - 5 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 100);
    CHECK("finger skipped mid-scroll", sum.sy == -30 && sum.dx == 0 && sum.dy == 0 &&
                                           sum.click == 0);

    /* The pattern recorded on the glass: with two fingers down the chip
     * reports both only now and then, otherwise one, alternating. Both
     * fingers slide up 4 px per report (36 reports, 144 px). It must scroll
     * the whole way, about 140 px, and never move the pointer. */
    reset(true, true);
    {
        static const uint8_t seen[] = {3, 1, 3, 2, 1, 1, 3, 3, 2, 2, 2, 1, 3, 2, 1, 2, 3, 1,
                                       1, 2, 3, 2, 1, 1, 3, 2, 2, 1, 3, 1, 2, 2, 3, 1, 2, 3};

        for (int i = 0; i < (int)sizeof(seen); i++) {
            struct gesture_point pts[2];
            uint8_t n = 0;

            if (seen[i] & 1) {
                pts[n++] = (struct gesture_point){225, 300 - 4 * i, 0};
            }
            if (seen[i] & 2) {
                pts[n++] = (struct gesture_point){150, 300 - 4 * i, 1};
            }
            apply(n, pts, i * 13);
        }
        frame(0, 0, 0, 0, 0, 36 * 13);
        CHECK("alternating reports scroll", sum.sy <= -125 && sum.sy >= -144 &&
                                                sum.dx == 0 && sum.dy == 0 && sum.sx == 0);
    }

    /* Pointer lock at scroll start: the first finger moves 20 px before the
     * second one lands 50 ms in. The pointer never moves; the touch scrolls. */
    reset(true, true);
    for (int i = 0; i <= 4; i++) {
        frame(1, 100 + 5 * i, 300, 0, 0, i * 10);
    }
    for (int i = 0; i <= 5; i++) {
        frame(2, 120, 300 - 5 * i, 180, 300 - 5 * i, 50 + i * 10);
    }
    frame(0, 0, 0, 0, 0, 120);
    CHECK("pointer locked at scroll start", sum.dx == 0 && sum.dy == 0 && sum.sy < 0);

    /* A one-finger flick shorter than the settle time still moves. */
    reset(true, true);
    frame(1, 100, 100, 0, 0, 0);
    frame(1, 120, 100, 0, 0, 20);
    frame(1, 140, 100, 0, 0, 40);
    frame(0, 0, 0, 0, 0, 50);
    CHECK("quick flick", sum.dx == 40 && sum.click == 0);

    /* Second finger lands late: the centroid jump is not a movement. */
    reset(true, true);
    frame(1, 100, 300, 0, 0, 0);
    frame(2, 100, 300, 200, 300, 20);
    frame(2, 100, 300, 200, 300, 40);
    frame(0, 0, 0, 0, 0, 60);
    CHECK("finger lands", sum.sx == 0 && sum.dx == 0 && sum.click == GESTURE_BTN_RIGHT);

    /* Finger left behind after a scroll keeps scrolling, never moves the
     * pointer. Scroll starts at frame 2 (frames 3, 4: -10). Within 100 ms
     * the lifted finger still counts, as still, so the leftover finger's
     * 40 px count half: -20. */
    reset(true, true);
    for (int i = 0; i <= 4; i++) {
        frame(2, 100, 300 - 5 * i, 160, 300 - 5 * i, i * 10);
    }
    for (int i = 0; i <= 4; i++) {
        frame(1, 100, 280 - 10 * i, 0, 0, 50 + i * 10);
    }
    frame(0, 0, 0, 0, 0, 120);
    CHECK("leftover finger", sum.dx == 0 && sum.dy == 0 && sum.sy == -30);

    /* Axis lock: a mostly vertical scroll with a little sideways drift
     * scrolls straight. Starts at frame 2; frames 3-8 scroll 6 x -6. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        frame(2, 100 + i, 300 - 6 * i, 160 + i, 300 - 6 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 100);
    CHECK("axis lock", sum.sx == 0 && sum.sy == -36 && sum.dx == 0);

    /* A diagonal start isn't locked: both axes scroll. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        frame(2, 100 + 5 * i, 300 - 5 * i, 160 + 5 * i, 300 - 5 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 100);
    CHECK("diagonal free", sum.sx == 30 && sum.sy == -30);

    /* Momentum: a flick keeps scrolling the same way after the fingers
     * lift, slowing down until it stops. 10 px steps pass the slop at
     * frame 1, so frames 2-6 scroll 5 x -10. */
    setup(true, true, true);
    for (int i = 0; i <= 6; i++) {
        frame(2, 100, 300 - 10 * i, 160, 300 - 10 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 70);
    CHECK("glide starts", sum.sy == -50 && sum.wake == GESTURE_GLIDE_STEP_MS &&
                              gestures_mode(&g) == MODE_SCROLL);
    for (uint32_t t = 80; t <= 800; t += 10) {
        frame(0, 0, 0, 0, 0, t);
    }
    CHECK("glide goes on, same way", sum.sy < -100 && sum.sx == 0 && sum.dx == 0);
    CHECK("glide stops", sum.wake == 0 && gestures_mode(&g) == MODE_IDLE);

    /* A finger on the glass catches the glide. */
    setup(true, true, true);
    for (int i = 0; i <= 6; i++) {
        frame(2, 100, 300 - 10 * i, 160, 300 - 10 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 70);
    frame(0, 0, 0, 0, 0, 80);
    frame(1, 150, 150, 0, 0, 85);
    {
        int caught = sum.sy;

        frame(1, 150, 150, 0, 0, 95);
        frame(0, 0, 0, 0, 0, 400);
        frame(0, 0, 0, 0, 0, 500);
        CHECK("glide caught", sum.sy == caught && gestures_mode(&g) == MODE_IDLE);
    }

    /* Fingers that stopped before lifting don't glide. */
    setup(true, true, true);
    for (int i = 0; i <= 6; i++) {
        frame(2, 100, 300 - 10 * i, 160, 300 - 10 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 200);
    CHECK("no glide after a stop", sum.wake == 0 && gestures_mode(&g) == MODE_IDLE);

    /* Pinch out: the fingers move apart 10 px each per frame. At frame 2
     * both have moved 10 and the gap has grown 20: zoom starts (Ctrl held).
     * Frames 3-6 widen it 4 x 20. Lifting lets go of Ctrl. */
    reset(true, true);
    for (int i = 0; i <= 6; i++) {
        frame(2, 100 - 5 * i, 240, 220 + 5 * i, 240, i * 10);
    }
    CHECK("pinch zooms", sum.press == GESTURE_BTN_ZOOM && sum.zoom == 40 &&
                             gestures_mode(&g) == MODE_ZOOM && sum.sx == 0 && sum.sy == 0 &&
                             sum.dx == 0);
    frame(0, 0, 0, 0, 0, 70);
    CHECK("pinch lets go", sum.release == GESTURE_BTN_ZOOM && sum.click == 0);

    /* Pinch in: negative zoom. */
    reset(true, true);
    for (int i = 0; i <= 6; i++) {
        frame(2, 100 + 5 * i, 240, 220 - 5 * i, 240, i * 10);
    }
    frame(0, 0, 0, 0, 0, 70);
    CHECK("pinch in", sum.zoom == -40 && sum.release == GESTURE_BTN_ZOOM);

    /* The reported case: one finger moving, a second finger placed beside it
     * and left resting. The pointer keeps following the first finger and
     * nothing scrolls. Resting is decided 120 ms after the second finger
     * lands (t180); everything held back until then arrives with it. */
    reset(true, true);
    for (int i = 0; i <= 5; i++) {
        frame(1, 100 + 10 * i, 100, 0, 0, i * 10);
    }
    for (int i = 6; i <= 20; i++) {
        frame(2, 100 + 10 * i, 100, 250, 400, i * 10);
    }
    CHECK("resting second finger", sum.dx == 200 && sum.dy == 0 && sum.sx == 0 &&
                                       sum.sy == 0);
    frame(0, 0, 0, 0, 0, 210);
    CHECK("resting second finger, lift", sum.dx == 200 && sum.click == 0);

    /* A short pointer move beside a resting finger, lifted before resting
     * is decided: still sent, at the lift. */
    reset(true, true);
    for (int i = 0; i <= 5; i++) {
        frame(1, 100 + 10 * i, 100, 0, 0, i * 10);
    }
    for (int i = 6; i <= 10; i++) {
        frame(2, 100 + 10 * i, 100, 250, 400, i * 10);
    }
    frame(0, 0, 0, 0, 0, 110);
    CHECK("short move beside a resting finger", sum.dx == 100 && sum.sy == 0 && sum.click == 0);

    /* Recorded: both fingers scrolling, the second starting 50 ms late. Not
     * mistaken for a resting finger: it scrolls, the pointer stays put. */
    reset(true, true);
    for (int i = 0; i <= 12; i++) {
        int late = i > 5 ? i - 5 : 0;

        frame(2, 200, 300 - 5 * i, 120, 300 - 5 * late, i * 10);
    }
    frame(0, 0, 0, 0, 0, 130);
    CHECK("late second finger scrolls", sum.sy < 0 && sum.dx == 0 && sum.dy == 0);

    /* Recorded: the second finger is reported once, then the chip merges
     * it into the first for the rest of the touch. After 100 ms without it
     * the touch scrolls with the finger that's left, and the pointer never
     * moves. */
    reset(true, true);
    frame(1, 200, 300, 0, 0, 0);
    frame(2, 200, 295, 120, 300, 10);
    for (int i = 2; i <= 20; i++) {
        frame(1, 200, 300 - 5 * i, 0, 0, i * 10);
    }
    frame(0, 0, 0, 0, 0, 210);
    CHECK("merged fingers scroll", sum.sy < 0 && sum.dx == 0 && sum.dy == 0);

    /* Recorded: a ghost report puts the second finger 104 px away for one
     * report, then it's back. Ignored: the pair still scrolls. */
    reset(true, true);
    frame(2, 108, 255, 212, 110, 0);
    frame(2, 108, 255, 108, 110, 14);
    frame(2, 108, 255, 212, 110, 15);
    for (int i = 1; i <= 10; i++) {
        frame(2, 108, 255 + 6 * i, 212, 110 + 6 * i, 15 + i * 14);
    }
    frame(0, 0, 0, 0, 0, 170);
    CHECK("ghost leap ignored", sum.sy > 0 && sum.dx == 0 && sum.dy == 0);

    /* A finger that rested long enough to count as resting, then starts
     * moving with the pointer finger: from then on it's a scroll. */
    reset(true, true);
    for (int i = 0; i <= 30; i++) {
        int late = i > 15 ? i - 15 : 0;

        frame(2, 100, 400 - 5 * i, 200, 400 - 5 * late, i * 10);
    }
    frame(0, 0, 0, 0, 0, 310);
    CHECK("rest then scroll", sum.dy < 0 && sum.sy < 0);

    /* The chip reports a far point as the only finger for two frames, then
     * the finger again (it merged two, or swapped). With one finger known
     * the tracker keeps ID 0, so the engine sees two leaps: both ignored.
     * Real movement 100 -> 160, then 170 -> 180 (the step back into place
     * is a leap too): 60 + 10. */
    reset(true, true);
    for (int i = 0; i <= 6; i++) {
        frame(1, 100 + 10 * i, 100, 0, 0, i * 10);
    }
    one(0, 250, 400, 70);
    one(0, 250, 400, 80);
    one(0, 170, 100, 90);
    one(0, 180, 100, 100);
    frame(0, 0, 0, 0, 0, 110);
    CHECK("far point ignored", sum.dx == 70 && sum.dy == 0 && sum.sx == 0);

    /* First finger lifts while a second is down. The chip skips fingers for
     * up to ~100 ms, so only after that does the second take over, from
     * where it is, with no jump. It then moves 30. */
    reset(true, true);
    frame(1, 100, 100, 0, 0, 0);
    frame(2, 100, 100, 200, 200, 10);
    for (uint32_t t = 20; t <= 120; t += 20) {
        one(1, 200, 200, t);
    }
    CHECK("no takeover too early", sum.dx == 0 && sum.dy == 0);
    one(1, 210, 200, 130);
    one(1, 220, 200, 140);
    one(1, 230, 200, 150);
    frame(0, 0, 0, 0, 0, 160);
    CHECK("second finger takes over", sum.dx == 30 && sum.dy == 0 && sum.sx == 0 &&
                                          sum.click == 0);

    /* One report leaps 60 px (two fingers merged), the next is back in
     * place: the leap is ignored, the real way counts, all 16 px of it
     * (100 to 116: past the slop, the way from landing comes too). */
    reset(true, true);
    for (int i = 0; i <= 6; i++) {
        frame(1, 100 + 2 * i, 100, 0, 0, i * 10);
    }
    frame(1, 172, 100, 0, 0, 70);
    frame(1, 114, 100, 0, 0, 80);
    frame(1, 116, 100, 0, 0, 90);
    frame(0, 0, 0, 0, 0, 100);
    CHECK("jump ignored", sum.dx == 16);

    /* A fast flick from rest: every report leaps 50 px. It moves all the
     * way, the first leaps a report or two late. */
    reset(true, true);
    for (int i = 0; i <= 5; i++) {
        frame(1, 100 + 50 * i, 100, 0, 0, i * 10);
    }
    frame(0, 0, 0, 0, 0, 60);
    CHECK("flick from rest", sum.dx == 250 && sum.dy == 0 && sum.press == 0 && sum.click == 0);

    /* A flick mid-stroke, slowing down: 10s, then 60, 30, 10. All of it. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        frame(1, 100 + 10 * i, 200, 0, 0, i * 10);
    }
    frame(1, 240, 200, 0, 0, 90);
    frame(1, 270, 200, 0, 0, 100);
    frame(1, 280, 200, 0, 0, 110);
    frame(0, 0, 0, 0, 0, 120);
    CHECK("flick mid-stroke", sum.dx == 180 && sum.dy == 0);

    /* A leap that then stays put (a merge) is still dropped mid-stroke. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        frame(1, 100 + 10 * i, 200, 0, 0, i * 10);
    }
    frame(1, 240, 200, 0, 0, 90);
    frame(1, 242, 200, 0, 0, 100);
    frame(1, 244, 200, 0, 0, 110);
    frame(0, 0, 0, 0, 0, 120);
    CHECK("merge leap dropped", sum.dx == 82 && sum.dy == 0); /* 80, then 2 */

    /* Tap, then touch again and drag: one press from the tap, held through
     * the drag, let go on lift. No click, so the host never sees a
     * double-click. */
    reset(true, true);
    tap(100, 100, 0);
    frame(1, 105, 100, 0, 0, 200);
    for (int i = 1; i <= 4; i++) {
        frame(1, 105 + 10 * i, 100, 0, 0, 200 + i * 20);
    }
    CHECK("drag held", sum.press == GESTURE_BTN_LEFT && sum.release == 0 && sum.dx == 40);
    frame(0, 0, 0, 0, 0, 300);
    CHECK("drag let go", sum.release == GESTURE_BTN_LEFT && sum.click == 0 && sum.wake == 0);

    /* Tap, then tap again: the held first click lets go, then a second click. */
    reset(true, true);
    tap(100, 100, 0);
    tap(102, 100, 200);
    CHECK("double tap", sum.press == GESTURE_BTN_LEFT && sum.release == GESTURE_BTN_LEFT &&
                            sum.click == GESTURE_BTN_LEFT && sum.wake == 0);

    /* Touch again after the window, with no wake-up in between: the tap
     * lets go at touch-down, and the move is a plain pointer move. */
    reset(true, true);
    tap(100, 100, 0);
    frame(1, 100, 100, 0, 0, 80 + GESTURE_DOUBLE_MS + 50);
    CHECK("late touch lets go", sum.release == GESTURE_BTN_LEFT);
    for (int i = 1; i <= 3; i++) {
        frame(1, 100 + 10 * i, 100, 0, 0, 400 + i * 10);
    }
    frame(0, 0, 0, 0, 0, 450);
    CHECK("late touch moves", sum.dx == 30 && sum.click == 0);

    /* Touch again in time but far away: no drag. */
    reset(true, true);
    tap(100, 100, 0);
    frame(1, 100 + GESTURE_DOUBLE_PX + 10, 100, 0, 0, 150);
    CHECK("far touch lets go", sum.release == GESTURE_BTN_LEFT);

    /* Two fingers land during the window: scrolling, not dragging. */
    reset(true, true);
    tap(100, 100, 0);
    frame(2, 100, 100, 160, 100, 150);
    CHECK("two fingers let go", sum.release == GESTURE_BTN_LEFT);

    /* Zones: the strip is the left edge, 40 px, below the corners; the
     * control center pulls down from the top right corner, the shortcut pad
     * from the top left. */
    CHECK("zone strip", ui_zone_at(0, UI_PULL_H, false) == ZONE_STRIP &&
                            ui_zone_at(UI_STRIP_W - 1, UI_H - 1, false) == ZONE_STRIP);
    CHECK("zone area", ui_zone_at(UI_STRIP_W, 200, false) == ZONE_PAD &&
                           ui_zone_at(UI_W - 1, UI_PULL_H, false) == ZONE_PAD &&
                           ui_zone_at(UI_PULL_X - 1, 0, false) == ZONE_PAD &&
                           ui_zone_at(UI_DECK_W, 0, false) == ZONE_PAD);
    CHECK("zone deck corner", ui_zone_at(0, 0, false) == ZONE_PULL_DECK &&
                                  ui_zone_at(UI_DECK_W - 1, UI_PULL_H - 1, false) ==
                                      ZONE_PULL_DECK &&
                                  ui_zone_at(0, 0, true) == ZONE_PULL_DECK &&
                                  ui_zone_at(0, UI_PULL_H, true) == ZONE_PAD);
    CHECK("zone corner", ui_zone_at(UI_PULL_X, 0, false) == ZONE_PULL &&
                             ui_zone_at(UI_W - 1, UI_PULL_H - 1, false) == ZONE_PULL);
    /* Left-handed: the strip on the right edge, the corner still wins. */
    CHECK("zone strip right", ui_zone_at(UI_W - 1, 200, true) == ZONE_STRIP &&
                                  ui_zone_at(UI_W - UI_STRIP_W, UI_H - 1, true) == ZONE_STRIP &&
                                  ui_zone_at(UI_W - 1, 0, true) == ZONE_PULL);
    /* Dial angles: clockwise from 12 o'clock in 1024ths of a turn, y down;
     * within 2 of the true value at the octants and a 30-degree point. */
    CHECK("dial angle axes", dial_angle(0, -50) == 0 && dial_angle(50, 0) == 256 &&
                                 dial_angle(0, 50) == 512 && dial_angle(-50, 0) == 768);
    CHECK("dial angle diagonals",
          abs(dial_angle(40, -40) - 128) <= 2 && abs(dial_angle(40, 40) - 384) <= 2 &&
              abs(dial_angle(-40, 40) - 640) <= 2 && abs(dial_angle(-40, -40) - 896) <= 2);
    /* 30 degrees (85.3): x = 50, y = -86.6 */
    CHECK("dial angle 30",
          abs(dial_angle(50, -87) - 85) <= 2 && abs(dial_angle(-50, -87) - 939) <= 2);
    CHECK("dial delta wraps", dial_delta(1000, 20) == 44 && dial_delta(20, 1000) == -44 &&
                                  dial_delta(0, 511) == 511 && dial_delta(0, 512) == -512);
    CHECK("dial sin", dial_sin(0) == 0 && dial_sin(256) == 4096 && dial_sin(512) == 0 &&
                          dial_sin(768) == -4096 && abs(dial_sin(85) - 2048) <= 8 &&
                          abs(dial_sin(384) - 2896) <= 2 && dial_sin(1024 + 256) == 4096);
    int px16, py16;

    dial_point(256, 1600, 3200, 3200, &px16, &py16);
    CHECK("dial point", px16 == 4800 && py16 == 3200);

    /* Palm guard: the bottom edge of the area only; the strip keeps its
     * whole length, whichever side it is on. */
    CHECK("palm edge", ui_palm_at(160, UI_H - 1, false) &&
                           ui_palm_at(160, UI_H - UI_PALM_H, false) &&
                           !ui_palm_at(160, UI_H - UI_PALM_H - 1, false) &&
                           !ui_palm_at(160, 200, false));
    /* Turned sideways: 480 x 320, the corners and the palm edge with it. */
    nexus_orient = ORIENT_LEFT;
    CHECK("landscape size", UI_W == 480 && UI_H == 320 && UI_PULL_X == 360);
    CHECK("landscape zones", ui_zone_at(479, 0, false) == ZONE_PULL &&
                                 ui_zone_at(0, 0, false) == ZONE_PULL_DECK &&
                                 ui_zone_at(200, 0, false) == ZONE_PAD &&
                                 ui_zone_at(10, 300, false) == ZONE_STRIP &&
                                 ui_zone_at(479, 300, true) == ZONE_STRIP &&
                                 ui_palm_at(240, 319, false) && !ui_palm_at(240, 279, false));
    nexus_orient = ORIENT_PORTRAIT;
    CHECK("palm not strip", !ui_palm_at(0, UI_H - 1, false) &&
                                !ui_palm_at(UI_W - 1, UI_H - 1, true) &&
                                ui_palm_at(0 + UI_STRIP_W, UI_H - 1, false) &&
                                ui_palm_at(0, UI_H - 1, true));

    /* Scroll direction. Natural: fingers up (sy < 0) -> wheel down (< 0),
     * fingers down -> wheel up, fingers left (sx < 0) -> pan right (> 0). */
    int16_t pan, whl;

    gesture_scroll_dir(0, -10, true, &pan, &whl);
    CHECK("natural up", whl == -10 && pan == 0);
    gesture_scroll_dir(0, 10, true, &pan, &whl);
    CHECK("natural down", whl == 10);
    gesture_scroll_dir(-10, 0, true, &pan, &whl);
    CHECK("natural left", pan == 10 && whl == 0);
    gesture_scroll_dir(0, -10, false, &pan, &whl);
    CHECK("wheel-style up", whl == 10);
    gesture_scroll_dir(-10, 0, false, &pan, &whl);
    CHECK("wheel-style left", pan == -10);

    /* FT6336U frames: count, then P1 XH XL YH YL W M, then P2 XH XL YH YL.
     * XH: event << 6 | x high nibble. YH: id << 4 | y high nibble. */
    struct ft_point fp[2], fq[2];
    uint8_t one[FT6336_FRAME_LEN] = {1, 0x81, 0x2C, 0x01, 0xE0, 0, 0};          /* contact, id 0, (300, 480) */
    uint8_t two[FT6336_FRAME_LEN] = {2, 0x80, 0x10, 0x00, 0x20, 0, 0, 0x80, 0x40, 0x10, 0x50};
    uint8_t lifted[FT6336_FRAME_LEN] = {1, 0x40, 0x10, 0x00, 0x20, 0, 0};       /* event 1: lift */
    uint8_t bad_id[FT6336_FRAME_LEN] = {1, 0x80, 0x10, 0xF0, 0x20, 0, 0};       /* id 15 */
    uint8_t garbage[FT6336_FRAME_LEN] = {0x0F, 0x80, 0x10, 0x00, 0x20, 0, 0};   /* 15 points */

    CHECK("frame one", ft6336_parse(one, fp) == 1 && fp[0].x == 300 && fp[0].y == 480 &&
                           fp[0].id == 0);
    CHECK("frame two", ft6336_parse(two, fp) == 2 && fp[0].x == 16 && fp[0].y == 32 &&
                           fp[1].x == 64 && fp[1].y == 80 && fp[1].id == 1);
    CHECK("frame lifted", ft6336_parse(lifted, fp) == 0);
    CHECK("frame bad id", ft6336_parse(bad_id, fp) == 0);
    CHECK("frame garbage count", ft6336_parse(garbage, fp) == 0);

    /* Repeat detection: same fingers in the same places only. */
    uint8_t n1 = ft6336_parse(two, fp), n2 = ft6336_parse(two, fq);

    CHECK("same frame", ft6336_same(n1, fp, n2, fq));
    fq[1].y++;
    CHECK("moved frame", !ft6336_same(n1, fp, n2, fq));
    CHECK("fewer fingers", !ft6336_same(1, fp, 2, fp));

    /* Weight and area: P1 from bytes 5-6, P2 from bytes 11-12. */
    uint8_t wa[FT6336_FRAME_LEN] = {2, 0x80, 0x10, 0x00, 0x20, 0x33, 0x50,
                                    0x80, 0x40, 0x10, 0x50, 0x44, 0x70};

    CHECK("weight and area", ft6336_parse(wa, fp) == 2 && fp[0].weight == 0x33 &&
                                 fp[0].area == 5 && fp[1].weight == 0x44 && fp[1].area == 7);

    /* Tracking: the chip swaps IDs between two fingers side by side; the
     * tracker keeps each finger's ID by where it was. */
    struct ft_track trk = {0};
    struct ft_point a[2] = {{100, 200, 0, 0, 0}, {160, 200, 1, 0, 0}};

    ft6336_track(&trk, 2, a);
    CHECK("track start", a[0].id == 0 && a[1].id == 1);
    struct ft_point b[2] = {{162, 200, 0, 0, 0}, {102, 200, 1, 0, 0}}; /* chip swapped */

    ft6336_track(&trk, 2, b);
    CHECK("track swap", b[0].id == 1 && b[1].id == 0);

    /* One finger lifts: the one left keeps its ID. */
    struct ft_point c[1] = {{163, 201, 0, 0, 0}};

    ft6336_track(&trk, 1, c);
    CHECK("track one left", c[0].id == 1);

    /* A second finger lands: the nearer point keeps the old ID. */
    struct ft_point d[2] = {{40, 300, 0, 0, 0}, {164, 202, 1, 0, 0}};

    ft6336_track(&trk, 2, d);
    CHECK("track lands", d[1].id == 1 && d[0].id == 0);

    /* All lift, a new touch: numbered from 0 again. */
    ft6336_track(&trk, 0, d);
    struct ft_point e[1] = {{250, 250, 7, 0, 0}};

    ft6336_track(&trk, 1, e);
    CHECK("track new touch", e[0].id == 0);

    /* Alternating single reports, as recorded: each goes to the nearer of
     * the two fingers seen, whatever ID the chip gave it. */
    struct ft_track t2 = {0};
    struct ft_point pair[2] = {{225, 199, 0, 0, 0}, {151, 300, 1, 0, 0}};
    struct ft_point only_b[1] = {{152, 296, 0, 0, 0}};
    struct ft_point only_a[1] = {{226, 195, 1, 0, 0}};

    ft6336_track(&t2, 2, pair);
    ft6336_track(&t2, 1, only_b);
    CHECK("track only B", only_b[0].id == 1);
    ft6336_track(&t2, 1, only_a);
    CHECK("track only A", only_a[0].id == 0);

    /* With one finger known, a single point is that finger however far it
     * is: a second ID only comes from a report of two. */
    struct ft_track t3 = {0};
    struct ft_point s1[1] = {{100, 100, 0, 0, 0}};
    struct ft_point s2[1] = {{250, 400, 5, 0, 0}};

    ft6336_track(&t3, 1, s1);
    ft6336_track(&t3, 1, s2);
    CHECK("track one finger stays one", s2[0].id == 0);

    /* Ghost reports: two points sharing an exact x or y, as recorded. */
    struct ft_point gh1[2] = {{306, 397, 1, 0, 0}, {306, 270, 0, 0, 0}};
    struct ft_point gh2[2] = {{205, 105, 0, 0, 0}, {205, 105, 1, 0, 0}};
    struct ft_point real[2] = {{108, 255, 0, 0, 0}, {212, 110, 1, 0, 0}};

    CHECK("ghost same x", ft6336_ghost(2, gh1));
    CHECK("ghost same point", ft6336_ghost(2, gh2));
    CHECK("not a ghost", !ft6336_ghost(2, real) && !ft6336_ghost(1, gh2));

    /* A touch out of the blue counts from its second scan; near another, at once. */
    struct ft_lone ln = {0};
    struct ft_point at = {416, 149, 0, 0, 0}, on = {420, 150, 0, 0, 0};

    CHECK("lone waits", ft6336_lone(&ln, 1, &at, 9000));
    CHECK("lone same scan", ft6336_lone(&ln, 1, &at, 9010));
    CHECK("lone gone", !ft6336_lone(&ln, 0, &at, 9013) && !ln.held);
    CHECK("tap again counts", !ft6336_lone(&ln, 1, &at, 9900));
    CHECK("then the next", !ft6336_lone(&ln, 0, &at, 9913) && !ft6336_lone(&ln, 1, &at, 11300));
    CHECK("finger resting", ft6336_lone(&ln, 1, &at, 20000) &&
                                !ft6336_lone(&ln, 1, &at, 20020) &&
                                !ft6336_lone(&ln, 1, &at, 21000));
    CHECK("finger moving", ft6336_lone(&ln, 1, &at, 30000) &&
                               !ft6336_lone(&ln, 1, &on, 30013));

    /* Pointer shaping (pointer.h). A steady stroke passes untouched. */
    struct pointer_shape ps = {0};
    int16_t px, py;
    int tot = 0;

    for (int i = 0; i < 5; i++) {
        px = 3;
        py = -2;
        pointer_pace(&ps, &px, &py, 3, false);
        CHECK("pace steady", px == 3 && py == -2 && ps.carry_x == 0 && ps.carry_y == 0);
    }

    /* A held-back start of 15 px goes out over reports, none of it lost, in
     * the same direction; a lift sends the rest at once. */
    ps = (struct pointer_shape){0};
    px = 15;
    py = 5;
    pointer_pace(&ps, &px, &py, 3, false);
    CHECK("pace start capped", px == 6 && py == 2 && ps.carry_x == 9 && ps.carry_y == 3);
    tot = px;
    px = 3;
    py = 1;
    pointer_pace(&ps, &px, &py, 3, false);
    tot += px;
    CHECK("pace drains", px == 6 && ps.carry_x == 6);
    px = 0;
    py = 0;
    pointer_pace(&ps, &px, &py, 0, true);
    tot += px;
    CHECK("pace flush", tot == 18 && ps.carry_x == 0 && ps.carry_y == 0);

    /* A scroll taking over drops what was still to go. */
    px = 20;
    py = 0;
    pointer_pace(&ps, &px, &py, 2, false);
    pointer_drop(&ps);
    CHECK("pace dropped", ps.carry_x == 0 && ps.turn_x == 0);

    /* A 1 px turn waits: undone it cancels, confirmed it goes. */
    int16_t held = 0;
    int8_t dir = 0;

    CHECK("turn first", pointer_turn(3, &held, &dir) == 3 && dir == 1);
    CHECK("turn held", pointer_turn(-1, &held, &dir) == 0 && held == -1);
    CHECK("turn cancels", pointer_turn(1, &held, &dir) == 0 && held == 0 && dir == 1);
    CHECK("turn held again", pointer_turn(-1, &held, &dir) == 0);
    CHECK("turn confirmed", pointer_turn(-1, &held, &dir) == -2 && dir == -1);
    CHECK("turn 2 px goes", pointer_turn(2, &held, &dir) == 2 && dir == 1);
    CHECK("turn same way 1 px", pointer_turn(1, &held, &dir) == 1);

    /* Acceleration by the finger's own speed, over two reports, capped. */
    ps = (struct pointer_shape){0};
    for (int i = 0; i < 12; i++) {
        pointer_accel(&ps, 3, 13, 24);
    }
    int32_t acc = pointer_accel(&ps, 3, 13, 24); /* 3 px / 13 ms = 230, less 50 */

    CHECK("accel steady", acc == 179 || acc == 180);
    ps = (struct pointer_shape){0};
    CHECK("accel slow none", pointer_accel(&ps, 0, 13, 24) == 0);
    for (int i = 0; i < 12; i++) {
        pointer_accel(&ps, 200, 13, 24);
    }
    CHECK("accel capped", pointer_accel(&ps, 200, 13, 24) == 2400);
    CHECK("accel dt 0 safe", pointer_accel(&ps, 5, 0, 24) == 2400);

    /* One report far above the recent speed counts for at most twice it. */
    ps = (struct pointer_shape){0};
    for (int i = 0; i < 12; i++) {
        pointer_accel(&ps, 5, 13, 24); /* ~385 */
    }
    acc = pointer_accel(&ps, 40, 13, 24);
    CHECK("accel spike clamped", acc < 700 && acc > 400);
    ps = (struct pointer_shape){0};
    CHECK("accel floor from rest", pointer_accel(&ps, 40, 13, 24) == 750 / 2 - 50);

    puts("gestures, zones, frames, tracking and pointer: all passed");
    return 0;
}
