/*
 * The screen (layout.h), in the NEXUS palette:
 *
 *   status bar   NEXUS wordmark, what the touch is doing (SCROLL / ZOOM /
 *                DRAG), connection (USB or BT1-5, mint when connected) and
 *                battery
 *   touch area   a faint dot grid, so the glass reads as a trackpad
 *   strip        rounded, chevrons and a grip; they light up while a finger
 *                scrolls on it
 *
 * Drawn once at boot; afterwards only the small parts that change are
 * redrawn, so the touch path never waits on a big SPI write.
 *
 * Backlight on PWM: full while in use, dims, then off with the panel. On
 * battery, after longer still, deep sleep (nRF System OFF): the panel is
 * held in reset (its sleep state) and the touch chip's interrupt line is
 * the wake source. A touch restarts the touchpad, about a second.
 */
#include <stdio.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/poweroff.h>

#include <zmk/event_manager.h>
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
#include <zmk/battery.h>
#include <zmk/events/battery_state_changed.h>
#endif
#include <zmk/endpoints.h>
#include <zmk/events/endpoint_changed.h>
#if IS_ENABLED(CONFIG_ZMK_BLE)
#include <zmk/ble.h>
#include <zmk/events/ble_active_profile_changed.h>
#endif
#if IS_ENABLED(CONFIG_ZMK_USB)
#include <zmk/usb.h>
#include <zmk/events/usb_conn_state_changed.h>
#endif

#include "font5x7.h"
#include "layout.h"
#include "ui.h"

LOG_MODULE_REGISTER(nexus_ui, LOG_LEVEL_INF);

/* RGB565, sent MSB first. */
#define C_PAD 0x0843    /* #0B0B1E indigo night */
#define C_PANEL 0x10A7  /* #16163A */
#define C_GRID 0x18E9   /* #1E1E48 */
#define C_ACCENT 0x071F /* #00E0FF cyan */
#define C_MAGENTA 0xD19F /* #D633FF */
#define C_MINT 0x5FF8   /* #5CFFC0 */
#define C_AMBER 0xFD84  /* #FFB020 */
#define C_RED 0xFA0C    /* #FF4060 */
#define C_DIM 0x8C57    /* #8A8AB8 */
#define C_WHITE 0xFFFF

#define GAP 4
#define ROWS 8      /* rows per full-width display write */
#define SCALE 2     /* status bar text: 10x14 px glyphs */
#define TEXT_Y ((UI_BAR_H - 7 * SCALE) / 2)

/* Status bar slots, x and width. */
#define WORD_X 10
#define MODE_X 84
#define MODE_W 72 /* "SCROLL" */
#define CONN_X 176
#define CONN_W 34 /* "BT5", "USB" */
#define BATT_X 222
#define PCT_X 250
#define PCT_W 46 /* "100%" */

/* Strip, drawn inside its touch zone. */
#define STRIP_X (UI_STRIP_X + GAP)
#define STRIP_W (UI_STRIP_W - 2 * GAP)
#define STRIP_TOP (UI_BAR_H + 2 * GAP)
#define STRIP_BOTTOM (UI_H - 2 * GAP)
#define STRIP_R 10

BUILD_ASSERT(CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S > CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S,
             "the backlight must dim before it turns off");
BUILD_ASSERT(CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S == 0 ||
                 CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S > CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S,
             "deep sleep comes after the backlight is off");
BUILD_ASSERT(CONFIG_NEXUS_TOUCHPAD_BL_FULL <= 100 && CONFIG_NEXUS_TOUCHPAD_BL_DIM <= 100,
             "backlight levels are percent");

static const struct device *const disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct pwm_dt_spec bl = PWM_DT_SPEC_GET(DT_NODELABEL(backlight));
static const struct gpio_dt_spec touch_int = GPIO_DT_SPEC_GET(DT_NODELABEL(touch), int_gpios);
static const struct gpio_dt_spec lcd_reset =
    GPIO_DT_SPEC_GET(DT_PARENT(DT_CHOSEN(zephyr_display)), reset_gpios);

static uint8_t buf[UI_W * ROWS * 2];
static bool ready;

/* --- drawing ------------------------------------------------------------ */

static void put(int i, uint16_t c) {
    buf[2 * i] = c >> 8;
    buf[2 * i + 1] = c & 0xFF;
}

/* buf holds w x h pixels: send them to (x, y). */
static void blit(int x, int y, int w, int h) {
    struct display_buffer_descriptor desc = {
        .buf_size = w * h * 2,
        .width = w,
        .height = h,
        .pitch = w,
    };

    display_write(disp, x, y, &desc, buf);
}

static void fill(int x, int y, int w, int h, uint16_t c) {
    int rows = MIN(h, (int)sizeof(buf) / (w * 2));

    for (int i = 0; i < w * rows; i++) {
        put(i, c);
    }
    for (int r = 0; r < h; r += rows) {
        blit(x, y + r, w, MIN(rows, h - r));
    }
}

static int text_w(const char *s) {
    int n = strlen(s);

    return n ? n * 6 * SCALE - SCALE : 0;
}

/* s at SCALE, fg on bg, from (x, y); width w (at least the text's), the
 * rest filled with bg so a shorter string clears a longer one. */
static void text(int x, int y, int w, const char *s, uint16_t fg, uint16_t bg) {
    int h = 7 * SCALE;
    int rows = MIN(h, (int)sizeof(buf) / (w * 2));
    int n = strlen(s);

    for (int r0 = 0; r0 < h; r0 += rows) {
        int nr = MIN(rows, h - r0);

        for (int ry = 0; ry < nr; ry++) {
            int row = (r0 + ry) / SCALE;

            for (int px = 0; px < w; px++) {
                int ci = px / (6 * SCALE), col = (px % (6 * SCALE)) / SCALE;
                bool on = ci < n && col < 5 && font5x7_on(s[ci], col, row);

                put(ry * w + px, on ? fg : bg);
            }
        }
        blit(x, y + r0, w, nr);
    }
}

static int isqrt(int v) {
    int r = 0;

    while ((r + 1) * (r + 1) <= v) {
        r++;
    }
    return r;
}

/* Rectangle with rounded ends, r px radius, over bg. */
static void round_rect(int x, int y, int w, int h, int r, uint16_t c) {
    for (int i = 0; i < r; i++) {
        int dy = r - i;
        int in = r - isqrt(r * r - dy * dy);

        fill(x + in, y + i, w - 2 * in, 1, c);
        fill(x + in, y + h - 1 - i, w - 2 * in, 1, c);
    }
    fill(x, y + r, w, h - 2 * r, c);
}

/* Chevron pointing up or down, tip at (cx, tip_y). */
static void chevron(int cx, int tip_y, int size, bool up, uint16_t c) {
    for (int i = 0; i < size; i++) {
        fill(cx - i, up ? tip_y + i : tip_y - i, 2 * i + 1, 1, c);
    }
}

/* The strip's marks: chevrons and grip, bright while in use. */
static void strip_marks(bool active) {
    uint16_t c = active ? C_WHITE : C_ACCENT;
    int cx = STRIP_X + STRIP_W / 2, cy = (STRIP_TOP + STRIP_BOTTOM) / 2;

    chevron(cx, STRIP_TOP + 12, 7, true, c);
    chevron(cx, STRIP_BOTTOM - 12, 7, false, c);
    for (int i = -1; i <= 1; i++) {
        fill(cx - 7, cy + i * 8, 14, 2, c);
    }
}

/* --- status bar ----------------------------------------------------------- */

static void draw_mode(enum gesture_mode mode) {
    static const char *const label[] = {
        [MODE_IDLE] = "", [MODE_POINT] = "", [MODE_DRAG] = "DRAG",
        [MODE_SCROLL] = "SCROLL", [MODE_ZOOM] = "ZOOM",
    };

    text(MODE_X, TEXT_Y, MODE_W, label[mode], C_MAGENTA, C_PANEL);
}

static void draw_battery(void) {
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    int pct = zmk_battery_state_of_charge();
    uint16_t c = pct > 50 ? C_MINT : pct > 20 ? C_AMBER : C_RED;
    int y = (UI_BAR_H - 12) / 2;
    char s[5];

    /* Outline 20x12, a nub, and a fill for the charge. */
    fill(BATT_X, y, 20, 1, C_DIM);
    fill(BATT_X, y + 11, 20, 1, C_DIM);
    fill(BATT_X, y, 1, 12, C_DIM);
    fill(BATT_X + 19, y, 1, 12, C_DIM);
    fill(BATT_X + 20, y + 4, 2, 4, C_DIM);
    fill(BATT_X + 2, y + 2, 16, 8, C_PANEL);
    if (pct > 0) {
        fill(BATT_X + 2, y + 2, MAX(1, pct * 16 / 100), 8, c);
    }
    snprintf(s, sizeof(s), "%d%%", pct);
    text(PCT_X, TEXT_Y, PCT_W, s, C_WHITE, C_PANEL);
#endif
}

static void draw_connection(void) {
    char s[4] = "--";
    bool up = false;
    struct zmk_endpoint_instance ep = zmk_endpoint_get_selected();

    if (ep.transport == ZMK_TRANSPORT_USB) {
        strcpy(s, "USB");
#if IS_ENABLED(CONFIG_ZMK_USB)
        up = zmk_usb_is_hid_ready();
#endif
    }
#if IS_ENABLED(CONFIG_ZMK_BLE)
    else if (ep.transport == ZMK_TRANSPORT_BLE) {
        snprintf(s, sizeof(s), "BT%d", ep.ble.profile_index + 1);
        up = zmk_ble_active_profile_is_connected();
    }
#endif
    text(CONN_X, TEXT_Y, CONN_W, s, up ? C_MINT : C_DIM, C_PANEL);
}

static void status_work_fn(struct k_work *work) {
    if (ready) {
        draw_connection();
        draw_battery();
    }
}

static K_WORK_DEFINE(status_work, status_work_fn);

static int ui_event(const zmk_event_t *eh) {
    k_work_submit(&status_work);
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(nexus_touchpad_ui, ui_event);
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_endpoint_changed);
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_battery_state_changed);
#endif
#if IS_ENABLED(CONFIG_ZMK_BLE)
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_ble_active_profile_changed);
#endif
#if IS_ENABLED(CONFIG_ZMK_USB)
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_usb_conn_state_changed);
#endif

/* --- hooks from the trackpad (system work queue) ------------------------- */

void ui_mode(enum gesture_mode mode) {
    if (ready) {
        draw_mode(mode);
    }
}

void ui_strip(bool active) {
    if (ready) {
        strip_marks(active);
    }
}

/* --- backlight and sleep -------------------------------------------------- */

enum bl_state { BL_FULL, BL_DIM, BL_OFF };
static enum bl_state bl_state;

static void backlight(int percent) {
    pwm_set_pulse_dt(&bl, (uint64_t)bl.period * percent / 100);
}

static void deep_sleep(void) {
    LOG_INF("deep sleep: touch to wake");
    backlight(0);
    /* Reset is the panel's own sleep state; holding it there costs least. */
    gpio_pin_configure_dt(&lcd_reset, GPIO_OUTPUT_ACTIVE);
    /* The touch chip keeps scanning slowly and pulls INT on a touch: that
     * level wakes the nRF, which then boots from the start. */
    gpio_pin_interrupt_configure_dt(&touch_int, GPIO_INT_LEVEL_ACTIVE);
    sys_poweroff();
}

static void idle_work_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(idle_work, idle_work_fn);

static void idle_work_fn(struct k_work *work) {
    if (!ready) {
        return;
    }
    switch (bl_state) {
    case BL_FULL:
        bl_state = BL_DIM;
        backlight(CONFIG_NEXUS_TOUCHPAD_BL_DIM);
        k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S -
                                                CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S));
        break;
    case BL_DIM:
        bl_state = BL_OFF;
        backlight(0);
        display_blanking_on(disp); /* panel off too; it keeps the picture */
        if (CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S) {
            k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S -
                                                    CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S));
        }
        break;
    case BL_OFF:
#if IS_ENABLED(CONFIG_ZMK_USB)
        if (zmk_usb_is_powered()) {
            /* Plugged in: stay awake, look again later. */
            k_work_reschedule(&idle_work, K_SECONDS(60));
            break;
        }
#endif
        deep_sleep();
        break;
    }
}

void ui_activity(void) {
    if (ready && bl_state != BL_FULL) {
        if (bl_state == BL_OFF) {
            display_blanking_off(disp);
        }
        bl_state = BL_FULL;
        backlight(CONFIG_NEXUS_TOUCHPAD_BL_FULL);
    }
    k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S));
}

/* --- boot ----------------------------------------------------------------- */

static int ui_init(void) {
    if (!device_is_ready(disp) || !pwm_is_ready_dt(&bl)) {
        LOG_ERR("display or backlight PWM not ready");
        return 0;
    }

    /* Touch area with its dot grid. */
    fill(0, 0, UI_W, UI_H, C_PAD);
    for (int y = UI_BAR_H + 24; y < UI_H - 8; y += 32) {
        for (int x = UI_STRIP_X + UI_STRIP_W + 24; x < UI_W - 8; x += 32) {
            fill(x, y, 2, 2, C_GRID);
        }
    }

    /* Status bar, with a cyan rule under it. */
    fill(0, 0, UI_W, UI_BAR_H, C_PANEL);
    fill(0, UI_BAR_H, UI_W, 1, C_ACCENT);
    text(WORD_X, TEXT_Y, text_w("NEXUS"), "NEXUS", C_ACCENT, C_PANEL);

    /* Strip. */
    round_rect(STRIP_X, STRIP_TOP, STRIP_W, STRIP_BOTTOM - STRIP_TOP, STRIP_R, C_PANEL);
    strip_marks(false);

    display_blanking_off(disp);
    bl_state = BL_FULL;
    backlight(CONFIG_NEXUS_TOUCHPAD_BL_FULL);
    ready = true;
    k_work_submit(&status_work);
    k_work_reschedule(&idle_work, K_SECONDS(CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S));
    LOG_INF("ui drawn");
    return 0;
}

SYS_INIT(ui_init, APPLICATION, 99);
