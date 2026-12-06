/* Host test for src/gestures.c. CI: gcc -Wall -Werror -Isrc tests/gestures_test.c src/gestures.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "gestures.h"
#include "layout.h"

struct totals {
    int dx, dy, sx, sy;
    uint8_t press, release, click;
};

static struct gestures g;
static struct totals sum;

static void reset(bool tap, bool long_press) {
    struct gesture_cfg cfg = {.tap_to_click = tap, .long_press_right = long_press};

    gestures_init(&g, &cfg);
    memset(&sum, 0, sizeof(sum));
}

static void frame(uint8_t n, int x1, int y1, int x2, int y2, uint32_t t) {
    struct gesture_point pts[2] = {{x1, y1}, {x2, y2}};
    struct gesture_out out;

    gestures_update(&g, n, pts, t, &out);
    sum.dx += out.dx;
    sum.dy += out.dy;
    sum.sx += out.sx;
    sum.sy += out.sy;
    sum.press |= out.press;
    sum.release |= out.release;
    sum.click |= out.click;
}

#define CHECK(name, cond)                                                                          \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            printf("FAIL %s: %s\n", name, #cond);                                                  \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    /* Tap: left click, no movement. */
    reset(true, true);
    frame(1, 100, 100, 0, 0, 0);
    frame(1, 101, 100, 0, 0, 50);
    frame(0, 0, 0, 0, 0, 100);
    CHECK("tap", sum.click == GESTURE_BTN_LEFT && sum.dx == 0 && sum.dy == 0);

    /* Drag one finger 30 px right: pointer moves once past the slop, no click. */
    reset(true, true);
    for (int i = 0; i <= 6; i++) {
        frame(1, 100 + 5 * i, 200, 0, 0, i * 10);
    }
    frame(0, 0, 0, 0, 0, 80);
    /* Steps of 5: the second one (10 px from start) crosses the slop, and
     * counts; the first does not. 5 steps x 5 px. */
    CHECK("move", sum.dx == 25 && sum.dy == 0 && sum.click == 0);

    /* Hold still 600 ms: right click. */
    reset(true, true);
    frame(1, 50, 50, 0, 0, 0);
    frame(1, 52, 51, 0, 0, 300);
    frame(0, 0, 0, 0, 0, 600);
    CHECK("long press", sum.click == GESTURE_BTN_RIGHT);

    /* Same hold with long-press off: nothing. */
    reset(true, false);
    frame(1, 50, 50, 0, 0, 0);
    frame(0, 0, 0, 0, 0, 600);
    CHECK("long press off", sum.click == 0);

    /* Two fingers drag up 40 px: scroll only. */
    reset(true, true);
    for (int i = 0; i <= 8; i++) {
        frame(2, 100, 300 - 5 * i, 160, 300 - 5 * i, i * 10);
    }
    frame(0, 0, 0, 0, 0, 100);
    CHECK("scroll", sum.sy == -35 && sum.sx == 0 && sum.dx == 0 && sum.dy == 0 &&
                        sum.click == 0);

    /* Second finger lands late: the centroid jump is not a movement. */
    reset(true, true);
    frame(1, 100, 300, 0, 0, 0);
    frame(2, 100, 300, 200, 300, 20);
    frame(2, 100, 300, 200, 300, 40);
    frame(0, 0, 0, 0, 0, 60);
    CHECK("finger lands", sum.sx == 0 && sum.dx == 0 && sum.click == GESTURE_BTN_RIGHT);

    /* Finger left behind after a scroll does not move the pointer. */
    reset(true, true);
    for (int i = 0; i <= 4; i++) {
        frame(2, 100, 300 - 5 * i, 160, 300 - 5 * i, i * 10);
    }
    for (int i = 0; i <= 4; i++) {
        frame(1, 100 + 10 * i, 280, 0, 0, 50 + i * 10);
    }
    frame(0, 0, 0, 0, 0, 120);
    CHECK("leftover finger", sum.dx == 0 && sum.dy == 0);

    /* Tap, then touch again and drag: left held through the drag. */
    reset(true, true);
    frame(1, 100, 100, 0, 0, 0);
    frame(0, 0, 0, 0, 0, 80);
    sum.click = 0;
    frame(1, 105, 100, 0, 0, 200);
    for (int i = 1; i <= 4; i++) {
        frame(1, 105 + 10 * i, 100, 0, 0, 200 + i * 10);
    }
    CHECK("drag press", sum.press == GESTURE_BTN_LEFT && sum.release == 0 && sum.dx > 0);
    frame(0, 0, 0, 0, 0, 300);
    CHECK("drag release", sum.release == GESTURE_BTN_LEFT && sum.click == 0);

    /* Tap, then tap again: a double click, not a drag. */
    reset(true, true);
    frame(1, 100, 100, 0, 0, 0);
    frame(0, 0, 0, 0, 0, 80);
    frame(1, 102, 100, 0, 0, 200);
    frame(0, 0, 0, 0, 0, 260);
    CHECK("double tap", sum.click == GESTURE_BTN_LEFT && sum.press == 0);

    /* Zones: corners and edges of each area. */
    CHECK("zone pad", ui_zone_at(0, 0) == ZONE_PAD && ui_zone_at(UI_STRIP_X - 1, UI_BTN_Y - 1) ==
                                                          ZONE_PAD);
    CHECK("zone strip", ui_zone_at(UI_STRIP_X, 0) == ZONE_STRIP &&
                            ui_zone_at(UI_W - 1, UI_BTN_Y - 1) == ZONE_STRIP);
    CHECK("zone buttons", ui_zone_at(0, UI_BTN_Y) == ZONE_LEFT &&
                              ui_zone_at(UI_W / 2, UI_H - 1) == ZONE_MIDDLE &&
                              ui_zone_at(UI_W - 1, UI_BTN_Y) == ZONE_RIGHT);
    CHECK("zone masks", ui_zone_button(ZONE_LEFT) == GESTURE_BTN_LEFT &&
                            ui_zone_button(ZONE_RIGHT) == GESTURE_BTN_RIGHT &&
                            ui_zone_button(ZONE_MIDDLE) == GESTURE_BTN_MIDDLE &&
                            ui_zone_button(ZONE_PAD) == 0 && ui_zone_button(ZONE_STRIP) == 0);

    puts("gestures and zones: all passed");
    return 0;
}
