/*
 * The screen: touch area, scroll strip and three soft buttons (layout.h),
 * drawn once at boot; a button lights up while held. Backlight on PWM:
 * full while in use, dims after a while idle, then turns off. A touch
 * brings it back. Colours are the NEXUS palette.
 */
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "layout.h"
#include "ui.h"

LOG_MODULE_REGISTER(nexus_ui, LOG_LEVEL_INF);

/* RGB565, sent MSB first. */
#define C_PAD 0x0843    /* #0B0B1E indigo night */
#define C_PANEL 0x10A7  /* #16163A */
#define C_ACCENT 0x071F /* #00E0FF cyan */
#define C_PRESS 0xD19F  /* #D633FF magenta */

#define GAP 4
#define ROWS 8 /* rows per display write */

static const struct device *const disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct pwm_dt_spec bl = PWM_DT_SPEC_GET(DT_NODELABEL(backlight));

static uint8_t buf[UI_W * ROWS * 2];
static bool ready;
static uint8_t shown; /* buttons currently drawn pressed */

static void fill(int x, int y, int w, int h, uint16_t c) {
    int rows = MIN(h, ROWS);

    for (int i = 0; i < w * rows; i++) {
        buf[2 * i] = c >> 8;
        buf[2 * i + 1] = c & 0xFF;
    }
    for (int r = 0; r < h; r += rows) {
        int n = MIN(rows, h - r);
        struct display_buffer_descriptor desc = {
            .buf_size = w * n * 2,
            .width = w,
            .height = n,
            .pitch = w,
        };

        display_write(disp, x, y + r, &desc, buf);
    }
}

/* Chevron pointing up or down, tip at (cx, tip_y). */
static void chevron(int cx, int tip_y, int size, bool up, uint16_t c) {
    for (int i = 0; i < size; i++) {
        fill(cx - i, up ? tip_y + i : tip_y - i, 2 * i + 1, 1, c);
    }
}

static void button(int i, bool pressed) {
    int w3 = UI_W / 3;
    int x = i * w3 + GAP / 2;
    int w = (i == 2 ? UI_W - 2 * w3 : w3) - GAP;
    int y = UI_BTN_Y + GAP;
    int h = UI_BTN_H - 2 * GAP;

    fill(x, y, w, h, pressed ? C_PRESS : C_PANEL);
    if (!pressed) {
        fill(x + w / 2 - 12, y + h / 2 - 2, 24, 4, C_ACCENT);
    }
}

static const uint8_t button_mask[3] = {GESTURE_BTN_LEFT, GESTURE_BTN_MIDDLE, GESTURE_BTN_RIGHT};

void ui_buttons(uint8_t mask) {
    if (!ready) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        if ((mask ^ shown) & button_mask[i]) {
            button(i, mask & button_mask[i]);
        }
    }
    shown = mask;
}

/* Backlight: full -> dim -> off. */

enum bl_state { BL_FULL, BL_DIM, BL_OFF };
static enum bl_state bl_state;

static void backlight(int percent) {
    pwm_set_pulse_dt(&bl, (uint64_t)bl.period * percent / 100);
}

static void idle_work_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(idle_work, idle_work_fn);

static void idle_work_fn(struct k_work *work) {
    if (!ready) {
        return;
    }
    if (bl_state == BL_FULL) {
        bl_state = BL_DIM;
        backlight(CONFIG_NEXUS_TOUCHPAD_BL_DIM);
        k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S -
                                                CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S));
    } else if (bl_state == BL_DIM) {
        bl_state = BL_OFF;
        backlight(0);
    }
}

void ui_activity(void) {
    if (ready && bl_state != BL_FULL) {
        bl_state = BL_FULL;
        backlight(CONFIG_NEXUS_TOUCHPAD_BL_FULL);
    }
    k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S));
}

static int ui_init(void) {
    if (!device_is_ready(disp) || !pwm_is_ready_dt(&bl)) {
        LOG_ERR("display or backlight PWM not ready");
        return 0;
    }

    fill(0, 0, UI_W, UI_H, C_PAD);

    /* Scroll strip with a chevron at each end and a grip in the middle. */
    int sx = UI_STRIP_X + GAP / 2, sw = UI_STRIP_W - GAP, sh = UI_BTN_Y - GAP;
    int cx = sx + sw / 2;

    fill(sx, GAP, sw, sh - GAP, C_PANEL);
    chevron(cx, GAP + 14, 10, true, C_ACCENT);
    chevron(cx, sh - 14, 10, false, C_ACCENT);
    for (int i = -1; i <= 1; i++) {
        fill(cx - 10, sh / 2 + i * 8, 20, 2, C_ACCENT);
    }

    for (int i = 0; i < 3; i++) {
        button(i, false);
    }

    display_blanking_off(disp);
    bl_state = BL_FULL;
    backlight(CONFIG_NEXUS_TOUCHPAD_BL_FULL);
    ready = true;
    k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S));
    LOG_INF("ui drawn");
    return 0;
}

SYS_INIT(ui_init, APPLICATION, 99);
