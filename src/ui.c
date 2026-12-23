/*
 * The screen (layout.h), in Apple's dark palette and type sizes:
 *
 *   home     the glass as a trackpad, nothing else: the VAIBHAV TECH mark in
 *            the middle, the scroll strip on the left, a short bar in each
 *            top corner to pull from, and a pill at the top that says
 *            Scroll / Zoom / Drag only while that's happening
 *   control  pulled down from the top right corner, like an iPhone's: NEXUS,
 *   center   connection and battery along the top, then tiles for Bluetooth
 *            (tap: next device; hold: forget it), battery, a brightness
 *            slider, output (tap: USB or Bluetooth), screen off, and a
 *            Settings button. Swipe up or tap an empty spot to close.
 *   settings pointer and scroll speed, natural scrolling, tap to click, and
 *            how soon the screen dims; kept in settings, applied at once.
 *   shortcut pulled down from the top left corner (or the control center's
 *   pad      Shortcuts button): pages of 12 keys (shortcuts.c) that send
 *            shortcuts or open apps. Swipe sideways for the next page; swipe
 *            up (or right from the first page) back to the trackpad. Pull
 *            the top right corner down for the control center, as on the
 *            trackpad.
 *
 * Every shape is painted a band of rows at a time from a function that
 * gives each pixel's colour, with anti-aliased edges and text
 * (font_aa.h). Two band buffers: while one goes out over SPI (a blitter
 * thread), the next is being worked out, from one shape to the next too:
 * drawing waits for the SPI only before the panel's own commands. A whole
 * page is put together band by band (compose), so every pixel goes over the
 * SPI once: ~0.08 s at 32 MHz, ~0.15 s at the dongle build's 16. Pages are
 * drawn whole only when they change; afterwards only the small parts that
 * change are redrawn.
 *
 * All drawing runs on its own low-priority work queue. The trackpad's hooks
 * only note what changed and queue it, so a redraw never holds up a touch
 * report.
 *
 * Backlight on PWM, at the brightness set in the control center (kept in
 * settings): full while in use, dims, then off with the panel. On battery,
 * after longer still, deep sleep (nRF System OFF): the panel is held in
 * reset (its sleep state) and the touch chip's interrupt line is the wake
 * source. A touch restarts the touchpad, about a second.
 */
#include <errno.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/mipi_dbi.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/sys_heap.h>

#include <zmk/event_manager.h>

#include "ui.h" /* first: NEXUS_DONGLE and NEXUS_HOST_BLE pick the headers below */
#include "editor_ble.h"
#include "ble_direct.h"
#include "host_info.h"
#include "usb_direct.h"
#include "watch.h"

#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
#include <zmk/battery.h>
#include <zmk/events/battery_state_changed.h>
#endif
#if !NEXUS_DONGLE
#include <zmk/endpoints.h>
#include <zmk/events/endpoint_changed.h>
#endif
#if NEXUS_HOST_BLE
#include <zmk/ble.h>
#include <zmk/events/ble_active_profile_changed.h>
#endif
#if NEXUS_DONGLE
#include <zephyr/bluetooth/bluetooth.h>
#include <zmk/split/bluetooth/peripheral.h>
#include <zmk/events/split_peripheral_status_changed.h>
#endif
#if IS_ENABLED(CONFIG_ZMK_USB)
#include <zmk/usb.h>
#include <zmk/events/usb_conn_state_changed.h>
#endif

#include "deck.h"
#include "dial.h"
#include "gamepad.h"
#include "music.h"
#include "remote.h"
#include "font_aa.h"
#include "icons_aa.h"
#include "layout.h"
#include "prefs.h"
#include "ui.h"

LOG_MODULE_REGISTER(nexus_ui, LOG_LEVEL_INF);

/* iOS dark mode colours, RGB565 sent MSB first. The greys are nudged so
 * their 6-bit green is twice their 5-bit red: otherwise they show green. */
#define RGB(r, g, b) ((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define C_BLACK RGB(0, 0, 0)
#define C_TILE RGB(40, 40, 42)    /* systemGray5: tiles, strip */
#define C_FILL RGB(58, 58, 60)    /* systemGray4: tracks, idle icons */
#define C_GRAY3 RGB(99, 99, 102)  /* systemGray2 */
#define C_GRAY RGB(136, 136, 142) /* secondary label */
#define C_BLUE RGB(10, 132, 255)
#define C_GREEN RGB(48, 209, 88)
#define C_RED RGB(255, 69, 58)
#define C_WHITE 0xFFFF

#define ROWS 8 /* full-width rows per display write */

/* Top row (the control center's, and the home pill): caps centred on ST_CY.
 * Right to left from the corner: battery icon, percent, connection. */
#define ST_CY 20
#define BATT_X (UI_W - 39)
#define PCT_X (UI_W - 78)
#define PCT_W 35
#define CONN_X (UI_W - 141) /* right-aligned up to the percent: room for "Dongle" */
#define CONN_W 60
#define PILL_W 88
#define PILL_H 24

/* Strip, a capsule centred in its touch zone. */
#define STRIP_W 16
#define STRIP_X (ui_strip_x(nexus_left_handed) + (UI_STRIP_W - STRIP_W) / 2)
#define STRIP_TOP 52
#define STRIP_BOTTOM (UI_H - 12)

/* Control center: tiles (where, in struct layout). */
#define CC_R16 (20 * 16)                 /* tile corner radius, 1/16 px */
#define CC_IN 14                         /* tile padding */
#define SUN 31                           /* the slider's sun icon box */
#define SUN_Y (L->slider.h - 46)         /* its top, in the slider */

#define LEVEL_MIN 15 /* brightness floor, percent: the slider can't black the screen out */
#define TAP_PX 12   /* a tap moves less than this */
#define FORGET_MS 1000 /* hold the Bluetooth tile this long to forget its device */
#define SWIPE_PX 24 /* swipe up this far to close */

BUILD_ASSERT(CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S > CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S,
             "the backlight must dim before it turns off");
/* The Settings page can dim after up to 5 min; off follows OFF - DIM later. */
#define OFF_DELAY_S (CONFIG_NEXUS_TOUCHPAD_OFF_AFTER_S - CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S)
BUILD_ASSERT(CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S == 0 ||
                 CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S > 300 + OFF_DELAY_S,
             "deep sleep comes after the backlight is off, at the longest dim time too");
BUILD_ASSERT(CONFIG_NEXUS_TOUCHPAD_BL_FULL >= LEVEL_MIN && CONFIG_NEXUS_TOUCHPAD_BL_FULL <= 100 &&
                 CONFIG_NEXUS_TOUCHPAD_BL_DIM <= 100,
             "backlight levels are percent");

static const struct device *const disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct pwm_dt_spec bl = PWM_DT_SPEC_GET(DT_NODELABEL(backlight));
static const struct gpio_dt_spec touch_int = GPIO_DT_SPEC_GET(DT_NODELABEL(touch), int_gpios);
static const struct gpio_dt_spec lcd_reset =
    GPIO_DT_SPEC_GET(DT_PARENT(DT_CHOSEN(zephyr_display)), reset_gpios);

#define BUF_PX (UI_PORTRAIT_W * ROWS) /* landscape's wider rows: fewer a band */
#define UI_PRIO 10 /* drawing: below every ZMK thread and the trackpad */

static const struct i2c_dt_spec touch_bus = I2C_DT_SPEC_GET(DT_NODELABEL(touch));

/* The panel's own bus, for the sleep commands the display driver doesn't
 * send: its blanking is only DISPOFF, which leaves the controller awake. */
static const struct device *const dbi = DEVICE_DT_GET(DT_PARENT(DT_CHOSEN(zephyr_display)));
static const struct mipi_dbi_config dbi_cfg =
    MIPI_DBI_CONFIG_DT(DT_CHOSEN(zephyr_display), SPI_OP_MODE_MASTER | SPI_WORD_SET(8), 0);
#define LCD_SLPIN 0x10
#define LCD_SLPOUT 0x11

static void flush(void);

/* Screen off: display off, then the controller to sleep (it keeps the
 * picture). Back on: out of sleep, the 5 ms the datasheet asks before the
 * next command, display on. */
static void panel_sleep(bool sleep) {
    flush(); /* a command must not land between a band's address and pixels */
    if (sleep) {
        display_blanking_on(disp);
        mipi_dbi_command_write(dbi, &dbi_cfg, LCD_SLPIN, NULL, 0);
    } else {
        mipi_dbi_command_write(dbi, &dbi_cfg, LCD_SLPOUT, NULL, 0);
        k_msleep(5);
        display_blanking_off(disp);
    }
}

/* Turn the picture with the module (Settings: Orientation). MV swaps rows and
 * columns, MX / MY mirror: from the upright 0x48, 0xE8 is a quarter turn one
 * way (the cable on the left) and 0x28 the other. */
#define LCD_MADCTL 0x36
BUILD_ASSERT(DT_PROP(DT_CHOSEN(zephyr_display), madctl) == 0x48,
             "the landscape madctl values in panel_orient turn the upright 0x48");

static void panel_orient(void) {
    static const uint8_t madctl[ORIENT_COUNT] = {0x48, 0xE8, 0x28};

    flush(); /* the bands drawn the old way up go out first */
    mipi_dbi_command_write(dbi, &dbi_cfg, LCD_MADCTL, &madctl[nexus_orient], 1);
}

static uint16_t bufs[2][BUF_PX] __aligned(4);
static uint16_t *buf = bufs[0]; /* the band being worked out, as be() */
static int next_buf;
static volatile bool ready;
static volatile bool panel;  /* the control center is up (or about to be drawn) */
static uint8_t shown_mode;   /* enum gesture_mode in the pill */
static uint8_t level = CONFIG_NEXUS_TOUCHPAD_BL_FULL; /* brightness, percent */
enum page { PAGE_CC, PAGE_SETTINGS, PAGE_DECK, PAGE_EDIT, PAGE_LINK, PAGE_OUTPUT, PAGE_TYPE };
static uint8_t page;       /* which page of the panel is up */
static bool deck;          /* the shortcut pad, not the trackpad, is underneath */
static uint8_t deck_page;  /* its page last shown */
#define DASH_THEMES 5
static uint8_t dash_theme; /* the dashboard's colours: below DASH_THEMES */

/* How soon the screen dims, the Settings page's choices. */
static const uint16_t dim_choices[] = {15, 30, 60, 300};
static const char *const dim_names[] = {"15 s", "30 s", "1 min", "5 min"};
static uint16_t dim_s = CONFIG_NEXUS_TOUCHPAD_DIM_AFTER_S;

/* Its Orientation choices, as enum ui_orient: upright, or on its side with
 * the cable to the left or right. */
static const char *const orient_names[ORIENT_COUNT] = {"Vertical", "Left", "Right"};

/* --- layout --------------------------------------------------------------- */

/*
 * Where each page puts things, upright (320 x 480) or on its side (480 x
 * 320): tools/render_screens.py has the same numbers. Read through L, which
 * apply_orient points at one or the other.
 */
struct box {
    int16_t x, y, w, h;
};

struct layout {
    /* control center: the tiles, the slider, the two buttons, the home bar */
    struct box bt, batt, slider, out, scr, deck_btn, set_btn;
    int16_t cc_home_y;
    bool cc_tall; /* Bluetooth and battery tiles tall: the big badge, the bar lower */
    /* settings: the three groups (heights from their rows), the hint, the bar */
    struct box g1, g2, g3;
    int16_t hint_cy, set_home_y;
    /* shortcut pad: the keys and their columns, the page dots */
    int16_t dk_key, dk_gx, dk_gy, dk_x, dk_y, dk_cols, dk_icon_y, dk_label_cy;
    int16_t dots_y, dots_cx;
    /* game pad: Games / Back / Start, their captions, the D-pad, A, B */
    int16_t gp_sys_x0, gp_sys_y, gp_cap_cy, gd_x, gd_y, ga_x, ga_y, gb_x, gb_y;
    /* jog dial: its centre and its page dots */
    int16_t dl_x, dl_y, dl_dots_cx, dl_dots_y;
    /* button editor (ui_edit.c): the preview, its column (summary, Remove),
     * the tabs and what they show; Key combo's modifiers, key sets, keys
     * (columns, height) and the combo's line (0: none) */
    int16_t ed_pv_x, ed_pv_y, ed_col_w, ed_sum_cy, ed_rm_cy;
    struct box ed_tabs, ed_body, ed_mods, ed_sets, ed_grid;
    int16_t ed_grid_cols, ed_grid_kh, ed_combo_cy;
    /* Edit from PC (ui_link.c): the how-to lines, the code, the state, the
     * button, the note */
    int16_t lk_text_y, lk_code_cy, lk_status_cy, lk_btn_y, lk_note_cy;
};

static const struct layout lay_portrait = {
    .bt = {20, 52, 134, 134},
    .batt = {166, 52, 134, 134},
    .slider = {20, 198, 134, 210},
    .out = {166, 198, 134, 99},
    .scr = {166, 309, 134, 99},
    .deck_btn = {20, 414, 134, 34},
    .set_btn = {166, 414, 134, 34},
    .cc_home_y = 458,
    .cc_tall = true,
    .g1 = {20, 44, 280, 96},
    .g2 = {20, 148, 280, 180},
    .g3 = {20, 336, 280, 110},
    .hint_cy = 458,
    .set_home_y = 470,
    .dk_key = 88, .dk_gx = 12, .dk_gy = 12, .dk_x = 16, .dk_y = 52, .dk_cols = 3,
    .dk_icon_y = 14, .dk_label_cy = 70,
    .dots_y = 458, .dots_cx = 160,
    .gp_sys_x0 = 80, .gp_sys_y = 112, .gp_cap_cy = 146,
    .gd_x = 96, .gd_y = 340, .ga_x = 228, .ga_y = 386, .gb_x = 278, .gb_y = 300,
    .dl_x = 160, .dl_y = 252, .dl_dots_cx = 160, .dl_dots_y = 458,
    .ed_pv_x = 116, .ed_pv_y = 52, .ed_col_w = 320, .ed_sum_cy = 158, .ed_rm_cy = 458,
    .ed_tabs = {16, 174, 288, 30},
    .ed_body = {16, 216, 288, 230},
    .ed_mods = {16, 52, 288, 34},
    .ed_sets = {16, 96, 288, 30},
    .ed_grid = {16, 140, 288, 296},
    .ed_grid_cols = 5, .ed_grid_kh = 42, .ed_combo_cy = 456,
    .lk_text_y = 74, .lk_code_cy = 196, .lk_status_cy = 268, .lk_btn_y = 300, .lk_note_cy = 446,
};

/* On its side: three columns of tiles, the slider in the middle; Settings
 * in two columns; four keys a row; the game pad held like a controller; the
 * dial on the right with its words and modes down the left. */
static const struct layout lay_landscape = {
    .bt = {20, 52, 138, 103},
    .batt = {20, 167, 138, 103},
    .slider = {170, 52, 138, 218},
    .out = {320, 52, 138, 103},
    .scr = {320, 167, 138, 103},
    .deck_btn = {20, 276, 214, 30},
    .set_btn = {246, 276, 214, 30},
    .cc_home_y = 312,
    .cc_tall = false,
    .g1 = {16, 44, 216, 96},
    .g2 = {244, 44, 220, 180},
    .g3 = {16, 148, 216, 110},
    .hint_cy = 288,
    .set_home_y = 306,
    .dk_key = 80, .dk_gx = 12, .dk_gy = 10, .dk_x = 62, .dk_y = 40, .dk_cols = 4,
    .dk_icon_y = 10, .dk_label_cy = 64,
    .dots_y = 310, .dots_cx = 240,
    .gp_sys_x0 = 160, .gp_sys_y = 80, .gp_cap_cy = 114,
    .gd_x = 110, .gd_y = 210, .ga_x = 372, .ga_y = 240, .gb_x = 430, .gb_y = 158,
    .dl_x = 318, .dl_y = 166, .dl_dots_cx = 84, .dl_dots_y = 306,
    /* the editor: the preview and Remove down the left, the tabs on the right */
    .ed_pv_x = 46, .ed_pv_y = 60, .ed_col_w = 180, .ed_sum_cy = 166, .ed_rm_cy = 292,
    .ed_tabs = {176, 52, 288, 30},
    .ed_body = {176, 94, 288, 220},
    .ed_mods = {16, 52, 210, 34},
    .ed_sets = {238, 54, 226, 30},
    .ed_grid = {16, 98, 448, 218},
    .ed_grid_cols = 8, .ed_grid_kh = 38, .ed_combo_cy = 0,
    .lk_text_y = 62, .lk_code_cy = 150, .lk_status_cy = 206, .lk_btn_y = 226, .lk_note_cy = 296,
};

static const struct layout *L = &lay_portrait;

#define LK_BTN ((struct box){UI_W / 2 - 80, L->lk_btn_y, 160, 44}) /* Stop / Open again */
static uint8_t orient_applied; /* what the display and L are turned to */

/* The dongle's link is up. ZMK's own flag reads "down" once a computer has
 * used the Bluetooth editor and gone (editor_ble.c), so that one asks. */
static inline bool dongle_link_up(void) {
#if IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE)
    return editor_ble_dongle_up();
#elif NEXUS_DONGLE
    return zmk_split_bt_peripheral_is_connected();
#else
    return false;
#endif
}

/* --- painting ------------------------------------------------------------- */

typedef uint16_t (*pixel_fn)(int x, int y, const void *ctx);
/* The same for a whole row: w pixels into out, as be(). */
typedef void (*row_fn)(int y, int w, uint16_t *out, const void *ctx);

/* A colour as the panel takes it (high byte first), and back. */
static inline uint16_t be(uint16_t c) {
    return c >> 8 | c << 8;
}

/* n pixels of one colour, two at a time. */
static void run(uint16_t *out, int n, uint16_t c) {
    uint32_t two = be(c) * 0x10001u;

    if (n > 0 && ((uintptr_t)out & 2)) {
        *out++ = two;
        n--;
    }
    for (; n >= 2; n -= 2, out += 2) {
        *(uint32_t *)out = two;
    }
    if (n > 0) {
        *out = two;
    }
}

/* Bands on their way to the display, and how many buffers are free. */
struct blit_job {
    uint16_t *p;
    int16_t x, y, w, h;
};

K_MSGQ_DEFINE(blit_q, sizeof(struct blit_job), 2, 4);
K_SEM_DEFINE(buf_free, 2, 2);

static void blitter(void *a, void *b, void *c) {
    struct blit_job j;

    for (;;) {
        k_msgq_get(&blit_q, &j, K_FOREVER);
        struct display_buffer_descriptor desc = {
            .buf_size = j.w * j.h * 2,
            .width = j.w,
            .height = j.h,
            .pitch = j.w,
        };

        display_write(disp, j.x, j.y, &desc, j.p);
        k_sem_give(&buf_free);
    }
}

/* Started in ui_init, not with K_THREAD_DEFINE: those threads only start
 * after every APPLICATION-level init, and the first screen is drawn before
 * that would be. */
K_THREAD_STACK_DEFINE(blit_stack, 1536);
static struct k_thread blit_thread;

/* A free band buffer into buf. Bands finish in order, so with one free the
 * older of the two is it. */
static void take_buf(void) {
    k_sem_take(&buf_free, K_FOREVER);
    buf = bufs[next_buf];
    next_buf ^= 1;
}

/* How many keys of a shortcut page are on the glass, or -1: another page is. */
static int8_t keys_up = -1;

/* buf holds w x h pixels: queue them for (x, y). */
static void blit(int x, int y, int w, int h) {
    const struct blit_job j = {buf, x, y, w, h};

    if (!x && !y) {
        keys_up = -1; /* every whole page starts in the corner */
    }

    k_msgq_put(&blit_q, &j, K_FOREVER);
}

/*
 * Wait until every queued band is on the display: only before a command
 * of the panel's own (sleep, turning, blanking, reset) and the "drawn in"
 * logs. Drawing doesn't wait: the next shape is worked out while the last
 * one goes out over SPI, the two band buffers keeping them in order. (Each
 * shape waiting for its own SPI cost the control center ~0.15 s.)
 */
static void flush(void) {
    k_sem_take(&buf_free, K_FOREVER);
    k_sem_take(&buf_free, K_FOREVER);
    k_sem_give(&buf_free);
    k_sem_give(&buf_free);
}

/*
 * A page is put together a band at a time: its function runs once for every
 * band, and everything it paints lands in the band's buffer, only the rows
 * in it. So each pixel goes over SPI once, whatever lies on what, and the
 * page appears finished, top to bottom: never black first, or a tile before
 * its words. comp_h is 0 outside compose: then shapes go straight out.
 * compose_box does the same for a part of a page, and only that is sent.
 */
static int comp_y, comp_h, comp_x, comp_w;
static uint16_t page_ms; /* how long the last whole page took, for the dashboard */

static void page_drawn(uint32_t since) {
    page_ms = MIN(k_uptime_get_32() - since, UINT16_MAX);
    LOG_INF("page drawn in %u ms", page_ms);
}

static void compose_box(int x, int y, int w, int h, void (*page_fn)(void)) {
    comp_x = x;
    comp_w = w;
    for (int end = y + h; y < end; y += comp_h) {
        comp_y = y;
        comp_h = MIN(BUF_PX / UI_W, end - y);
        take_buf();
        page_fn();
        for (int r = 0; r < comp_h && w < UI_W; r++) {
            memmove(buf + r * w, buf + r * UI_W + x, w * sizeof(buf[0]));
        }
        blit(x, y, w, comp_h);
    }
    comp_h = 0;
    flush();
}

static void compose(int y, int h, void (*page_fn)(void)) {
    uint32_t t = k_uptime_get_32();

    compose_box(0, y, UI_W, h, page_fn);
    if (h == UI_H) {
        page_drawn(t);
    }
}

/* Nothing of rows y to y + h - 1 is in the band being composed. */
static bool off_band(int y, int h) {
    return comp_h && (y >= comp_y + comp_h || y + h <= comp_y);
}

/* The same of a box: nor in the part of it that is sent. */
static bool off_box(int x, int y, int w, int h) {
    return off_band(y, h) || (comp_h && (x >= comp_x + comp_w || x + w <= comp_x));
}

/* The w x h box at (x, y), a row at a time from fn (box coordinates). */
static void paint_rows(int x, int y, int w, int h, row_fn fn, const void *ctx) {
    if (w <= 0 || h <= 0 || off_box(x, y, w, h)) {
        return;
    }
    if (comp_h) {
        for (int r = MAX(y, comp_y); r < MIN(y + h, comp_y + comp_h); r++) {
            fn(r - y, w, buf + (r - comp_y) * UI_W + x, ctx);
        }
        return;
    }
    int rows = MIN(h, BUF_PX / w);

    for (int r0 = 0; r0 < h; r0 += rows) {
        int nr = MIN(rows, h - r0);

        take_buf();
        for (int ry = 0; ry < nr; ry++) {
            fn(r0 + ry, w, buf + ry * w, ctx);
        }
        blit(x, y + r0, w, nr);
    }
}

struct pixels {
    pixel_fn fn;
    const void *ctx;
};

static void pixels_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct pixels *p = ctx;

    for (int x = 0; x < w; x++) {
        out[x] = be(p->fn(x, y, p->ctx));
    }
}

/* The same, each pixel's colour from fn: for small shapes. */
static void paint(int x, int y, int w, int h, pixel_fn fn, const void *ctx) {
    const struct pixels p = {fn, ctx};

    paint_rows(x, y, w, h, pixels_row, &p);
}

static void fill_row(int y, int w, uint16_t *out, const void *ctx) {
    run(out, w, *(const uint16_t *)ctx);
}

static void fill(int x, int y, int w, int h, uint16_t c) {
    paint_rows(x, y, w, h, fill_row, &c);
}

/* fg over bg, a of 16. */
static uint16_t mix(uint16_t fg, uint16_t bg, int a) {
    if (a >= 16) {
        return fg;
    }
    if (a <= 0) {
        return bg;
    }
    uint32_t r = ((fg >> 11) * a + (bg >> 11) * (16 - a)) >> 4;
    uint32_t g = (((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * (16 - a)) >> 4;
    uint32_t b = ((fg & 0x1F) * a + (bg & 0x1F) * (16 - a)) >> 4;

    return r << 11 | g << 5 | b;
}

/* floor(sqrt(v)): a table's guess at the top 8 bits, one Newton step, then
 * put right. Every curve's edge asks this for every pixel near it. */
static uint32_t isqrt(uint32_t v) {
    static const uint8_t guess[192] = { /* sqrt(i + 64.5) * 16 */
        128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143,
        144, 144, 145, 146, 147, 148, 149, 150, 151, 151, 152, 153, 154, 155, 156, 156,
        157, 158, 159, 160, 160, 161, 162, 163, 164, 164, 165, 166, 167, 167, 168, 169,
        170, 170, 171, 172, 173, 173, 174, 175, 176, 176, 177, 178, 179, 179, 180, 181,
        181, 182, 183, 183, 184, 185, 186, 186, 187, 188, 188, 189, 190, 190, 191, 192,
        192, 193, 194, 194, 195, 196, 196, 197, 198, 198, 199, 200, 200, 201, 201, 202,
        203, 203, 204, 205, 205, 206, 206, 207, 208, 208, 209, 210, 210, 211, 211, 212,
        213, 213, 214, 214, 215, 216, 216, 217, 217, 218, 219, 219, 220, 220, 221, 221,
        222, 223, 223, 224, 224, 225, 225, 226, 227, 227, 228, 228, 229, 229, 230, 230,
        231, 232, 232, 233, 233, 234, 234, 235, 235, 236, 237, 237, 238, 238, 239, 239,
        240, 240, 241, 241, 242, 242, 243, 243, 244, 244, 245, 246, 246, 247, 247, 248,
        248, 249, 249, 250, 250, 251, 251, 252, 252, 253, 253, 254, 254, 255, 255, 255,
    };
    if (!v) {
        return 0;
    }
    int sh = __builtin_clz(v) & ~1;
    uint32_t r = ((uint32_t)guess[((v << sh) >> 24) - 64] << 8) >> (sh / 2);

    r = (r + v / MAX(r, 1)) / 2;
    while (r > 65535 || r * r > v) {
        r--;
    }
    while (r < 65535 && (r + 1) * (r + 1) <= v) {
        r++;
    }
    return r;
}

/* How much of pixel (px, py) (of 16) a disc covers: centre and radius in
 * 1/16 px, measured from pixel edges. */
static int disc(int px, int py, int cx16, int cy16, int r16) {
    int dx = px * 16 + 8 - cx16, dy = py * 16 + 8 - cy16;

    return CLAMP(r16 + 8 - (int)isqrt(dx * dx + dy * dy), 0, 16);
}

/* The same for a w x h rectangle with corners of radius r16 / 16. */
static int rr_cover(int px, int py, int w, int h, int r16) {
    int x = px * 16 + 8, y = py * 16 + 8;
    int dx = x < r16 ? r16 - x : x > w * 16 - r16 ? x - (w * 16 - r16) : 0;
    int dy = y < r16 ? r16 - y : y > h * 16 - r16 ? y - (h * 16 - r16) : 0;

    if (!dx || !dy) {
        return 16;
    }
    return CLAMP(r16 + 8 - (int)isqrt(dx * dx + dy * dy), 0, 16);
}

/* Rounded rectangle over bg, in two colours: on where x < sx and y >= sy
 * (a bar filled from the left, a slider from the bottom), off elsewhere.
 * oy: the first row painted, to redraw only a band. */
struct rr {
    int w, h, r16, sx, sy, oy;
    uint16_t on, off, bg;
};

/* Rounds the corners of row y of a w x h box already painted, over bg. */
static void corners(uint16_t *out, int y, int w, int h, int r16, uint16_t bg) {
    if (y * 16 + 8 >= r16 && y * 16 + 8 <= h * 16 - r16) {
        return;
    }
    for (int x = 0; x < (w + 1) / 2; x++) {
        int a = rr_cover(x, y, w, h, r16), x2 = w - 1 - x;

        if (a >= 16) {
            return;
        }
        out[x] = be(mix(be(out[x]), bg, a));
        if (x2 != x) {
            out[x2] = be(mix(be(out[x2]), bg, a));
        }
    }
}

static void rr_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct rr *s = ctx;

    y += s->oy;
    int on = y >= s->sy ? CLAMP(s->sx, 0, w) : 0;

    run(out, on, s->on);
    run(out + on, w - on, s->off);
    corners(out, y, s->w, s->h, s->r16, s->bg);
}

static void rrect(int x, int y, int w, int h, int r16, uint16_t c, uint16_t bg) {
    const struct rr s = {w, h, r16, w, 0, 0, c, c, bg};

    paint_rows(x, y, w, h, rr_row, &s);
}

/* --- text ----------------------------------------------------------------- */

enum align { AL_LEFT, AL_CENTER, AL_RIGHT };

/* Where text_ink_row's walk along a row of a string got to (below). */
struct ink_cur {
    const char *at; /* the first glyph that may still have ink, or NULL */
    int pen, x;     /* where it starts; the pixel it was for */
};

struct txt {
    const struct aa_font *f;
    const char *s;
    int track, x0;
    uint16_t bg;
    uint16_t ink[16]; /* each strength of ink over bg, as be() */
};

static const struct aa_glyph *glyph_of(const struct aa_font *f, char c) {
    return &f->glyph[((uint8_t)c - 32u < 96 ? c : ' ') - 32];
}

static int text_w(const struct aa_font *f, const char *s, int track) {
    int w = 0;

    for (; *s; s++) {
        w += glyph_of(f, *s)->adv + (s[1] ? track : 0);
    }
    return w;
}

/* Box top that centres the font's capitals on cy. */
static int text_y(const struct aa_font *f, int cy) {
    const struct aa_glyph *g = glyph_of(f, 'H');

    return cy - g->y - g->h / 2;
}

/* How much ink (0-15) string s, a line from (x0, y0), puts on pixel (x, y). */
static int text_ink(const struct aa_font *f, const char *s, int track, int x0, int y0, int x,
                    int y) {
    int pen = x0, py = y - y0;

    if (py < 0 || py >= f->height || x < x0 - 4) {
        return 0;
    }
    for (; *s && pen <= x + 4; s++) {
        const struct aa_glyph *g = glyph_of(f, *s);
        int gx = x - pen - g->x, gy = py - g->y;

        if (gx >= 0 && gx < g->w && gy >= 0 && gy < g->h) {
            uint8_t b = f->bits[g->off + gy * ((g->w + 1) / 2) + gx / 2];
            int a = gx & 1 ? b & 0xF : b >> 4;

            if (a) {
                return a;
            }
        }
        pen += g->adv + track;
    }
    return 0;
}

/*
 * The same along a row: paint() hands pixels left to right, so the glyphs
 * that end left of x stay behind it, and a cursor starts the walk past them
 * instead of at the first letter, for every pixel. Each label keeps its own
 * cursor (zeroed: none yet), for as long as it is being painted. For labels
 * and words; text_ink stays small for the one-letter glyphs in buttons.
 */
static int text_ink_row(struct ink_cur *c, const struct aa_font *f, const char *s, int track,
                        int x0, int y0, int x, int y) {
    int py = y - y0;

    if (py < 0 || py >= f->height || x < x0 - 4) {
        return 0;
    }
    const char *at = c->at && x >= c->x ? c->at : s; /* a row starts again at its left */
    int pen = c->at && x >= c->x ? c->pen : x0;

    for (; *at; at++) {
        const struct aa_glyph *g = glyph_of(f, *at);

        if (pen + g->x + g->w > x) {
            break;
        }
        pen += g->adv + track;
    }
    c->at = at;
    c->pen = pen;
    c->x = x;
    return *at ? text_ink(f, at, track, pen, y0, x, y) : 0;
}

/* Row y of string s, its line from x0, over ink[0]: ink[a] where its ink is a. */
static void glyphs_row(const struct aa_font *f, const char *s, int track, int x0, int y, int w,
                       const uint16_t *ink, uint16_t *out) {
    for (int pen = x0; *s && pen < w + 4; s++) {
        const struct aa_glyph *g = glyph_of(f, *s);
        int gy = y - g->y, x = pen + g->x;

        pen += g->adv + track;
        if (gy < 0 || gy >= g->h) {
            continue;
        }
        const uint8_t *bits = f->bits + g->off + gy * ((g->w + 1) / 2);

        for (int gx = MAX(0, -x); gx < MIN(g->w, w - x); gx++) {
            int a = gx & 1 ? bits[gx / 2] & 0xF : bits[gx / 2] >> 4;

            if (a && out[x + gx] == ink[0]) { /* where two meet, the first stays */
                out[x + gx] = ink[a];
            }
        }
    }
}

static void inks(uint16_t *ink, uint16_t fg, uint16_t bg) {
    for (int a = 0; a < 16; a++) {
        ink[a] = be(mix(fg, bg, a + (a >> 3)));
    }
}

static void txt_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct txt *t = ctx;

    run(out, w, t->bg);
    glyphs_row(t->f, t->s, t->track, t->x0, y, w, t->ink, out);
}

/* s in a box w wide and a line tall at (x, y), cleared to bg, so a shorter
 * string replaces a longer one. track: extra px between letters. */
static void text(int x, int y, int w, enum align al, const struct aa_font *f, const char *s,
                 int track, uint16_t fg, uint16_t bg) {
    if (off_band(y, f->height)) {
        return;
    }
    int tw = text_w(f, s, track);
    struct txt t = {f, s, track, al == AL_LEFT ? 0 : al == AL_CENTER ? (w - tw) / 2 : w - tw, bg,
                    {0}};

    inks(t.ink, fg, bg);
    paint_rows(x, y, w, f->height, txt_row, &t);
}

/* --- icons ---------------------------------------------------------------- */

/* A d px circle with s centred in it, on a tile. */
static void badge(int x, int y, int d, uint16_t c, const struct aa_font *f, const char *s) {
    int tw = text_w(f, s, 0);

    rrect(x, y, d, d, d * 8, c, C_TILE);
    text(x + (d - tw) / 2, text_y(f, y + d / 2), tw, AL_LEFT, f, s, 0, C_WHITE, c);
}

/* Crescent moon in a 36 px circle, on a tile. */
static uint16_t moon_px(int px, int py, const void *p) {
    int a = disc(px, py, 18 * 16, 18 * 16, 9 * 16) *
            (16 - disc(px, py, 23 * 16, 13 * 16, 8 * 16)) / 16;

    return mix(mix(C_WHITE, C_FILL, a), C_TILE, disc(px, py, 18 * 16, 18 * 16, 18 * 16));
}

/* Sun, over the slider: white below its fill line (split, box rows), track
 * above. */
static uint16_t sun_px(int px, int py, const void *p) {
    int split = *(const int *)p;
    int dx = px - SUN / 2, dy = py - SUN / 2, d2 = dx * dx + dy * dy;
    int a = disc(px, py, SUN * 8, SUN * 8, 5 * 16);

    if (d2 >= 56 && d2 <= 132 &&
        (abs(dx) <= 1 || abs(dy) <= 1 || abs(dx - dy) <= 1 || abs(dx + dy) <= 1)) {
        a = 16;
    }
    return mix(C_GRAY, py >= split ? C_WHITE : C_FILL, a);
}

static bool plugged(void) {
#if IS_ENABLED(CONFIG_ZMK_USB)
    return zmk_usb_is_powered();
#else
    return usb_direct_powered(); /* the dongle's peripheral: no ZMK USB */
#endif
}

/* 25 x 12, as in the iPhone status bar: outline, charge, nub. */
static void battery_icon(int x, int y, int pct, uint16_t bg) {
    uint16_t c = pct <= 20 ? C_RED : plugged() ? C_GREEN : C_WHITE;
    const struct rr charge = {19, 8, 24, MAX(1, pct * 19 / 100), 0, 0, c, bg, bg};

    rrect(x, y, 23, 12, 56, C_GRAY, bg);
    rrect(x + 1, y + 1, 21, 10, 40, bg, C_GRAY);
    paint_rows(x + 2, y + 2, 19, 8, rr_row, &charge);
    fill(x + 23, y + 4, 2, 4, C_GRAY);
}

/* --- home ----------------------------------------------------------------- */

static void wordmark(uint16_t bg) {
    text(16, text_y(&font_m, ST_CY), text_w(&font_m, "NEXUS", 2), AL_LEFT, &font_m, "NEXUS", 2,
         C_WHITE, bg);
}

/* Top right: connection (white when connected), battery percent and icon. */
static void draw_status(uint16_t bg) {
    char s[8] = "--";
    bool up = false;
#if NEXUS_DONGLE
    if (usb_direct_out() == OUT_USB) { /* the touchpad is the computer's own device */
        strcpy(s, "USB");
        up = true;
    } else if (usb_direct_out() == OUT_BLE) {
        snprintf(s, sizeof(s), "BT%d", ble_direct_profile() + 1);
        up = true;
    } else {
        strcpy(s, "Dongle");
        up = dongle_link_up();
    }
#else
    struct zmk_endpoint_instance ep = zmk_endpoint_get_selected();

    if (ep.transport == ZMK_TRANSPORT_USB) {
        strcpy(s, "USB");
#if IS_ENABLED(CONFIG_ZMK_USB)
        up = zmk_usb_is_hid_ready();
#endif
    }
#if NEXUS_HOST_BLE
    else if (ep.transport == ZMK_TRANSPORT_BLE) {
        snprintf(s, sizeof(s), "BT%d", ep.ble.profile_index + 1);
        up = zmk_ble_active_profile_is_connected();
    }
#endif
#endif
    text(CONN_X, text_y(&font_s, ST_CY), CONN_W, AL_RIGHT, &font_s, s, 0, up ? C_WHITE : C_GRAY,
         bg);
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    int pct = zmk_battery_state_of_charge();

    snprintf(s, sizeof(s), "%d%%", pct);
    text(PCT_X, text_y(&font_s, ST_CY), PCT_W, AL_RIGHT, &font_s, s, 0, C_WHITE, bg);
    battery_icon(BATT_X, ST_CY - 6, pct, bg);
#endif
}

/*
 * The home screen wears the NEXUS Remote app's dark trackpad (its
 * styles.css): a deep indigo night lit magenta top right, cyan bottom left
 * and faintly mint in the middle, with frosted glass on top. It is one
 * function giving any pixel's colour, so a part (the pill, the strip) is
 * redrawn just by painting its box again. Colours are worked out at 8 bits
 * a channel and dithered to RGB565: a gradient this dark would band.
 */
struct rgb {
    int r, g, b;
};

/* fg over c, a of 256. */
static void over(struct rgb *c, int r, int g, int b, int a) {
    c->r += (r - c->r) * a >> 8;
    c->g += (g - c->g) * a >> 8;
    c->b += (b - c->b) * a >> 8;
}

#define ON_WALL 255, 255, 255 /* --on-wall */
#define TINT 92, 255, 192     /* --tint, mint */
#define GLASS 191, 212, 255   /* --glass at 14% */
#define BAR 16, 16, 32        /* --bar at 86% */

/* A radial glow, as CSS draws "radial-gradient(RX% RY% at X% Y%, colour 0%,
 * transparent CUT%)": ex, ey are where it fades out, kx, ky scale a
 * distance so that edge is 256. */
struct glow {
    int16_t cx, cy, ex, ey;
    uint32_t kx, ky;
    uint8_t r, g, b, a;
};

#define FADE(pct, cut, size) ((pct) * (size) * (cut) / 10000)

/* Bottom layer first: x, y, rx, ry, cut in percent of the screen, then the
 * colour and its strength of 256. */
static const struct {
    uint8_t x, y, rx, ry, cut, r, g, b, a;
} glow_spec[] = {
    {35, 45, 80, 60, 75, 92, 255, 192, 18}, /* mint, 7% */
    {6, 94, 65, 45, 72, 0, 224, 255, 51},   /* cyan, 20% */
    {88, 10, 55, 40, 72, 214, 51, 255, 77}, /* magenta, 30% */
};

static struct glow glows[ARRAY_SIZE(glow_spec)]; /* for the screen's shape: wall_init */

static void glows_init(void) {
    for (int i = 0; i < ARRAY_SIZE(glow_spec); i++) {
        int ex = FADE(glow_spec[i].rx, glow_spec[i].cut, UI_W);
        int ey = FADE(glow_spec[i].ry, glow_spec[i].cut, UI_H);

        glows[i] = (struct glow){glow_spec[i].x * UI_W / 100,
                                 glow_spec[i].y * UI_H / 100,
                                 ex,
                                 ey,
                                 (256u << 16) / (ex * ex),
                                 (256u << 16) / (ey * ey),
                                 glow_spec[i].r,
                                 glow_spec[i].g,
                                 glow_spec[i].b,
                                 glow_spec[i].a};
    }
}

static uint8_t falloff[256]; /* 255 * (1 - sqrt(i / 256)): a glow's strength */

static const uint8_t bayer[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static uint16_t pack(const struct rgb *c, int x, int y) {
    int d = bayer[y & 3][x & 3];

    return MIN(255, c->r + (d >> 1)) >> 3 << 11 | MIN(255, c->g + (d >> 2)) >> 2 << 5 |
           MIN(255, c->b + (d >> 1)) >> 3;
}

/* The wallpaper: #0b0b1e at the top to #05050c at the bottom, and the glows.
 * Worked out exactly only on an 8 px grid, at boot (wall_grid): every pixel
 * of every redraw comes from the grid, which is ~10x less work. */
static void wall_exact(int x, int y, struct rgb *c) {
    c->r = 11 - 6 * y / (UI_H - 1);
    c->g = c->r;
    c->b = 30 - 18 * y / (UI_H - 1);
    for (int i = 0; i < ARRAY_SIZE(glows); i++) {
        const struct glow *g = &glows[i];
        int dx = x - g->cx, dy = y - g->cy;

        if (abs(dx) >= g->ex || abs(dy) >= g->ey) {
            continue;
        }
        uint32_t u = ((uint32_t)(dx * dx) * g->kx + (uint32_t)(dy * dy) * g->ky) >> 16;

        if (u < 256) {
            over(c, g->r, g->g, g->b, g->a * falloff[u] / 255);
        }
    }
}

#define CELL 8
#define GRID_W (UI_W / CELL + 1)
#define GRID_H (UI_H / CELL + 1)

/* GRID_H rows of GRID_W points, either way up the same count. */
static uint8_t wall_grid[(UI_PORTRAIT_W / CELL + 1) * (UI_PORTRAIT_H / CELL + 1)][3];
#define WG(gx, gy) wall_grid[(gy) * GRID_W + (gx)]
#define WALL_MAX 248 /* white in RGB565 already, and room to dither (wall_row) */

static int32_t wall_hue; /* whose colours wall_grid has: the music screen's, or home's */
#define WALL_HOME (-1)

/* Again whenever the screen turns: the glows go by its shape. */
static void wall_init(void) {
    wall_hue = WALL_HOME;
    for (int i = 0; i < ARRAY_SIZE(falloff); i++) {
        falloff[i] = 255 - isqrt(i * 254);
    }
    glows_init();
    for (int gy = 0; gy < GRID_H; gy++) {
        for (int gx = 0; gx < GRID_W; gx++) {
            struct rgb c;

            wall_exact(gx * CELL, gy * CELL, &c);
            WG(gx, gy)[0] = CLAMP(c.r, 0, WALL_MAX);
            WG(gx, gy)[1] = CLAMP(c.g, 0, WALL_MAX);
            WG(gx, gy)[2] = CLAMP(c.b, 0, WALL_MAX);
        }
    }
}

/* The music screen's wallpaper: its song's colour (RGB565) falling to near
 * black, and a glow of it behind the cover. */
static void wall_music(uint16_t hue) {
    int r = (hue >> 11) * 255 / 31, g = (hue >> 5 & 63) * 255 / 63, b = (hue & 31) * 255 / 31;
    int gx0 = UI_LANDSCAPE ? 170 : 275, gy0 = UI_LANDSCAPE ? 90 : 65;

    wall_hue = hue;
    for (int gy = 0; gy < GRID_H; gy++) {
        for (int gx = 0; gx < GRID_W; gx++) {
            int x = gx * CELL - gx0, y = gy * CELL, dy = y - gy0;
            int t = MAX(256 - y * 512 / UI_H, 0), u = MAX(256 - y * 256 / UI_H, 0);
            int d = MAX(256 - (x * x + dy * dy) / 200, 0); /* gone 226 px out */
            struct rgb c = {5 + 3 * u / 256, 6 + 2 * u / 256, 18 + 8 * u / 256};

            over(&c, r, g, b, 18 * u / 256 + 40 * t / 256);
            over(&c, r, g, b, 120 * d / 256 * d / 256);
            WG(gx, gy)[0] = CLAMP(c.r, 0, WALL_MAX);
            WG(gx, gy)[1] = CLAMP(c.g, 0, WALL_MAX);
            WG(gx, gy)[2] = CLAMP(c.b, 0, WALL_MAX);
        }
    }
}

/* The grid is one page's at a time: before painting with it. */
static void wall_for(int32_t hue) {
    if (hue == wall_hue) {
        return;
    }
    if (hue == WALL_HOME) {
        wall_init();
    } else {
        wall_music(hue);
    }
}

/* Turn the screen to nexus_orient: the display, the layout, the wallpaper. */
static void apply_orient(void) {
    orient_applied = nexus_orient;
    keys_up = -1; /* everything moves */
    L = UI_LANDSCAPE ? &lay_landscape : &lay_portrait;
    panel_orient();
    wall_init();
}

/* Bilinear between the four grid points around (x, y). The glows are
 * hundreds of px wide, so an 8 px grid can't be seen; the dither hides the
 * rest. */
static void wall(int x, int y, struct rgb *c) {
    int gx = x / CELL, gy = y / CELL, fx = x % CELL, fy = y % CELL;
    const uint8_t *a = WG(gx, gy), *b = WG(gx + 1, gy);
    const uint8_t *d = WG(gx, gy + 1), *e = WG(gx + 1, gy + 1);
    int w00 = (CELL - fx) * (CELL - fy), w01 = fx * (CELL - fy);
    int w10 = (CELL - fx) * fy, w11 = fx * fy;

    c->r = (a[0] * w00 + b[0] * w01 + d[0] * w10 + e[0] * w11) / (CELL * CELL);
    c->g = (a[1] * w00 + b[1] * w01 + d[1] * w10 + e[1] * w11) / (CELL * CELL);
    c->b = (a[2] * w00 + b[2] * w01 + d[2] * w10 + e[2] * w11) / (CELL * CELL);
}

#define PILL_X (UI_W / 2 - PILL_W / 2)
#define PILL_Y (ST_CY - PILL_H / 2)
#define GRAB_X (UI_W - 16 - 36) /* the bar to pull the control center from */
#define GRAB_Y 8
#define DGRAB_X 16 /* and the shortcut pad, top left */

static struct {
    const char *pill;  /* what the pill says, or NULL: no pill */
    char pill_buf[16];
    bool warn;         /* the pill is a low-battery warning: red */
    int pill_x;
    bool strip;        /* a finger is on the strip */
    int wm_x, tech_x;  /* VAIBHAV, TECH */
    struct ink_cur wm_cur, tech_cur; /* their text cursors, for one home_box */
    int wm_w, tech_w;
    int wm_y, tech_y, pill_y; /* their line tops */
    char clock[10], date[12]; /* top left; empty: nobody has said */
    struct ink_cur clock_cur, date_cur;
} home;

#define CLK_X DGRAB_X /* under the bar, clear of the strip's top and the pill */
#define CLK_W (PILL_X - CLK_X)
#define CLK_Y (text_y(&font_t, 26))
#define DATE_Y (text_y(&font_s, 44))

static const char *const month_names[] = {"January",   "February", "March",    "April",
                                          "May",       "June",     "July",     "August",
                                          "September", "October",  "November", "December"};

/* "7:45 PM" and "Tue 22 Dec", or nothing while no computer has said. The
 * touchpad keeps the time itself from then on, wherever its input goes. */
static void clock_says(char clock[10], char date[12]) {
    static const char days[7][4] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const struct host_info h = host_info_get();
    uint32_t day, now = host_clock(&h, k_uptime_get_32(), &day) / 60;

    clock[0] = date[0] = '\0';
    if (h.clock >= 86400) {
        return;
    }
    snprintf(clock, 10, "%u:%02u %s", (unsigned)((now / 60 + 11) % 12 + 1), (unsigned)(now % 60),
             now >= 720 ? "PM" : "AM");
    if (day) {
        const struct host_date d = host_date(day);

        snprintf(date, 12, "%s %u %.3s", days[d.wday], d.mday, month_names[d.month]);
    }
}

#define WM_Y (UI_H / 2)
#define TECH_Y (UI_H / 2 + 30)

/* The strip's marks: a chevron at each end, three grip lines between. */
static bool strip_mark(int x, int y) {
    int cx = STRIP_X + STRIP_W / 2, cy = (STRIP_TOP + STRIP_BOTTOM) / 2;
    int up = y - (STRIP_TOP + 10), down = STRIP_BOTTOM - 10 - y;

    if ((up >= 0 && up < 4 && abs(x - cx) <= up) ||
        (down >= 0 && down < 4 && abs(x - cx) <= down)) {
        return true;
    }
    for (int i = -1; i <= 1; i++) {
        if (y >= cy + i * 6 - 1 && y < cy + i * 6 + 1 && x >= cx - 4 && x < cx + 4) {
            return true;
        }
    }
    return false;
}

/* Any home pixel, everything on it: the slow path, used only where
 * something sits on the wallpaper (home_box). */
static uint16_t home_at(int x, int y) {
    int a;
    struct rgb c;

    wall(x, y, &c);

    /* Strip: a glass capsule; its marks white, mint while in use. */
    if (x >= STRIP_X && x < STRIP_X + STRIP_W && y >= STRIP_TOP && y < STRIP_BOTTOM) {
        a = rr_cover(x - STRIP_X, y - STRIP_TOP, STRIP_W, STRIP_BOTTOM - STRIP_TOP, STRIP_W * 8);
        over(&c, GLASS, a * 36 / 16);
        if (strip_mark(x, y)) {
            if (home.strip) {
                over(&c, TINT, 256);
            } else {
                over(&c, ON_WALL, 150);
            }
        }
    }

    /* The bar in the top right corner: pull the control center down from it. */
    if (x >= GRAB_X && x < GRAB_X + 36 && y >= GRAB_Y && y < GRAB_Y + 4) {
        over(&c, ON_WALL, rr_cover(x - GRAB_X, y - GRAB_Y, 36, 4, 32) * 110 / 16);
    }
    if (x >= DGRAB_X && x < DGRAB_X + 36 && y >= GRAB_Y && y < GRAB_Y + 4) {
        over(&c, ON_WALL, rr_cover(x - DGRAB_X, y - GRAB_Y, 36, 4, 32) * 110 / 16);
    }

    /* The pill, while it has something to say. */
    if (home.pill && x >= PILL_X && x < PILL_X + PILL_W && y >= PILL_Y && y < PILL_Y + PILL_H) {
        a = rr_cover(x - PILL_X, y - PILL_Y, PILL_W, PILL_H, PILL_H * 8) * 220 / 16;
        if (home.warn) {
            over(&c, 255, 69, 58, a); /* systemRed */
        } else {
            over(&c, BAR, a);
        }
        a = text_ink(&font_s, home.pill, 0, home.pill_x, home.pill_y, x, y);
        over(&c, ON_WALL, a * 235 / 15);
    }

    /* The time, over the date. */
    if (x < CLK_X + CLK_W && y < STRIP_TOP) {
        a = text_ink_row(&home.clock_cur, &font_t, home.clock, 0, CLK_X, CLK_Y, x, y);
        over(&c, ON_WALL, a * 240 / 15);
        a = text_ink_row(&home.date_cur, &font_s, home.date, 0, CLK_X, DATE_Y, x, y);
        over(&c, ON_WALL, a * 170 / 15);
    }

    /* VAIBHAV TECH, faint white, in the middle of the glass. */
    a = text_ink_row(&home.wm_cur, &font_l, "VAIBHAV", 6, home.wm_x, home.wm_y, x, y) +
        text_ink_row(&home.tech_cur, &font_s, "TECH", 9, home.tech_x, home.tech_y, x, y);
    over(&c, ON_WALL, a * 30 / 15);

    return pack(&c, x, y);
}

/*
 * A row across one grid cell is a straight line between its two ends, so a
 * pixel is the one before plus a step: r and b together in one word (16 bits
 * each), g in another, all times 64. Same numbers as wall(), a few times
 * faster.
 */
struct wall_run {
    uint32_t rb, g, drb, dg;
};

static struct wall_run wall_cell(int gx, int y) {
    const uint8_t *a = WG(gx, y / CELL), *b = a + 3 * GRID_W; /* the points above and below */
    int f = y % CELL;
    uint32_t lrb = (a[0] | a[2] << 16) * (CELL - f) + (b[0] | b[2] << 16) * f;
    uint32_t rrb = (a[3] | a[5] << 16) * (CELL - f) + (b[3] | b[5] << 16) * f;
    uint32_t lg = a[1] * (CELL - f) + b[1] * f, rg = a[4] * (CELL - f) + b[4] * f;

    return (struct wall_run){lrb * CELL, lg * CELL, rrb - lrb, rg - lg};
}

/* A row of bare wallpaper, x0..x0+w-1, straight into out: wall() + pack(). */
static void wall_row(int y, int x0, int w, uint16_t *out) {
    uint32_t orb[4], og[4]; /* the dither of a column */

    for (int i = 0; i < 4; i++) {
        orb[i] = (bayer[y & 3][i] >> 1) * 64 * 0x10001u;
        og[i] = (bayer[y & 3][i] >> 2) * 64;
    }
    for (int x = x0, end = x0 + w; x < end;) {
        struct wall_run r = wall_cell(x / CELL, y);
        int f = x % CELL, stop = MIN(end, x - f + CELL);

        r.rb += r.drb * f;
        r.g += r.dg * f;
        for (; x < stop; x++) {
            uint32_t rb = r.rb + orb[x & 3], g = r.g + og[x & 3];

            *out++ = be((rb & 0x3E00) << 2 | (g >> 3 & 0x7E0) | rb >> 25);
            r.rb += r.drb;
            r.g += r.dg;
        }
    }
}

/* The same before the dither, for a row that things lie on. */
static void wall_line(int y, int x0, int w, uint8_t (*out)[3]) {
    for (int x = x0, end = x0 + w; x < end;) {
        struct wall_run r = wall_cell(x / CELL, y);
        int f = x % CELL, stop = MIN(end, x - f + CELL);

        r.rb += r.drb * f;
        r.g += r.dg * f;
        for (; x < stop; x++, out++) {
            (*out)[0] = (r.rb & 0xFFFF) >> 6;
            (*out)[1] = r.g >> 6;
            (*out)[2] = r.rb >> 22;
            r.rb += r.drb;
            r.g += r.dg;
        }
    }
}

/* Redraw a box of the home screen: bare wallpaper row by row, then the
 * pixels under the strip, bar, pill and mark worked out in full. */
static void home_box(int x0, int y0, int w, int h) {
    const struct {
        int x, y, w, h;
        bool on;
    } parts[] = {
        {STRIP_X, STRIP_TOP, STRIP_W, STRIP_BOTTOM - STRIP_TOP, true},
        {GRAB_X, GRAB_Y, 36, 4, true},
        {DGRAB_X, GRAB_Y, 36, 4, true},
        {PILL_X, PILL_Y, PILL_W, PILL_H, home.pill != NULL},
        {CLK_X, CLK_Y, CLK_W, STRIP_TOP - CLK_Y, home.clock[0] != 0},
        {home.wm_x - 4, home.wm_y, home.wm_w + 8, font_l.height, true},
        {home.tech_x - 4, home.tech_y, home.tech_w + 8, font_s.height, true},
    };
    if (w <= 0 || h <= 0) {
        return;
    }
    wall_for(WALL_HOME);
    home.wm_cur = home.tech_cur = home.clock_cur = home.date_cur = (struct ink_cur){0};
    int rows = MIN(h, BUF_PX / w);

    for (int r0 = 0; r0 < h; r0 += rows) {
        int nr = MIN(rows, h - r0);

        take_buf();
        for (int ry = 0; ry < nr; ry++) {
            int y = y0 + r0 + ry;
            uint16_t *row = buf + ry * w;

            wall_row(y, x0, w, row);
            for (int i = 0; i < ARRAY_SIZE(parts); i++) {
                if (!parts[i].on || y < parts[i].y || y >= parts[i].y + parts[i].h) {
                    continue;
                }
                for (int x = MAX(parts[i].x, x0); x < MIN(parts[i].x + parts[i].w, x0 + w); x++) {
                    row[x - x0] = be(home_at(x, y));
                }
            }
        }
        blit(x0, y0 + r0, w, nr);
    }
}

/* The pill at the top says Scroll / Zoom / Drag while that's happening;
 * nothing there otherwise. */
static const char *pill_label(enum gesture_mode mode) {
    static const char *const label[] = {
        [MODE_IDLE] = NULL, [MODE_POINT] = NULL, [MODE_DRAG] = "Drag",
        [MODE_SCROLL] = "Scroll", [MODE_ZOOM] = "Zoom",
    };

    return label[mode];
}

#define LOW_BATTERY 10 /* percent: the pill warns at or below this, on battery */

/* What the pill should say: the gesture, else a low battery, else nothing.
 * Into buf; returns whether it is a warning. */
static bool pill_now(enum gesture_mode mode, char *buf, size_t len) {
    const char *s = pill_label(mode);

    buf[0] = '\0';
    if (s) {
        strncpy(buf, s, len - 1);
        buf[len - 1] = '\0';
        return false;
    }
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    int pct = zmk_battery_state_of_charge();

    /* 0 is "not read yet" at boot. */
    if (pct > 0 && pct <= LOW_BATTERY && !plugged()) {
        snprintf(buf, len, "Battery %d%%", pct);
        return true;
    }
#endif
    return false;
}

/* Returns whether that changed what the pill shows. */
static bool set_pill(enum gesture_mode mode) {
    char now[sizeof(home.pill_buf)];
    bool warn = pill_now(mode, now, sizeof(now));

    if (!strcmp(now, home.pill_buf) && warn == home.warn) {
        return false;
    }
    strcpy(home.pill_buf, now);
    home.warn = warn;
    home.pill = now[0] ? home.pill_buf : NULL;
    if (home.pill) {
        home.pill_x = UI_W / 2 - text_w(&font_s, home.pill, 0) / 2;
    }
    return true;
}

/* Redrawn only when what it says changes: every touch goes idle -> point
 * -> idle, and none of those shows a pill. */
static void draw_pill(enum gesture_mode mode) {
    if (set_pill(mode)) {
        home_box(PILL_X, PILL_Y, PILL_W, PILL_H);
    }
}

static void draw_strip(bool active) {
    home.strip = active;
    home_box(STRIP_X, STRIP_TOP, STRIP_W, STRIP_BOTTOM - STRIP_TOP);
}

static void draw_home(void) {
    /* Middle of the touch area, beside the strip. */
    int cx = nexus_left_handed ? (UI_W - UI_STRIP_W) / 2 : (UI_STRIP_W + UI_W) / 2;

    home.wm_w = text_w(&font_l, "VAIBHAV", 6);
    home.tech_w = text_w(&font_s, "TECH", 9);
    home.wm_x = cx - home.wm_w / 2;
    home.tech_x = cx - home.tech_w / 2;
    home.wm_y = text_y(&font_l, WM_Y);
    home.tech_y = text_y(&font_s, TECH_Y);
    home.pill_y = text_y(&font_s, ST_CY);
    home.strip = false;
    home.pill_buf[0] = '\0'; /* forget the old pill, so set_pill fills it in */
    home.warn = false;
    home.pill = NULL;
    set_pill(shown_mode);
    clock_says(home.clock, home.date);
    home_box(0, 0, UI_W, UI_H);
}

/* --- control center ------------------------------------------------------- */

static void tile(const struct box *b) {
    rrect(b->x, b->y, b->w, b->h, CC_R16, C_TILE, C_BLACK);
}

/* A tile's title (capitals cy below its top) and the grey line under it. */
static void labels(const struct box *b, int cy, const char *title, const char *sub) {
    text(b->x + CC_IN, text_y(&font_m, b->y + cy), b->w - 2 * CC_IN, AL_LEFT, &font_m, title, 0,
         C_WHITE, C_TILE);
    text(b->x + CC_IN, text_y(&font_s, b->y + cy + 21), b->w - 2 * CC_IN, AL_LEFT, &font_s, sub, 0,
         C_GRAY, C_TILE);
}

/* The title line in the Bluetooth and battery tiles; the small ones' at 64. */
#define CC_LAB (L->cc_tall ? 90 : 64)

static int split_of(int lv) {
    return L->slider.h - lv * L->slider.h / 100;
}

/* Slider rows a..b-1: white from the level down, the sun over them. */
static void slider_rows(int a, int b) {
    const struct box *s = &L->slider;
    int split = split_of(level);
    const struct rr r = {s->w, s->h, CC_R16, s->w, split, a, C_WHITE, C_FILL, C_BLACK};
    int sun_split = split - SUN_Y;

    paint_rows(s->x, s->y + a, s->w, b - a, rr_row, &r);
    if (a < SUN_Y + SUN && b > SUN_Y) {
        paint(s->x + (s->w - SUN) / 2, s->y + SUN_Y, SUN, SUN, sun_px, &sun_split);
    }
}

#if NEXUS_DONGLE
static void count_bond(const struct bt_bond_info *info, void *n) {
    ARG_UNUSED(info);
    (*(int *)n)++;
}

/* No dongle bond: it pairs with the next NEXUS dongle that sees it. Asked of
 * the stack, not ZMK's flag, which only updates when advertising restarts:
 * right after "pair again" that still said bonded ("Not connected"). */
static bool dongle_unpaired(void) {
    int n = 0;

    bt_foreach_bond(BT_ID_DEFAULT, count_bond, &n);
    return n == 0;
}
#endif

/* Where the input goes, and how that link is; whether it goes where it was
 * told to. As a dongle peripheral (usb_direct.c) chosen USB goes to the
 * dongle while unplugged, Bluetooth while its computer isn't there; Dongle
 * goes to USB while there is no dongle. */
static bool out_says(char name[16], char sub[16]) {
#if NEXUS_DONGLE
    static const char *const states[] = {"",          "Ready to pair", "Not connected",
                                         "Connected", "",              "Not paired"};
    enum nexus_out want = usb_direct_choice(), now = usb_direct_out();

    if (want == OUT_BLE) {
        enum ble_direct_state st = ble_direct_state();

        snprintf(name, 16, "Bluetooth %d", ble_direct_profile() + 1);
        if (st == BLE_DIRECT_FAILED) {
            snprintf(sub, 16, "Failed (%d)", ble_direct_error());
        } else {
            strcpy(sub, st < ARRAY_SIZE(states) ? states[st] : "");
        }
        return now == OUT_BLE;
    }
    if (want == OUT_USB || now == OUT_USB) {
        strcpy(name, "USB");
        strcpy(sub, want != OUT_USB ? "No dongle" : now == OUT_USB ? "Output" : "Not plugged in");
        return now == OUT_USB;
    }
    strcpy(name, "Dongle");
    strcpy(sub, dongle_link_up() ? "Connected" : "Not connected");
#else
    bool usb = zmk_endpoint_get_preferred_transport() == ZMK_TRANSPORT_USB, up = usb && plugged();

#if NEXUS_HOST_BLE
    up |= !usb && zmk_ble_active_profile_is_connected();
#endif
    strcpy(name, usb ? "USB" : "Bluetooth");
    strcpy(sub, up ? "Connected" : "Not connected");
#endif
    return true;
}

/* The tiles that show live state. As a dongle peripheral, the first is the
 * link to the dongle and the output tile says where everything goes. */
static void draw_tiles(void) {
    char s[6];
    int prof = 0;
    bool up = false, open = false;

#if NEXUS_HOST_BLE
    prof = zmk_ble_active_profile_index();
    up = zmk_ble_active_profile_is_connected();
    open = zmk_ble_active_profile_is_open();
#elif NEXUS_DONGLE
    up = dongle_link_up();
    open = dongle_unpaired();
#endif
    const struct box *bt = &L->bt, *bat = &L->batt, *out = &L->out;
    int d = L->cc_tall ? 44 : 36; /* the badge, smaller in a short tile */

    tile(bt);
    if (NEXUS_DONGLE) {
        badge(bt->x + CC_IN, bt->y + (L->cc_tall ? CC_IN : 12), d, up ? C_BLUE : C_FILL, &font_m,
              "N");
    } else {
        snprintf(s, sizeof(s), "%d", prof + 1);
        badge(bt->x + CC_IN, bt->y + (L->cc_tall ? CC_IN : 12), d, up ? C_BLUE : C_FILL, &font_m,
              s);
    }
    labels(bt, CC_LAB, NEXUS_DONGLE ? "Dongle" : "Bluetooth",
           up ? "Connected" : open ? "Ready to pair" : "Not connected");

    tile(bat);
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    int pct = zmk_battery_state_of_charge();
    int bar_w = bat->w - 2 * CC_IN;
    const struct rr bar = {bar_w, 8, 64, pct * bar_w / 100, 0, 0,
                           pct <= 20 ? C_RED : plugged() ? C_GREEN : C_WHITE, C_FILL, C_TILE};

    snprintf(s, sizeof(s), "%d%%", pct);
    text(bat->x + CC_IN, text_y(&font_l, bat->y + (L->cc_tall ? 34 : 26)), bar_w, AL_LEFT,
         &font_l, s, 0, C_WHITE, C_TILE);
    paint_rows(bat->x + CC_IN, bat->y + (L->cc_tall ? 62 : 44), bar_w, 8, rr_row, &bar);
#endif
    labels(bat, CC_LAB, "Battery", plugged() ? "Plugged in" : "On battery");

    tile(out);
#if NEXUS_DONGLE
    /* A tap opens the Output screen. */
    char title[16], sub[16];
    bool lit = out_says(title, sub);
    const char *badge_s = title[0] == 'B' ? "BT" : title[0] == 'U' ? "USB" : "N";

    if (title[0] == 'D') {
        strcpy(title, "NEXUS");
        strcpy(sub, "Output");
    }
    badge(out->x + CC_IN, out->y + 12, 36, lit ? C_BLUE : C_FILL, &font_s, badge_s);
    labels(out, 64, title, sub);
#else
    bool usb = zmk_endpoint_get_preferred_transport() == ZMK_TRANSPORT_USB;

    badge(out->x + CC_IN, out->y + 12, 36, C_BLUE, &font_s, usb ? "USB" : "BT");
    labels(out, 64, usb ? "USB" : "Bluetooth", "Output");
#endif
}

static void draw_panel(void) {
    page = PAGE_CC;
    if (!comp_h) {
        compose(0, UI_H, draw_panel);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    wordmark(C_BLACK);
    draw_status(C_BLACK);
    draw_tiles();
    slider_rows(0, L->slider.h);

    tile(&L->scr);
    paint(L->scr.x + CC_IN, L->scr.y + 12, 36, 36, moon_px, NULL);
    labels(&L->scr, 64, "Screen off", "Touch to wake");

    /* The shortcut pad (or back to the trackpad from it) and Settings:
     * buttons like iOS's rows. */
    const char *const btn[] = {deck ? "Trackpad" : "Shortcuts", "Settings"};

    for (int i = 0; i < 2; i++) {
        const struct box *b = i ? &L->set_btn : &L->deck_btn;

        rrect(b->x, b->y, b->w, b->h, 10 * 16, C_TILE, C_BLACK);
        text(b->x + CC_IN, text_y(&font_m, b->y + b->h / 2), 100, AL_LEFT, &font_m, btn[i], 0,
             C_WHITE, C_TILE);
        text(b->x + b->w - CC_IN - 12, text_y(&font_m, b->y + b->h / 2), 12, AL_RIGHT, &font_m,
             ">", 0, C_GRAY, C_TILE);
    }
    rrect(UI_W / 2 - 60, L->cc_home_y, 120, 5, 40, C_GRAY, C_BLACK); /* home indicator */
}

/* --- settings page --------------------------------------------------------- */

/* Grouped rows, as in iOS Settings: two sliders (L->g1), five switches
 * (g2), two choices (g3): one column upright, two on its side. */
#define SP_IN 16
#define SP_R16 (12 * 16)
#define SROW_H 48                     /* a slider row */
#define SWROW_H 36                    /* a switch row */
#define CHROW_H 54                    /* a choice: its label, a segmented control */
#define LABEL_W 140                   /* a row's label, clear of its switch */
#define HS_W (L->g1.w - 2 * SP_IN)    /* slider track box */
#define HS_H 26
#define KNOB 11                       /* slider knob radius */
#define SW_W 51                       /* switch, iOS size */
#define SW_H 31
#define SEG_X (L->g3.x + SP_IN)
#define SEG_Y(r) (L->g3.y + (r) * CHROW_H + 25) /* choice r: 0 dim, 1 orientation */
#define SEG_W (L->g3.w - 2 * SP_IN)
#define SEG_H 28

/* Slider row r (0 pointer, 1 scroll): its value, 0-1000. */
static int slider_value(int r) {
    return r == 0 ? (nexus_prefs.speed - PREF_SPEED_MIN) * 1000 / (PREF_SPEED_MAX - PREF_SPEED_MIN)
                  : (PREF_SCROLL_MAX - nexus_prefs.scroll_px) * 1000 /
                        (PREF_SCROLL_MAX - PREF_SCROLL_MIN);
}

static void set_slider_value(int r, int v) {
    v = CLAMP(v, 0, 1000);
    if (r == 0) {
        nexus_prefs.speed = PREF_SPEED_MIN + v * (PREF_SPEED_MAX - PREF_SPEED_MIN) / 1000;
    } else {
        nexus_prefs.scroll_px = PREF_SCROLL_MAX - v * (PREF_SCROLL_MAX - PREF_SCROLL_MIN) / 1000;
    }
}

/* A track filled blue up to the knob, the knob white, on a tile. */
static uint16_t hslider_px(int px, int py, const void *p) {
    int vx = *(const int *)p, ty = HS_H / 2 - 2;
    uint16_t c = C_TILE;

    if (px >= KNOB - 2 && px < HS_W - KNOB + 2 && py >= ty && py < ty + 4) {
        c = mix(px < vx ? C_BLUE : C_FILL, C_TILE,
                rr_cover(px - (KNOB - 2), py - ty, HS_W - 2 * KNOB + 4, 4, 32));
    }
    return mix(C_WHITE, c, disc(px, py, vx * 16 + 8, HS_H * 8, KNOB * 16));
}

static void draw_hslider(int r) {
    int vx = KNOB + slider_value(r) * (HS_W - 2 * KNOB) / 1000;

    paint(L->g1.x + SP_IN, L->g1.y + r * SROW_H + SROW_H - HS_H, HS_W, HS_H, hslider_px, &vx);
}

/* An iOS switch: green with the knob right when on. */
static uint16_t switch_px(int px, int py, const void *p) {
    bool on = *(const bool *)p;
    uint16_t c = mix(on ? C_GREEN : C_FILL, C_TILE, rr_cover(px, py, SW_W, SW_H, SW_H * 8));
    int kx16 = on ? (SW_W * 16 - 16 - 216) : (16 + 216);

    return mix(C_WHITE, c, disc(px, py, kx16, SW_H * 8, 216));
}

static void draw_switch(int r) {
    bool on = r == 0   ? nexus_prefs.natural
              : r == 1 ? nexus_prefs.tap_to_click
              : r == 2 ? nexus_left_handed
              : r == 3 ? nexus_palm_guard
                       : nexus_smooth_motion;

    paint(L->g2.x + L->g2.w - SP_IN - SW_W, L->g2.y + r * SWROW_H + (SWROW_H - SW_H) / 2, SW_W,
          SW_H, switch_px, &on);
}

static int dim_index(void) {
    for (int i = 0; i < ARRAY_SIZE(dim_choices); i++) {
        if (dim_choices[i] == dim_s) {
            return i;
        }
    }
    return 0;
}

/* Segmented control r of n names: the chosen segment lighter. */
static void draw_choice(int r, const char *const *names, int n, int sel) {
    int sw = SEG_W / n, y = SEG_Y(r);

    rrect(SEG_X, y, SEG_W, SEG_H, 8 * 16, C_FILL, C_TILE);
    rrect(SEG_X + sel * sw + 2, y + 2, sw - 4, SEG_H - 4, 7 * 16, C_GRAY3, C_FILL);
    for (int i = 0; i < n; i++) {
        int tw = text_w(&font_s, names[i], 0);

        text(SEG_X + i * sw + (sw - tw) / 2, text_y(&font_s, y + SEG_H / 2), tw, AL_LEFT, &font_s,
             names[i], 0, C_WHITE, i == sel ? C_GRAY3 : C_FILL);
    }
}

static void draw_dim_choice(void) {
    draw_choice(0, dim_names, ARRAY_SIZE(dim_choices), dim_index());
}

static void row_label(const struct box *g, int y, int cy, const char *s) {
    text(g->x + SP_IN, text_y(&font_m, y + cy), LABEL_W, AL_LEFT, &font_m, s, 0, C_WHITE, C_TILE);
}

/* A group's divider under row y. */
static void divider(const struct box *g, int y) {
    fill(g->x + SP_IN, y, g->w - SP_IN, 1, C_FILL);
}

static void draw_settings(void) {
    page = PAGE_SETTINGS;
    if (!comp_h) {
        compose(0, UI_H, draw_settings);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    int tw = text_w(&font_m, "Settings", 0);

    text(12, text_y(&font_m, 22), 70, AL_LEFT, &font_m, "< Back", 0, C_BLUE, C_BLACK);
    text((UI_W - tw) / 2, text_y(&font_m, 22), tw, AL_LEFT, &font_m, "Settings", 0, C_WHITE,
         C_BLACK);
#if IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE)
    text(UI_W - 112, text_y(&font_m, 22), 100, AL_RIGHT, &font_m, "Edit from PC", 0, C_BLUE,
         C_BLACK);
#endif

    static const char *const sliders[] = {"Pointer speed", "Scroll speed"};
    static const char *const switches[] = {"Natural scrolling", "Tap to click", "Left-handed",
                                           "Palm guard", "Smooth motion"};
    static const char *const choices[] = {"Dim screen after", "Orientation"};
    const struct box *g1 = &L->g1, *g2 = &L->g2, *g3 = &L->g3;

    rrect(g1->x, g1->y, g1->w, g1->h, SP_R16, C_TILE, C_BLACK);
    for (int r = 0; r < ARRAY_SIZE(sliders); r++) {
        if (r) {
            divider(g1, g1->y + r * SROW_H);
        }
        row_label(g1, g1->y + r * SROW_H, 14, sliders[r]);
        draw_hslider(r);
    }

    rrect(g2->x, g2->y, g2->w, g2->h, SP_R16, C_TILE, C_BLACK);
    for (int r = 0; r < ARRAY_SIZE(switches); r++) {
        if (r) {
            divider(g2, g2->y + r * SWROW_H);
        }
        row_label(g2, g2->y + r * SWROW_H, SWROW_H / 2, switches[r]);
        draw_switch(r);
    }

    rrect(g3->x, g3->y, g3->w, g3->h, SP_R16, C_TILE, C_BLACK);
    for (int r = 0; r < ARRAY_SIZE(choices); r++) {
        if (r) {
            divider(g3, g3->y + r * CHROW_H);
        }
        row_label(g3, g3->y + r * CHROW_H, 15, choices[r]);
    }
    draw_dim_choice();
    draw_choice(1, orient_names, ORIENT_COUNT, nexus_orient);

    text(0, text_y(&font_s, L->hint_cy), UI_W, AL_CENTER, &font_s,
         NEXUS_DONGLE ? "Hold the Dongle tile to pair again"
                      : "Hold the Bluetooth tile to forget its device",
         0, C_GRAY3, C_BLACK);
    rrect(UI_W / 2 - 60, L->set_home_y, 120, 5, 40, C_GRAY, C_BLACK); /* home indicator */
}

/* --- shortcut pad ---------------------------------------------------------- */

/* 3 x 4 keys, Stream Deck style: a coloured key, its icon and label white. */
#define DK_KEY (L->dk_key) /* 3 x 4 upright, 4 x 3 on its side */
#define DK_X (L->dk_x)
#define DK_Y (L->dk_y)
#define DK_R16 (18 * 16)
#define DK_ICON_Y (L->dk_icon_y)
#define DK_LABEL_CY (L->dk_label_cy)
#define DK_SWIPE 50 /* px sideways to turn the page */
#define DOTS_Y (L->dots_y)

/*
 * Hold a button (or an empty place) and the pad shows the shortcuts it
 * started with (shortcuts.c's pages, the catalog) in its own place: tap one
 * and the button becomes it, swipe sideways for the catalog's other pages,
 * Remove (top right) takes the button away, swipe up leaves it as it was.
 * deck_page is then the catalog's page; pick_from the pad's.
 */
#define PICK_MS 600
static int8_t pick_slot = -1; /* the button being changed (n: a new one), -1: not picking */
static bool pick_for_editor;  /* the editor's Built-in shortcut: what is picked goes back there */
static uint8_t pick_from;
static struct deck_page pick_cat; /* the catalog page shown */

static const struct deck_page *shown(void) {
    return pick_slot >= 0 ? &pick_cat : &deck_pages[deck_page];
}

struct key_look {
    const struct shortcut *s;
    const uint8_t *bits;  /* its icon */
    const uint16_t *rgb;  /* its colours, or NULL: white */
    uint16_t c;   /* the key, pressed darker */
    int lx, ly;   /* label line */
    int size, icon_y; /* the tile, and a 40 px icon's top there */
    int isz, ix0, iy0; /* the icon as drawn: its size (DECK_ICON_PX) and where */
    uint16_t title;    /* the label's colour */
};

/* Where the button's icon goes, at its size, centred where a 40 px one is;
 * the label's colour (0: white). Before painting a key_look. */
static void key_look_place(struct key_look *k) {
    k->isz = DECK_ICON_PX(k->s->icon_size);
    k->ix0 = (k->size - k->isz) / 2;
    k->iy0 = k->icon_y + ICON_SIZE / 2 - k->isz / 2;
    k->title = k->s->label_color ? k->s->label_color : C_WHITE;
}

/* An icon's alpha at (x, y) of its 40 x 40, held to the edge. */
static int icon_alpha(const uint8_t *bits, int x, int y) {
    x = CLAMP(x, 0, ICON_SIZE - 1);
    y = CLAMP(y, 0, ICON_SIZE - 1);
    uint8_t b = bits[y * (ICON_SIZE / 2) + x / 2];

    return x & 1 ? b & 0xF : b >> 4;
}

/* Pixel (ix, iy) of an icon drawn isz px: its alpha (bilinear, so a smaller
 * or larger icon stays smooth) and its ink (its colour, the nearest pixel's,
 * or white). */
static int icon_scaled(const struct key_look *k, int ix, int iy, uint16_t *ink) {
    if (k->isz == ICON_SIZE) {
        *ink = k->rgb ? k->rgb[iy * ICON_SIZE + ix] : C_WHITE;
        return icon_alpha(k->bits, ix, iy);
    }
    /* The source point under the pixel's centre, in 1/256 px. */
    int sx = MAX(((2 * ix + 1) * ICON_SIZE * 128) / k->isz - 128, 0);
    int sy = MAX(((2 * iy + 1) * ICON_SIZE * 128) / k->isz - 128, 0);
    int x0 = sx >> 8, y0 = sy >> 8, fx = sx & 255, fy = sy & 255;
    int top = icon_alpha(k->bits, x0, y0) * (256 - fx) + icon_alpha(k->bits, x0 + 1, y0) * fx;
    int bot = icon_alpha(k->bits, x0, y0 + 1) * (256 - fx) +
              icon_alpha(k->bits, x0 + 1, y0 + 1) * fx;

    *ink = k->rgb ? k->rgb[MIN((sy + 128) >> 8, ICON_SIZE - 1) * ICON_SIZE +
                           MIN((sx + 128) >> 8, ICON_SIZE - 1)]
                  : C_WHITE;
    return (top * (256 - fy) + bot * fy + 32768) >> 16;
}

#define ED_PV 88 /* the editor's preview tile */

/* A button: its colour, its icon, its label, its corners. */
static void key_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct key_look *k = ctx;
    int iy = y - k->iy0, ly = y - k->ly;

    run(out, w, k->c);
    if (ly >= 0 && ly < font_s.height) {
        uint16_t ink[16];

        inks(ink, k->title, k->c);
        glyphs_row(&font_s, k->s->label, 0, k->lx, ly, w, ink, out);
    }
    if (iy >= 0 && iy < k->isz) {
        for (int ix = 0; ix < k->isz; ix++) {
            uint16_t ink;
            int a = icon_scaled(k, ix, iy, &ink);

            if (a) {
                out[k->ix0 + ix] = be(mix(ink, k->c, a + (a >> 3)));
            }
        }
    }
    corners(out, y, k->size, k->size, DK_R16, C_BLACK);
}

static void key_at(int i, int *x, int *y) {
    *x = DK_X + i % L->dk_cols * (DK_KEY + L->dk_gx);
    *y = DK_Y + i / L->dk_cols * (DK_KEY + L->dk_gy);
}

static void draw_key(int i, bool pressed) {
    int x, y;

    if (deck_page >= deck_page_count || i < 0 || i >= shown()->n) {
        return; /* the game pad's page has no keys */
    }
    const struct deck_page *pg = shown();

    uint16_t c = pg->keys[i].color;
    struct key_look k = {
        &pg->keys[i], deck_icon(pg->keys[i].icon), deck_icon_rgb(pg->keys[i].icon),
        pressed ? mix(C_BLACK, c, 6) : c,
        (DK_KEY - text_w(&font_s, pg->keys[i].label, 0)) / 2, text_y(&font_s, DK_LABEL_CY)};

    k.size = DK_KEY;
    k.icon_y = DK_ICON_Y;
    key_look_place(&k);
    key_at(i, &x, &y);
    paint_rows(x, y, DK_KEY, DK_KEY, key_row, &k);
}

/* The key under (x, y), or -1. */
static int key_hit(int x, int y) {
    if (deck_page >= deck_page_count) {
        return -1;
    }
    for (int i = 0; i < shown()->n; i++) {
        int kx, ky;

        key_at(i, &kx, &ky);
        if (x >= kx && x < kx + DK_KEY && y >= ky && y < ky + DK_KEY) {
            return i;
        }
    }
    return -1;
}

/* The button's place under (x, y), filled or not, or -1. */
static int slot_at(int x, int y) {
    for (int i = 0; i < DECK_KEYS; i++) {
        int kx, ky;

        key_at(i, &kx, &ky);
        if (x >= kx && x < kx + DK_KEY && y >= ky && y < ky + DK_KEY) {
            return i;
        }
    }
    return -1;
}

/* After the shortcut pages: the dial, the game pad, the TV remote
 * (DIAL_PAGE, PAD_PAGE, REMOTE_PAGE), then the music screen (ui_music.c) and
 * the dashboard (ui_dash.c). */
#define MUSIC_PAGE (deck_page_count + 3)
#define DASH_PAGE (deck_page_count + 4)
#define ALL_PAGES (deck_page_count + 6) /* the trackpad among them */

/* One dot per page, the one showing lit. */
static void draw_dots(uint16_t lit, uint16_t bg) {
    /* Picking: one dot per catalog page. */
    int n = pick_slot >= 0 ? deck_page_count : ALL_PAGES;
    int on = pick_slot >= 0 ? deck_page : deck_page + 1, x0 = L->dots_cx - (n - 1) * 7 - 4;

    for (int i = 0; i < n; i++) {
        rrect(x0 + i * 14, DOTS_Y - 4, 8, 8, 64, i == on ? lit : C_GRAY3, bg);
    }
}

/* Cuts s to w px, ending it in "..." (s has room for three more). */
static void fit(char *s, const struct aa_font *f, int w) {
    size_t n = strlen(s);

    while (n && text_w(f, s, 0) > w) {
        n--;
        while (n && strchr(" -,(", s[n - 1])) {
            n--; /* no space or dash before the dots */
        }
        strcpy(s + n, "...");
    }
}

/* The computer the input goes to, or nothing while it doesn't talk. */
static struct host_info host_now(void) {
    struct host_info h = host_info_get();

    if (!h.link || (usb_direct_out() == OUT_DONGLE && !dongle_link_up())) {
        h = (struct host_info)HOST_NOTHING;
    }
    return h;
}

/* The right half of a shortcut page's top: the song over its artist (grey
 * while paused), or with no song the time over the date; on its side, where
 * there is no height for two lines, the one beside the other. Then the
 * button to the music screen. */
#define MB_D (UI_LANDSCAPE ? 24 : 30) /* the button, round */
#define MB_X (UI_W - 16 - MB_D)
#define MB_Y (UI_LANDSCAPE ? 14 : 16)

struct head {
    char one[2 * HOST_TEXT + 6], two[HOST_TEXT + 3];
    bool song, lit;
};

static struct head head; /* as drawn */

static int head_x(void) {
    return 20 + text_w(&font_m, deck_pages[deck_page].name, 0) + 16;
}

static void head_load(struct head *t) {
    const struct host_info h = host_now();
    int w = MB_X - 10 - head_x();

    memset(t, 0, sizeof(*t));
    t->song = h.title[0];
    t->lit = h.playing || !t->song;
    if (t->song) {
        strcpy(t->one, h.title); /* there is room for both, a dash and the dots */
        strcpy(t->two, h.artist);
    } else {
        clock_says(t->one, t->two);
    }
    if (UI_LANDSCAPE && t->two[0]) {
        strcat(strcat(t->one, t->song ? " - " : "  "), t->two);
        t->two[0] = '\0';
    }
    fit(t->one, &font_s, w);
    fit(t->two, &font_s, w);
}

/* Each line clears its own box and only the rest is filled, so a redraw
 * doesn't flicker. */
static void draw_head(bool show) {
    int x = head_x(), w = MB_X - 10 - x, y = text_y(&font_s, 21), end = DK_Y;
    int at = text_y(&font_s, head.two[0] ? 21 : UI_LANDSCAPE ? 24 : 30);

    if (!show || !head.one[0]) {
        fill(x, y, w, end - y, C_BLACK);
        return;
    }
    fill(x, y, w, at - y, C_BLACK);
    text(x, at, w, AL_RIGHT, &font_s, head.one, 0, head.lit ? C_WHITE : C_GRAY, C_BLACK);
    at += font_s.height;
    if (head.two[0]) {
        text(x, at, w, AL_RIGHT, &font_s, head.two, 0, C_GRAY, C_BLACK);
        at += font_s.height;
    }
    fill(x, at, w, end - at, C_BLACK);
}

/* A white note on a pink disc, as the music app's icon. */
static void music_btn_row(int y, int w, uint16_t *out, const void *ctx) {
    static const struct shortcut none;
    int isz = w * 2 / 3, in = (w - isz) / 2;
    const struct key_look k = {.s = &none, .bits = deck_icon(ICON_MUSIC), .isz = isz};
    uint16_t c = mix(RGB(255, 55, 95), RGB(255, 100, 130), y * 16 / w), ink;

    run(out, w, c);
    for (int x = 0; x < isz && y >= in && y < in + isz; x++) {
        out[in + x] = be(mix(C_WHITE, c, icon_scaled(&k, x, y - in, &ink)));
    }
    corners(out, y, w, w, w * 8, C_BLACK);
}

/* The top of a page of the pad: the low-battery warning, where the
 * trackpad's pill shows it (the pad may be up all day), or on a shortcut
 * page the song. */
static void draw_music(void);
static void mu_update(void);
static void music_release(void);
static void mw_load(uint8_t style);
static void draw_dash(void);
static void dash_update(void);
static void dash_sample(void);

static void deck_status(void) {
    if (page == PAGE_DECK && deck_page == MUSIC_PAGE) {
        mu_update(); /* its battery is red when low: no warning on top */
        return;
    }
    if (page == PAGE_DECK && deck_page == DASH_PAGE) {
        dash_update();
        return;
    }
    char s[sizeof(home.pill_buf)];
    bool warn = pill_now(MODE_IDLE, s, sizeof(s));

    static bool warned;

    if (warned && !warn) {
        fill(PILL_X, PILL_Y, PILL_W, PILL_H, C_BLACK);
    }
    warned = warn;
    if (page == PAGE_DECK && deck_page < deck_page_count && pick_slot < 0) {
        text(20, text_y(&font_m, 22), text_w(&font_m, deck_pages[deck_page].name, 0) + 16,
             AL_LEFT, &font_m, deck_pages[deck_page].name, 0, C_WHITE, C_BLACK);
        head_load(&head);
        draw_head(!warn);
    }
    if (warn) {
        rrect(PILL_X, PILL_Y, PILL_W, PILL_H, PILL_H * 8, C_RED, C_BLACK);
        text(PILL_X + 4, text_y(&font_s, ST_CY), PILL_W - 8, AL_CENTER, &font_s, s, 0, C_WHITE,
             C_RED);
    }
}

/* --- game pad: after the jog dial ---------------------------------------------- */

/*
 * In Apple's style for on-screen controls (iOS's virtual game controller):
 * monochrome glass lit from above, a round D-pad whose held quarter lights
 * up, A and B that flash white while held, and Games / Back / Start as small
 * round icons with captions. tools/render_screens.py draws the same, for the
 * README; keep the two in step.
 *
 * Each button is held as long as a finger is on it, two fingers at once,
 * and a finger can roll from one D-pad direction (or button) to the next.
 * What they send is in gamepad.h: NEXUS actions through the dongle, keys on
 * its own. A finger landing anywhere else turns the page or pulls the control
 * center, as on the shortcut pages.
 */
#define PAD_PAGE (deck_page_count + 1) /* after the shortcut pages and the dial */
#define GP_SYS_Y (L->gp_sys_y) /* Games, Back, Start */
#define GP_SYS_R 22
#define GP_SYS_X(i) (L->gp_sys_x0 + (i) * 80)
#define GP_CAP_CY (L->gp_cap_cy)
#define GD_X (L->gd_x) /* the D-pad */
#define GD_Y (L->gd_y)
#define GD_R 86
#define GD_CORE 24
#define GA_X (L->ga_x)
#define GA_Y (L->ga_y)
#define GA_R 42
#define GB_X (L->gb_x)
#define GB_Y (L->gb_y)
#define GB_R 38
#define GP_SLOP 10          /* px around a button that still hits it */
#define GP_CENTRE PAD_COUNT /* on the D-pad's middle: no direction yet */
#define GP_NONE (-1)
#define GP_NO_ID 0xFF

/* The glass, in 8-bit colour: shade_row() dithers it down to RGB565 as the
 * wallpaper is (pack), so the few dark greys it has don't show as bands. */
static const struct rgb M_TOP = {74, 74, 80}, M_BOT = {30, 30, 34};
static const struct rgb M_RIM_TOP = {136, 136, 144}, M_RIM_BOT = {50, 50, 56};
#define M_DOWN RGB(236, 236, 242) /* held: white, the glyph dark */
#define M_INK RGB(18, 18, 20)
#define M_ARROW RGB(168, 168, 176)
#define M_DIV RGB(22, 22, 24)
#define M_CORE RGB(26, 26, 28)

#define PAD_LABEL(name, label, act, key) label,
static const char *const pad_label[] = {PAD_BUTTONS(PAD_LABEL)};
#undef PAD_LABEL

static uint16_t pad_down; /* buttons held: drawn lit */

/* Up to two fingers on the buttons, each on one (or GP_NONE). */
static struct {
    uint8_t id;
    int8_t btn;
} pad_f[2] = {{GP_NO_ID, GP_NONE}, {GP_NO_ID, GP_NONE}};

/* Not through the dongle (on its own, or over USB or Bluetooth straight to
 * a computer) there is no Game Center to open: that button is empty. */
static bool pad_off(int b) {
    return b == PAD_GAMES && (!NEXUS_DONGLE || usb_direct_out() != OUT_DONGLE);
}

/* Row y of h, top to bot, ordered-dithered: by column & 3. */
static void shade_row(struct rgb top, struct rgb bot, int y, int h, uint16_t *out) {
    int t = y * 256 / h;
    const struct rgb c = {top.r + (bot.r - top.r) * t / 256, top.g + (bot.g - top.g) * t / 256,
                          top.b + (bot.b - top.b) * t / 256};

    for (int x = 0; x < 4; x++) {
        out[x] = pack(&c, x, y);
    }
}

/* A round-capped stroke w16 / 16 px wide from a to b (1/16 px): ink 0-16. */
static int seg_ink(int px, int py, int ax, int ay, int bx, int by, int w16) {
    int x = px * 16 + 8, y = py * 16 + 8, dx = bx - ax, dy = by - ay;
    int t = CLAMP(((x - ax) * dx + (y - ay) * dy) * 256 / (dx * dx + dy * dy), 0, 256);
    int qx = ax + dx * t / 256, qy = ay + dy * t / 256;

    return CLAMP(w16 / 2 + 8 - (int)isqrt((x - qx) * (x - qx) + (y - qy) * (y - qy)), 0, 16);
}

/* A triangle pointing along u: its tip at tip16, its base len16 back and
 * half16 wide each side there. */
static int tri_ink(int u16, int v16, int tip16, int len16, int half16) {
    if (u16 > tip16 + 8 || u16 < tip16 - len16) {
        return 0;
    }
    return CLAMP((tip16 - u16) * half16 / len16 - v16 + 8, 0, 16);
}

enum gp_glyph {
    G_NONE, G_LETTER, G_GRID, G_CHEVRON, G_PLAY,
    /* the TV remote's */
    G_POWER, G_SEARCH, G_MENU, G_HOME, G_MINUS, G_PLUS, G_MUTE, G_KEYBOARD,
    G_SPEAKER, /* the music screen's volume */
};

/* A ring of radius r16 and width w16 round (cx, cy), all in 1/16 px: ink 0-16. */
static int ring_ink(int px, int py, int cx, int cy, int r16, int w16) {
    int x = px * 16 + 8 - cx, y = py * 16 + 8 - cy;

    return CLAMP(w16 / 2 + 8 - abs((int)isqrt(x * x + y * y) - r16), 0, 16);
}

struct gp_round {
    int r;
    bool down;
    uint8_t glyph;
    const char *s; /* G_LETTER */
    int lx, ly;
};

static int glyph_ink(const struct gp_round *b, int px, int py) {
    int c = b->r * 16;

    switch (b->glyph) {
    case G_LETTER: {
        int a = text_ink(&font_l, b->s, 0, b->lx, b->ly, px, py);

        return a + (a >> 3);
    }
    case G_GRID: { /* Games: four rounded squares, 8 px, a 4 px gap */
        int x = px - (b->r - 10), y = py - (b->r - 10);

        if (x < 0 || x >= 20 || y < 0 || y >= 20 || (x >= 8 && x < 12) || (y >= 8 && y < 12)) {
            return 0;
        }
        return rr_cover(x % 12, y % 12, 8, 8, 40);
    }
    case G_CHEVRON: /* Back */
        return MAX(seg_ink(px, py, c + 48, c - 136, c - 72, c, 56),
                   seg_ink(px, py, c - 72, c, c + 48, c + 136, 56));
    case G_PLAY: /* Start */
        return tri_ink(px * 16 + 8 - c + 40, abs(py * 16 + 8 - c), 168, 240, 144);
    case G_POWER: { /* a ring open at the top, a stroke down into it */
        int top = py * 16 + 8 - c < -48 && abs(px * 16 + 8 - c) < 80;

        return MAX(top ? 0 : ring_ink(px, py, c, c + 16, 128, 36),
                   seg_ink(px, py, c, c - 152, c, c - 16, 36));
    }
    case G_SEARCH: /* a lens and its handle */
        return MAX(ring_ink(px, py, c - 24, c - 24, 88, 36),
                   seg_ink(px, py, c + 48, c + 48, c + 120, c + 120, 44));
    case G_MENU: /* three lines */
        return MAX(MAX(seg_ink(px, py, c - 112, c - 80, c + 112, c - 80, 36),
                       seg_ink(px, py, c - 112, c, c + 112, c, 36)),
                   seg_ink(px, py, c - 112, c + 80, c + 112, c + 80, 36));
    case G_HOME: /* a roof on a box */
        return MAX(MAX(seg_ink(px, py, c - 136, c - 8, c, c - 136, 36),
                       seg_ink(px, py, c, c - 136, c + 136, c - 8, 36)),
                   MAX(MAX(seg_ink(px, py, c - 88, c - 48, c - 88, c + 120, 36),
                           seg_ink(px, py, c + 88, c - 48, c + 88, c + 120, 36)),
                       seg_ink(px, py, c - 88, c + 120, c + 88, c + 120, 36)));
    case G_MINUS:
        return seg_ink(px, py, c - 104, c, c + 104, c, 40);
    case G_PLUS:
        return MAX(seg_ink(px, py, c - 104, c, c + 104, c, 40),
                   seg_ink(px, py, c, c - 104, c, c + 104, 40));
    case G_SPEAKER: /* the same, sounding */
    case G_MUTE: { /* a speaker, crossed out */
        int x = px * 16 + 8 - c, y = abs(py * 16 + 8 - c);
        int cone = x >= -136 && x <= -8 && y <= (x < -72 ? 48 : 48 + (x + 72) * 72 / 64) ? 16 : 0;

        if (b->glyph == G_SPEAKER) {
            int wave = x + 16 > y ? MAX(ring_ink(px, py, c - 16, c, 80, 28),
                                        ring_ink(px, py, c - 16, c, 144, 28))
                                  : 0;

            return MAX(cone, wave);
        }
        return MAX(cone, MAX(seg_ink(px, py, c + 32, c - 64, c + 136, c + 40, 32),
                             seg_ink(px, py, c + 32, c + 40, c + 136, c - 64, 32)));
    }
    case G_KEYBOARD: { /* its outline, two rows of keys, a space bar */
        int ink = MAX(MAX(seg_ink(px, py, c - 144, c - 96, c + 144, c - 96, 28),
                          seg_ink(px, py, c - 144, c + 96, c + 144, c + 96, 28)),
                      MAX(seg_ink(px, py, c - 144, c - 96, c - 144, c + 96, 28),
                          seg_ink(px, py, c + 144, c - 96, c + 144, c + 96, 28)));

        for (int i = -1; i <= 1; i++) {
            ink = MAX(ink, seg_ink(px, py, c + i * 72 - 8, c - 36, c + i * 72 + 8, c - 36, 36));
            ink = MAX(ink, seg_ink(px, py, c + i * 72 - 8, c + 4, c + i * 72 + 8, c + 4, 36));
        }
        return MAX(ink, seg_ink(px, py, c - 64, c + 48, c + 64, c + 48, 28));
    }
    default:
        return 0;
    }
}

#define GLYPH_R 12 /* every glyph but a letter is within this of the centre */

/* A round glass button, or white while held; its glyph white, or dark. Only
 * its edge needs the distance from the centre. */
static void round_row(int py, int w, uint16_t *out, const void *p) {
    const struct gp_round *b = p;
    const int r16 = b->r * 16, dy = py * 16 + 8 - r16;
    const int in2 = (r16 - 24) * (r16 - 24), out2 = (r16 + 8) * (r16 + 8);
    bool letter = b->glyph == G_LETTER, marks = letter || abs(py - b->r) <= GLYPH_R;
    uint16_t glass[4], rim[4], ink = b->down ? M_INK : C_WHITE;

    shade_row(M_TOP, M_BOT, py, 2 * b->r, glass);
    shade_row(M_RIM_TOP, M_RIM_BOT, py, 2 * b->r, rim);
    for (int px = 0; px < w; px++) {
        int dx = px * 16 + 8 - r16, d2 = dx * dx + dy * dy, cov = 16;
        uint16_t c = b->down ? M_DOWN : glass[px & 3];

        if (d2 >= out2) {
            out[px] = C_BLACK;
            continue;
        }
        if (d2 > in2) {
            int d = isqrt(d2);

            cov = CLAMP(r16 + 8 - d, 0, 16);
            if (!b->down) {
                c = mix(rim[px & 3], c, CLAMP(d - (r16 - 24), 0, 16));
            }
        }
        if (marks && (letter || abs(px - b->r) <= GLYPH_R)) {
            c = mix(ink, c, glyph_ink(b, px, py));
        }
        out[px] = be(mix(c, C_BLACK, cov));
    }
}

/* What a D-pad shows: the held quarters (a bit each, PAD_UP to PAD_RIGHT),
 * its core's radius, and on the TV remote an OK in the core. */
struct dpad {
    uint16_t down;
    int core;
    const char *ok; /* NULL: the game pad's sunk core */
    bool ok_down;
    int lx, ly;
};

#define M_OK RGB(58, 58, 62) /* the TV remote's OK, a step up from the glass */

/* The D-pad: a glass disc in four quarters, the held one lit, an arrow in
 * each, a sunk core (or OK). */
static void dpad_row(int py, int w, uint16_t *out, const void *p) {
    const struct dpad *q = p;
    const int r16 = GD_R * 16, core = q->core * 16, dy = py * 16 + 8 - r16;
    const int in2 = (r16 - 24) * (r16 - 24), out2 = (r16 + 8) * (r16 + 8);
    const int core2 = (core - 8) * (core - 8), ring2 = (core + 8) * (core + 8);
    uint16_t glass[4], rim[4];

    shade_row(M_TOP, M_BOT, py, 2 * GD_R, glass);
    shade_row(M_RIM_TOP, M_RIM_BOT, py, 2 * GD_R, rim);
    for (int px = 0; px < w; px++) {
        int dx = px * 16 + 8 - r16, d2 = dx * dx + dy * dy, cov = 16;

        if (d2 >= out2) {
            out[px] = C_BLACK;
            continue;
        }
        int ax = abs(dx), ay = abs(dy);
        bool vert = ay >= ax;
        int way = vert ? (dy < 0 ? PAD_UP : PAD_DOWN) : (dx < 0 ? PAD_LEFT : PAD_RIGHT);
        bool held = q->down & BIT(way);
        uint16_t c = glass[px & 3];

        if (d2 >= core2) {
            /* the distance matters only at the core's edge and the rim's */
            int d = d2 <= ring2 || d2 > in2 ? (int)isqrt(d2) : r16 - 24;

            if (d > core) {
                if (held) {
                    c = mix(C_WHITE, c, 5);
                }
                /* dividers along the diagonals */
                c = mix(M_DIV, c, CLAMP(20 - abs(ax - ay) * 181 / 256, 0, 12));
            }
            c = mix(!q->ok ? M_CORE : q->ok_down ? M_DOWN : M_OK, c, CLAMP(core + 8 - d, 0, 16));
            c = mix(rim[px & 3], c, CLAMP(d - (r16 - 24), 0, 16));
            cov = CLAMP(r16 + 8 - d, 0, 16);
        } else {
            c = !q->ok ? M_CORE : q->ok_down ? M_DOWN : M_OK;
        }
        if (q->ok && d2 < core * core) {
            int a = text_ink(&font_m, q->ok, 0, q->lx, q->ly, px, py);

            c = mix(q->ok_down ? M_INK : C_WHITE, c, a + (a >> 3));
        }
        c = mix(held ? C_WHITE : M_ARROW, c,
                tri_ink(vert ? ay : ax, vert ? ax : ay, (GD_R - 17) * 16, 14 * 16, 11 * 16));
        out[px] = be(mix(c, C_BLACK, cov));
    }
}

static bool pad_shown(void) {
    return panel && page == PAGE_DECK && deck_page == PAD_PAGE;
}

static void draw_round(int cx, int cy, int r, uint8_t glyph, const char *s, bool down) {
    const struct gp_round b = {r, down, glyph, s,
                               s ? r - text_w(&font_l, s, 0) / 2 : 0,
                               s ? text_y(&font_l, r) : 0};

    paint_rows(cx - r, cy - r, 2 * r, 2 * r, round_row, &b);
}

static void draw_pad_btn(int b) {
    if (!pad_shown() || b < 0 || b >= PAD_COUNT) {
        return;
    }
    bool on = pad_down & BIT(b);

    if (b <= PAD_RIGHT) {
        const struct dpad d = {pad_down, GD_CORE};

        paint_rows(GD_X - GD_R, GD_Y - GD_R, 2 * GD_R, 2 * GD_R, dpad_row, &d);
    } else if (b == PAD_A) {
        draw_round(GA_X, GA_Y, GA_R, G_LETTER, pad_label[b], on);
    } else if (b == PAD_B) {
        draw_round(GB_X, GB_Y, GB_R, G_LETTER, pad_label[b], on);
    } else {
        static const uint8_t glyphs[] = {G_GRID, G_CHEVRON, G_PLAY};
        int i = b - PAD_GAMES;

        draw_round(GP_SYS_X(i), GP_SYS_Y, GP_SYS_R, pad_off(b) ? G_NONE : glyphs[i], NULL,
                   on && !pad_off(b));
    }
}

/* Under the title: whether the dongle is there, or what the keys are. */
static void draw_pad_status(void) {
    bool up = true;
    const char *s = "Arrows, X, Z, Enter, Esc";

#if NEXUS_DONGLE
    up = dongle_link_up();
    s = up ? "NEXUS connected" : "NEXUS not connected";
    if (usb_direct_out() != OUT_DONGLE) { /* the keys go to the computer */
        up = true;
        s = "Arrows, X, Z, Enter, Esc";
    }
#endif
    rrect(20, 42, 8, 8, 64, up ? C_GREEN : C_GRAY3, C_BLACK);
    text(34, text_y(&font_s, 46), 220, AL_LEFT, &font_s, s, 0, C_GRAY, C_BLACK);
}

static void draw_pad_captions(void) {
    for (int i = 0; i < 3; i++) {
        text(GP_SYS_X(i) - 40, text_y(&font_s, GP_CAP_CY), 80, AL_CENTER, &font_s,
             pad_label[PAD_GAMES + i], 0, pad_off(PAD_GAMES + i) ? C_GRAY3 : C_GRAY, C_BLACK);
    }
}

static void draw_pad(void) {
    page = PAGE_DECK; /* first: draw_pad_btn draws only on this page */
    if (!comp_h) {
        compose(0, UI_H, draw_pad);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    text(20, text_y(&font_m, 22), 92, AL_LEFT, &font_m, "Game Pad", 0, C_WHITE, C_BLACK);
    rrect(UI_W - 16 - 36, 8, 36, 4, 32, C_GRAY, C_BLACK); /* pull the control center from here */
    draw_pad_status();
    for (int b = PAD_RIGHT; b < PAD_COUNT; b++) {
        draw_pad_btn(b);
    }
    draw_pad_captions();
    draw_dots(C_WHITE, C_BLACK);
    deck_status();
}

static bool in_circle(int x, int y, int cx, int cy, int r) {
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

/* The button under (x, y): a D-pad direction (GP_CENTRE on its core), A, B,
 * Games / Back / Start, or GP_NONE. A and B win where their edges meet the
 * D-pad's slop. */
static int pad_hit(int x, int y) {
    int dx = x - GD_X, dy = y - GD_Y;

    if (in_circle(x, y, GA_X, GA_Y, GA_R)) {
        return PAD_A;
    }
    if (in_circle(x, y, GB_X, GB_Y, GB_R)) {
        return PAD_B;
    }
    if (in_circle(x, y, GD_X, GD_Y, GD_R + GP_SLOP)) {
        if (in_circle(x, y, GD_X, GD_Y, GD_CORE / 2)) {
            return GP_CENTRE;
        }
        return abs(dy) >= abs(dx) ? (dy < 0 ? PAD_UP : PAD_DOWN) : (dx < 0 ? PAD_LEFT : PAD_RIGHT);
    }
    if (in_circle(x, y, GA_X, GA_Y, GA_R + GP_SLOP)) {
        return PAD_A;
    }
    if (in_circle(x, y, GB_X, GB_Y, GB_R + GP_SLOP)) {
        return PAD_B;
    }
    for (int i = 0; i < 3; i++) {
        /* The icon and its caption, and a little round them. */
        if (abs(x - GP_SYS_X(i)) <= 36 && y >= GP_SYS_Y - GP_SYS_R - 10 && y <= GP_CAP_CY + 12) {
            return PAD_GAMES + i;
        }
    }
    return GP_NONE;
}

static bool real_btn(int b) {
    return b >= 0 && b < PAD_COUNT;
}

/* The finger in slot is now on b: release what it left and press what it
 * reached, unless the other finger holds that too. */
static void pad_set(int slot, int b) {
    int old = pad_f[slot].btn, other = pad_f[!slot].btn;

    if (old == b) {
        return;
    }
    pad_f[slot].btn = b;
    if (real_btn(old) && other != old) {
        pad_down &= ~BIT(old);
        pad_key(old, false);
        draw_pad_btn(old);
    }
    if (real_btn(b) && other != b) {
        pad_down |= BIT(b);
        pad_key(b, true);
        draw_pad_btn(b);
    }
}

/* Let go of everything: leaving the page, the panel closing. */
static void pad_release_all(void) {
    for (int i = 0; i < 2; i++) {
        pad_set(i, GP_NONE);
        pad_f[i].id = GP_NO_ID;
    }
}

/* A finger on the game pad's page. True if it is a button's; false leaves it
 * to the page (turning, the pull). */
static bool pad_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    int slot = pad_f[0].id == id ? 0 : pad_f[1].id == id ? 1 : -1;

    if (phase == UI_DOWN) {
        int b = pad_hit(x, y);

        if (b == GP_NONE) {
            return false;
        }
        slot = pad_f[0].id == GP_NO_ID ? 0 : pad_f[1].id == GP_NO_ID ? 1 : -1;
        if (slot >= 0) {
            pad_f[slot].id = id;
            pad_set(slot, b);
        }
        return true; /* a third finger on a button: nothing */
    }
    if (slot < 0) {
        return false;
    }
    if (phase == UI_MOVE) {
        pad_set(slot, pad_hit(x, y)); /* rolls to the next, or lets go off the buttons */
    } else {
        pad_set(slot, GP_NONE);
        pad_f[slot].id = GP_NO_ID;
    }
    return true;
}

/* --- TV remote: after the game pad ---------------------------------------------- */

/*
 * Android TV's remote (remote.h): Power, Search and Menu at the top, the
 * game pad's D-pad with OK in its core, Back, Home and Play, then volume.
 * The same glass as the game pad. One finger: a button is held as long as
 * it is (a held arrow repeats on the TV), and a finger rolls from one
 * D-pad direction to the next. Elsewhere a finger turns the page or pulls
 * the control center.
 */
#define REMOTE_PAGE (deck_page_count + 2) /* after the game pad */
#define RM_CORE 36

struct rm_spot {
    int16_t x, y, r;
};

/* Upright and on its side. The D-pad's four and OK share its centre. */
#define RM_DPAD(x, y) {x, y, GD_R}, {x, y, GD_R}, {x, y, GD_R}, {x, y, GD_R}, {x, y, RM_CORE}
static const struct rm_spot rm_at[2][RM_COUNT] = {
    {RM_DPAD(160, 250), {52, 96, 22}, {124, 96, 22}, {196, 96, 22}, {80, 372, 24},
     {160, 372, 24}, {240, 372, 24}, {100, 426, 20}, {160, 426, 20}, {220, 426, 20},
     {268, 96, 22}},
    {RM_DPAD(130, 184), {272, 90, 22}, {330, 90, 22}, {388, 90, 22}, {300, 174, 24},
     {370, 174, 24}, {440, 174, 24}, {300, 240, 20}, {370, 240, 20}, {440, 240, 20},
     {446, 90, 22}},
};
#define RM_CAP_W(o) ((o) ? 58 : 72) /* a caption's width: the top row's spacing */
#undef RM_DPAD

static uint16_t rm_down; /* buttons held: drawn lit */
static uint8_t rm_id = GP_NO_ID;
static int8_t rm_btn = GP_NONE;

static bool remote_shown(void) {
    return panel && page == PAGE_DECK && deck_page == REMOTE_PAGE;
}

static void draw_rm_btn(int b) {
    if (!remote_shown() || b < 0 || b >= RM_COUNT) {
        return;
    }
    const struct rm_spot *s = &rm_at[UI_LANDSCAPE][b];

    if (b <= RM_OK) {
        const struct dpad d = {rm_down & 0x0F, RM_CORE, "OK", rm_down & BIT(RM_OK),
                               GD_R - text_w(&font_m, "OK", 0) / 2, text_y(&font_m, GD_R)};

        paint_rows(s->x - GD_R, s->y - GD_R, 2 * GD_R, 2 * GD_R, dpad_row, &d);
    } else {
        static const uint8_t glyphs[] = {G_POWER, G_SEARCH, G_MENU, G_CHEVRON, G_HOME,
                                         G_PLAY,  G_MINUS,  G_MUTE, G_PLUS,    G_KEYBOARD};

        draw_round(s->x, s->y, s->r, glyphs[b - RM_POWER], NULL, rm_down & BIT(b));
    }
}

/* Where the remote's keys go, in s; false if nowhere now. */
static bool remote_where(char *s, size_t n) {
    bool up = true;

    snprintf(s, n, "To the connected device");
#if NEXUS_DONGLE
    enum nexus_out o = usb_direct_out();

    if (o == OUT_BLE) {
        snprintf(s, n, "Bluetooth %d connected", ble_direct_profile() + 1);
    } else if (o == OUT_USB) {
        snprintf(s, n, "USB connected");
    } else {
        up = dongle_link_up();
        snprintf(s, n, up ? "Through the NEXUS dongle" : "NEXUS not connected");
    }
#endif
    return up;
}

/* Under the title: where the keys go. */
static void draw_remote_status(void) {
    char s[32];
    bool up = remote_where(s, sizeof(s));

    rrect(20, 42, 8, 8, 64, up ? C_GREEN : C_GRAY3, C_BLACK);
    text(34, text_y(&font_s, 46), 220, AL_LEFT, &font_s, s, 0, C_GRAY, C_BLACK);
}

static void draw_remote(void) {
    page = PAGE_DECK; /* first: draw_rm_btn draws only on this page */
    const struct rm_spot *s = rm_at[UI_LANDSCAPE];

    if (!comp_h) {
        compose(0, UI_H, draw_remote);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    text(20, text_y(&font_m, 22), 120, AL_LEFT, &font_m, "TV Remote", 0, C_WHITE, C_BLACK);
    rrect(UI_W - 16 - 36, 8, 36, 4, 32, C_GRAY, C_BLACK); /* pull the control center */
    draw_remote_status();
    draw_rm_btn(RM_OK);
    for (int b = RM_POWER; b < RM_COUNT; b++) {
        draw_rm_btn(b);
    }
    static const struct {
        uint8_t b;
        const char *s;
    } caps[] = {{RM_POWER, "Power"}, {RM_SEARCH, "Search"}, {RM_MENU, "Menu"},
                {RM_KEYBOARD, "Keyboard"}};
    int cw = RM_CAP_W(UI_LANDSCAPE);

    for (int i = 0; i < ARRAY_SIZE(caps); i++) {
        const struct rm_spot *c = &s[caps[i].b];

        text(c->x - cw / 2, text_y(&font_s, c->y + c->r + 14), cw, AL_CENTER, &font_s, caps[i].s,
             0, C_GRAY, C_BLACK);
    }
    draw_dots(C_WHITE, C_BLACK);
    deck_status();
}

/* The button under (x, y), or GP_NONE. */
static int rm_hit(int x, int y) {
    const struct rm_spot *s = rm_at[UI_LANDSCAPE];
    int dx = x - s[RM_UP].x, dy = y - s[RM_UP].y;

    if (in_circle(x, y, s[RM_UP].x, s[RM_UP].y, GD_R + GP_SLOP)) {
        if (in_circle(x, y, s[RM_UP].x, s[RM_UP].y, RM_CORE)) {
            return RM_OK;
        }
        return abs(dy) >= abs(dx) ? (dy < 0 ? RM_UP : RM_DOWN) : (dx < 0 ? RM_LEFT : RM_RIGHT);
    }
    for (int b = RM_POWER; b < RM_COUNT; b++) {
        if (in_circle(x, y, s[b].x, s[b].y, s[b].r + GP_SLOP)) {
            return b;
        }
    }
    return GP_NONE;
}

/* The finger is now on b: let go of what it left, press what it reached. */
static void rm_set(int b) {
    int old = rm_btn;

    if (old == b) {
        return;
    }
    rm_btn = b;
    if (old >= 0) {
        rm_down &= ~BIT(old);
        remote_key(old, false);
        draw_rm_btn(old <= RM_OK ? RM_OK : old);
    }
    if (b >= 0) {
        rm_down |= BIT(b);
        remote_key(b, true);
        draw_rm_btn(b <= RM_OK ? RM_OK : b);
    }
}

/* Let go: leaving the page, the panel closing. */
static void remote_release(void) {
    rm_set(GP_NONE);
    rm_id = GP_NO_ID;
}

static void draw_type(void); /* the remote's keyboard, below */
static void ty_status(void);

/* A finger on the remote's page. True if it is a button's; false leaves it
 * to the page (turning, the pull). */
static bool remote_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    if (phase == UI_DOWN) {
        int b = rm_hit(x, y);

        if (rm_id != GP_NO_ID) {
            return b != GP_NONE; /* a second finger on a button: nothing */
        }
        if (b == GP_NONE) {
            return false;
        }
        if (b == RM_KEYBOARD) { /* not a key: the keyboard's page */
            draw_type();
            return true;
        }
        rm_id = id;
        rm_set(b);
        return true;
    }
    if (id != rm_id) {
        return false;
    }
    if (phase == UI_MOVE) {
        rm_set(rm_hit(x, y)); /* rolls to the next, or lets go off the buttons */
    } else {
        remote_release();
    }
    return true;
}

#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
/* --- Output: where the touchpad's input goes ------------------------------------ */

/*
 * The Output tile opens it: the dongle, USB, and five Bluetooth profiles
 * (ble_direct.c), each with its state. Tap one to use it; hold a Bluetooth
 * row to forget its computer. Settings' look: rows in rounded groups.
 */
#define OUT_ROW_H 46
#define OUT_ROWS (2 + BLE_DIRECT_PROFILES)

static const struct {
    struct box a, b; /* Dongle and USB; the Bluetooth profiles */
    int16_t label_cy, hint_cy, hint2_cy;
} out_geo[2] = {
    {{12, 52, 296, 2 * OUT_ROW_H}, {12, 178, 296, 5 * OUT_ROW_H}, 164, 428, 0},
    {{12, 64, 224, 2 * OUT_ROW_H}, {244, 64, 224, 5 * OUT_ROW_H}, 54, 178, 198},
};

static struct box out_row(int i) {
    const struct box *g = i < 2 ? &out_geo[UI_LANDSCAPE].a : &out_geo[UI_LANDSCAPE].b;

    return (struct box){g->x, g->y + (i < 2 ? i : i - 2) * OUT_ROW_H, g->w, OUT_ROW_H};
}

/* A blue check mark, 16 px, on a tile. */
static uint16_t check_px(int px, int py, const void *p) {
    return mix(C_BLUE, C_TILE,
               MAX(seg_ink(px, py, 32, 136, 96, 200, 40), seg_ink(px, py, 96, 200, 224, 56, 40)));
}

/* Row i: its badge (blue while it carries the input), name, state, and a
 * check mark on the chosen one. */
static void draw_out_row(int i) {
    struct box r = out_row(i);
    enum nexus_out want = usb_direct_choice(), now = usb_direct_out();
    char num[4], name[8], st[20];
    const char *badge_s = num, *sub = st;
    bool lit, chosen;
    uint16_t sc = C_GRAY;

    if (i == 0) {
        strcpy(name, "Dongle");
        badge_s = "N";
        chosen = want == OUT_DONGLE;
        lit = now == OUT_DONGLE && dongle_link_up();
        sub = dongle_link_up()    ? "Connected"
              : dongle_unpaired() ? "Ready to pair"
                                  : "Not connected";
    } else if (i == 1) {
        strcpy(name, "USB");
        badge_s = "USB";
        chosen = want == OUT_USB;
        lit = now == OUT_USB;
        sub = lit ? "In use" : usb_direct_plugged() ? "Plugged in" : "Not plugged in";
    } else {
        int prof = i - 2;

        snprintf(num, sizeof(num), "%d", prof + 1);
        snprintf(name, sizeof(name), "BT %d", prof + 1);
        chosen = want == OUT_BLE && ble_direct_profile() == prof;
        lit = chosen && now == OUT_BLE;
        if (!chosen) {
            sub = ble_direct_paired(prof) ? "Paired" : "Empty";
        } else {
            switch (ble_direct_state()) {
            case BLE_DIRECT_CONNECTED:
                sub = "Connected";
                sc = C_GREEN;
                break;
            case BLE_DIRECT_PAIRING:
                sub = "Ready to pair";
                break;
            case BLE_DIRECT_FAILED:
                snprintf(st, sizeof(st), "Failed (%d)", ble_direct_error());
                break;
            case BLE_DIRECT_CLOSED: /* its pairing window shut: a tap opens it */
                sub = "Tap to pair";
                break;
            default:
                sub = "Not connected";
                break;
            }
        }
    }
    int right = r.x + r.w - 12 - (chosen ? 24 : 0);

    fill(r.x + 12, r.y + 1, r.w - 24, r.h - 2, C_TILE);
    badge(r.x + 10, r.y + 8, 30, lit ? C_BLUE : C_FILL, &font_s, badge_s);
    text(r.x + 48, text_y(&font_m, r.y + r.h / 2), 60, AL_LEFT, &font_m, name, 0, C_WHITE, C_TILE);
    text(r.x + 110, text_y(&font_s, r.y + r.h / 2), right - (r.x + 110), AL_RIGHT, &font_s, sub, 0,
         sc, C_TILE);
    if (chosen) {
        paint(r.x + r.w - 30, r.y + 15, 16, 16, check_px, NULL);
    }
}

static void draw_out_rows(void) {
    for (int i = 0; i < OUT_ROWS; i++) {
        draw_out_row(i);
    }
}

static void draw_output(void) {
    const struct box *a = &out_geo[UI_LANDSCAPE].a, *b = &out_geo[UI_LANDSCAPE].b;
    int tw = text_w(&font_m, "Output", 0);

    page = PAGE_OUTPUT;
    if (!comp_h) {
        compose(0, UI_H, draw_output);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    text(12, text_y(&font_m, 22), 70, AL_LEFT, &font_m, "< Back", 0, C_BLUE, C_BLACK);
    text((UI_W - tw) / 2, text_y(&font_m, 22), tw, AL_LEFT, &font_m, "Output", 0, C_WHITE,
         C_BLACK);
    rrect(a->x, a->y, a->w, a->h, SP_R16, C_TILE, C_BLACK);
    rrect(b->x, b->y, b->w, b->h, SP_R16, C_TILE, C_BLACK);
    divider(a, a->y + OUT_ROW_H);
    for (int r = 1; r < BLE_DIRECT_PROFILES; r++) {
        divider(b, b->y + r * OUT_ROW_H);
    }
    text(b->x + 14, text_y(&font_s, out_geo[UI_LANDSCAPE].label_cy), 120, AL_LEFT, &font_s,
         "BLUETOOTH", 0, C_GRAY, C_BLACK);
    if (out_geo[UI_LANDSCAPE].hint2_cy) { /* on its side: two lines under Dongle and USB */
        text(a->x, text_y(&font_s, out_geo[UI_LANDSCAPE].hint_cy), a->w, AL_CENTER, &font_s,
             "Tap one to use it.", 0, C_GRAY3, C_BLACK);
        text(a->x, text_y(&font_s, out_geo[UI_LANDSCAPE].hint2_cy), a->w, AL_CENTER, &font_s,
             "Hold a BT row to forget it.", 0, C_GRAY3, C_BLACK);
    } else {
        text(0, text_y(&font_s, out_geo[UI_LANDSCAPE].hint_cy), UI_W, AL_CENTER, &font_s,
             "Tap one to use it. Hold a BT row to forget it.", 0, C_GRAY3, C_BLACK);
    }
    draw_out_rows();
}
#endif

/* --- jog dial: the page before the game pad ------------------------------------ */

/*
 * A holographic HUD on a blueprint grid, in each mode's own colours: an
 * outer band of 72 ticks (amber, or the mode's accent, at the quarters), a
 * ring of 24 segments that light up under the finger and trail behind it,
 * accent arcs, three spokes with arrowheads, an inner tick band and a hot
 * core. One finger turns it. Scroll (a flick keeps it gliding), Tabs and
 * Volume (one click per detent), Zoom (Ctrl + wheel, as a pinch). Tap the
 * core, or a mode's name, to change. Clockwise is down, next, louder and in.
 *
 * Light is added, not painted, in 8-bit colour, then dithered (pack), so the
 * glows are smooth. Turning redraws only the segments whose light changed
 * and the angle readout. Angles: dial.h. tools/render_screens.py draws the
 * same, with the same integer maths.
 */
#define DIAL_PAGE deck_page_count
#define DL_X (L->dl_x)
#define DL_Y (L->dl_y)
#define HB 150     /* half the HUD's painted square */
#define DL_R 145   /* the outer ticks: a finger inside turns it */
#define DL_IN 44   /* the core: a tap there changes mode */
#define DL_SEG_Y 404 /* upright: the modes along the bottom */
#define DL_SEG_H 32
#define DL_LIST_Y 140 /* on its side: down the left, one a DL_LIST_H */
#define DL_LIST_H 36
#define DL_SLOP 10
#define DL_GLIDE_MIN 400 /* 1024ths of a turn a second: slower lifts don't glide */
#define DL_GLIDE_MS 10
#define NSEG 24

enum { DM_SCROLL, DM_TABS, DM_VOLUME, DM_ZOOM, DM_COUNT };

static const struct {
    const char *name;
    uint8_t step; /* 1024ths of a turn per click (per notch when scrolling) */
    /* the mode's colour, its light tone, the accent, the background's top */
    struct rgb main, ice, accent, bg;
} dial_modes[DM_COUNT] = {
    {"SCROLL", 43, {40, 200, 255}, {190, 245, 255}, {255, 170, 40}, {8, 20, 34}},
    {"TABS", 85, {150, 120, 255}, {225, 215, 255}, {60, 215, 255}, {16, 12, 34}},
    {"VOL", 43, {60, 240, 160}, {200, 255, 225}, {255, 205, 70}, {6, 24, 22}},
    {"ZOOM", 57, {255, 170, 40}, {255, 235, 190}, {40, 200, 255}, {26, 16, 6}},
};

static const struct rgb HUD_BG_BOT = {2, 6, 12}, HUD_WHITE = {255, 255, 255};

static uint8_t dial_mode;
static int dial_knob16;    /* the knob's angle, 1/16 of a 1024th */
static int8_t dial_dir = 1; /* the last turn: 1 clockwise, -1 back */
static int8_t lit_drawn;   /* the lit segment as drawn */
static int8_t dir_drawn;
static int deg_drawn = -1; /* the readout as drawn */

/* The finger turning the dial, or tapping its core. */
static struct {
    uint8_t id;
    bool ring, core;
    int prev;        /* its last angle */
    int acc;         /* turn not yet a click: 1/16 for Scroll, else 1024ths */
    int16_t x0, y0, x, y;
    uint32_t t;      /* its last move */
    int vel;         /* 1024ths of a turn a second, smoothed */
} df = {GP_NO_ID};

static int glide_vel;

static struct k_work_q ui_q; /* defined with the status events below */

/* c with col added at a / 256: light, not paint. */
static struct rgb lite(struct rgb c, struct rgb col, int a) {
    if (a <= 0) {
        return c;
    }
    c.r = MIN(255, c.r + col.r * a / 256);
    c.g = MIN(255, c.g + col.g * a / 256);
    c.b = MIN(255, c.b + col.b * a / 256);
    return c;
}

static int ramp(int v) {
    return CLAMP(v, 0, 256);
}

/* Coverage 0-256 of the ring lo..hi px, at d16 / 16 px, anti-aliased. */
static int ring_band(int d16, int lo, int hi) {
    return ramp((d16 - lo * 16 + 8) * 16) * ramp((hi * 16 + 8 - d16) * 16) / 256;
}

static int ring_line(int d16, int rad, int w16) {
    return ramp((w16 + 8 - abs(d16 - rad * 16)) * 16);
}

/* 1/16 px along the arc at d16 for u 1024ths of a turn, over n (2 pi / 1024). */
static int arc16(int u, int d16, int n) {
    return u * d16 / 64 * 6283 / (16000 * n);
}

/* The background's row y: navy-ish, darker below, and its faint 20 px grid's
 * colour. */
static struct rgb hud_row_bg(int y, struct rgb *grid) {
    const struct rgb top = dial_modes[dial_mode].bg;
    int t = y * 256 / UI_H;
    struct rgb c = {top.r + (HUD_BG_BOT.r - top.r) * t / 256,
                    top.g + (HUD_BG_BOT.g - top.g) * t / 256,
                    top.b + (HUD_BG_BOT.b - top.b) * t / 256};

    *grid = lite(c, (struct rgb){top.r * 2, top.g * 2, top.b * 2}, 70);
    return y % 20 ? c : *grid;
}

/* That row from x0, w px, into out. */
static void hud_bg_row(int y, int x0, int w, uint16_t *out, struct rgb bg, struct rgb grid) {
    uint16_t c[4];

    for (int i = 0; i < 4; i++) {
        c[i] = be(pack(&bg, i, y));
    }
    for (int i = 0; i < w; i++) {
        out[i] = c[(x0 + i) & 3];
    }
    for (int x = (x0 + 19) / 20 * 20; x < x0 + w; x += 20) {
        out[x - x0] = be(pack(&grid, x, y));
    }
}

/* The light of segment s, 0-256: the lit one, three fading behind it. */
static int seg_level(int s, int lit, int dir) {
    static const uint16_t trail[] = {256, 170, 105, 60};
    int behind = ((lit - s) * dir % NSEG + NSEG) % NSEG;

    return behind < 4 ? trail[behind] : 34;
}

struct hud_look {
    int ox, oy; /* this box within the HUD's square */
    int lit, dir;
    bool mirror; /* the whole square: the right half reuses the left's light */
};

/*
 * Everything but the segments is mirror-symmetric (left to right), so a
 * whole-square paint works the light out for the left half only and reuses it
 * for the right: paint() goes row by row, left to right, so each row's left
 * half is ready before its right. ~40% less work for the page.
 */
static struct {
    uint8_t r, g, b;
} hud_row[HB];

/* The spokes at 60, 180 and 300 degrees: their (sin, -cos), times 4096. */
static const int16_t spoke[3][2] = {{3547, -2048}, {0, 4096}, {-3547, -2048}};

/*
 * The light that depends only on the distance from the centre (the thin
 * rings, the segments' glow, the core), by 1/8 px: worked out once per mode
 * and looked up per pixel, instead of nine sums a pixel.
 */
static struct {
    uint8_t r, g, b;
} hud_rad[150 * 8 + 1];
static int8_t hud_rad_mode = -1;

static void hud_rad_build(void) {
    const struct rgb tint = dial_modes[dial_mode].main, ice = dial_modes[dial_mode].ice;

    for (int i = 0; i < (int)ARRAY_SIZE(hud_rad); i++) {
        int d = i * 2 + 1; /* the middle of its 1/8 px, in 1/16 */
        struct rgb c = {0, 0, 0};

        c = lite(c, tint, ring_line(d, 126, 8) * 120 / 256);
        c = lite(c, tint, ramp(256 - abs(d - 112 * 16) * 256 / (14 * 16)) * 18 / 256);
        c = lite(c, tint, ring_line(d, 90, 8) * 150 / 256);
        c = lite(c, tint, ring_line(d, 58, 8) * 160 / 256);
        c = lite(c, tint, ring_line(d, 46, 6) * 110 / 256);
        if (d < 44 * 16) { /* the core */
            c = lite(c, tint, ramp(256 - d * 256 / (44 * 16)) * 200 / 256);
            c = lite(c, ice, ramp(256 - d * 256 / (24 * 16)));
            c = lite(c, HUD_WHITE, ramp(256 - d * 256 / (12 * 16)));
        }
        hud_rad[i].r = c.r;
        hud_rad[i].g = c.g;
        hud_rad[i].b = c.b;
    }
    hud_rad_mode = dial_mode;
}

/* The light of everything but the segments at (dx, dy) (1/16 px from the
 * centre), d16 out: the radial part looked up, the ticks, arcs and spokes
 * added. */
static struct rgb hud_light(int dx, int dy, int d) {
    const struct rgb tint = dial_modes[dial_mode].main, ice = dial_modes[dial_mode].ice;
    const struct rgb accent = dial_modes[dial_mode].accent;
    struct rgb c = {hud_rad[d >> 1].r, hud_rad[d >> 1].g, hud_rad[d >> 1].b};
    bool outer = d >= 127 * 16 && d <= 146 * 16, arcs = d >= 95 * 16 && d <= 100 * 16;
    bool inner = d >= 63 * 16 && d <= 71 * 16;
    int a = outer || arcs || inner ? dial_angle(dx, dy) : 0;

    /* the outer ticks, on the 72 marks, every sixth long, the accent at the
     * quarters */
    if (outer) {
        int t = (a * 72 + 512) / 1024, b = ring_band(d, t % 6 ? 136 : 129, 144);

        if (b) {
            int e = arc16(abs(a * 72 - t * 1024), d, 72); /* to the tick's line */
            int ink = CLAMP(20 - e + 8, 0, 16) * 16;
            bool quarter = t % 18 == 0;

            c = lite(c, quarter ? accent : tint, ink * (quarter ? 230 : 150) / 256 * b / 256);
        }
    }
    /* accent arcs, 80 degrees, centred on the diagonals */
    if (arcs) {
        int b = ring_band(d, 96, 99), off = 456 - abs(a * 4 % 1024 - 512);

        if (b && off > 0) {
            c = lite(c, accent, b * 210 / 256 * CLAMP(arc16(off / 4, d, 1) + 8, 0, 16) / 16);
        }
    }
    /* three spokes and their arrowheads */
    if (d >= 40 * 16 && d <= 90 * 16) {
        for (int k = 0; k < 3; k++) {
            int along = dx * spoke[k][0] + dy * spoke[k][1];
            int off = abs(dx * spoke[k][1] - dy * spoke[k][0]) / 4096; /* 1/16 px */
            int u = 86 * 16 - d;

            if (along <= 0 || (off >= 18 && (u < 0 || u > 12 * 16))) {
                continue;
            }
            c = lite(c, tint, CLAMP(10 - off + 8, 0, 16) * 9);
            if (u >= 0 && u <= 12 * 16) {
                c = lite(c, ice, CLAMP(u * 8 / 12 - off + 8, 0, 16) * 12);
            }
        }
    }
    /* the inner ticks */
    if (inner) {
        int b = ring_band(d, 64, 70), t = (a * 48 + 512) / 1024;

        if (b) {
            int e = arc16(abs(a * 48 - t * 1024), d, 48);

            c = lite(c, tint, CLAMP(14 - e + 8, 0, 16) * 16 * b / 256 * 140 / 256);
        }
    }
    return c;
}

/* floor(sqrt(dx^2 + dy^2)) at HUD pixel (px, py). paint() goes left to right,
 * so the last pixel's distance is a close guess: one Newton step and a
 * correction instead of a whole square root. */
static int hud_dist(int px, int py, int dx, int dy) {
    static int lx = -2, ly = -1, ld;
    int d2 = dx * dx + dy * dy, d;

    if (py == ly && px == lx + 1 && ld > 0) {
        d = ld + (d2 - ld * ld) / (2 * ld + 1);
        while (d > 0 && d * d > d2) {
            d--;
        }
        while ((d + 1) * (d + 1) <= d2) {
            d++;
        }
    } else {
        d = isqrt(d2);
    }
    lx = px;
    ly = py;
    ld = d;
    return d;
}

static void hud_row_px(int py, int w, uint16_t *out, const void *p) {
    const struct hud_look *l = p;
    const struct rgb tint = dial_modes[dial_mode].main, ice = dial_modes[dial_mode].ice;

    py += l->oy;
    int y = DL_Y - HB + py, dy = py * 16 + 8 - HB * 16;
    struct rgb grid, bg = hud_row_bg(y, &grid);

    hud_bg_row(y, DL_X - HB + l->ox, w, out, bg, grid);
    for (int i = 0; i < w; i++) {
        int px = l->ox + i, x = DL_X - HB + px, dx = px * 16 + 8 - HB * 16;

        if (dx * dx + dy * dy >= (150 * 16 + 1) * (150 * 16 + 1)) {
            continue; /* the corners: the background alone */
        }
        int d = hud_dist(px, py, dx, dy);
        struct rgb c = x % 20 ? bg : grid, lt;

        if (l->mirror && px >= HB) {
            lt = (struct rgb){hud_row[2 * HB - 1 - px].r, hud_row[2 * HB - 1 - px].g,
                              hud_row[2 * HB - 1 - px].b};
        } else {
            lt = hud_light(dx, dy, d);
            if (l->mirror) {
                hud_row[px].r = lt.r;
                hud_row[px].g = lt.g;
                hud_row[px].b = lt.b;
            }
        }
        /* the 24 segments: the knob's lit, with its trail */
        int b = d > 103 * 16 && d < 121 * 16 ? ring_band(d, 104, 120) : 0;

        if (b) {
            int a = dial_angle(dx, dy), s = a * NSEG / 1024, f = a * NSEG % 1024;
            int gap = CLAMP(arc16(MIN(f, 1024 - f), d, NSEG) - 32 + 8, 0, 16) * 16;
            int lv = seg_level(s, l->lit, l->dir), k = b * gap / 256 * lv / 256;

            lt = lite(lt, tint, k);
            if (lv == 256) {
                lt = lite(lt, ice, k * 2 / 3);
            }
        }
        c.r = MIN(255, c.r + lt.r);
        c.g = MIN(255, c.g + lt.g);
        c.b = MIN(255, c.b + lt.b);
        out[i] = be(pack(&c, x, y));
    }
}

static bool dial_shown(void) {
    return panel && page == PAGE_DECK && deck_page == DIAL_PAGE;
}

/* A box of the HUD's square: x, y, w, h within it. */
static void hud_box(int x, int y, int w, int h) {
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    w = MIN(w, 2 * HB - x);
    h = MIN(h, 2 * HB - y);

    const struct hud_look l = {x, y, lit_drawn, dir_drawn, x == 0 && w == 2 * HB};

    if (hud_rad_mode != dial_mode) {
        hud_rad_build();
    }
    if (w > 0 && h > 0) {
        paint_rows(DL_X - HB + x, DL_Y - HB + y, w, h, hud_row_px, &l);
    }
}

/* Text, a bar or a dot straight over the grid. */
struct hud_ink {
    const struct aa_font *f;
    const char *s;
    int track, x0, x, y, w, h, r16;
    struct rgb col;
};

static void hud_ink_row(int y, int w, uint16_t *out, const void *p) {
    static const uint16_t same[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    static uint16_t ink[UI_PORTRAIT_H];
    const struct hud_ink *t = p;
    struct rgb grid, bg = hud_row_bg(t->y + y, &grid);

    hud_bg_row(t->y + y, t->x, w, out, bg, grid);
    if (t->s) { /* "" (hud_fill): the grid alone */
        if (!*t->s) {
            return;
        }
        memset(ink, 0, w * sizeof(ink[0]));
        glyphs_row(t->f, t->s, t->track, t->x0, y, w, same, ink);
    }
    for (int i = 0; i < w; i++) {
        int k = t->s ? ink[i] : t->r16 ? rr_cover(i, y, t->w, t->h, t->r16) * 15 / 16 : 15;

        if (k) {
            struct rgb c = (t->x + i) % 20 ? bg : grid;

            k += k >> 3;
            c.r += (t->col.r - c.r) * k / 16;
            c.g += (t->col.g - c.g) * k / 16;
            c.b += (t->col.b - c.b) * k / 16;
            out[i] = be(pack(&c, t->x + i, t->y + y));
        }
    }
}

static void hud_text(int x, int cy, int w, enum align al, const struct aa_font *f, const char *s,
                     int track, struct rgb col) {
    int y = text_y(f, cy);

    if (off_band(y, f->height)) {
        return;
    }
    int tw = text_w(f, s, track);
    const struct hud_ink t = {f, s, track, al == AL_LEFT ? 0 : al == AL_CENTER ? (w - tw) / 2
                                                                                : w - tw,
                              x, y, w, f->height, 0, col};

    paint_rows(x, y, w, f->height, hud_ink_row, &t);
}

static void hud_rect(int x, int y, int w, int h, int r16, struct rgb col) {
    const struct hud_ink t = {NULL, NULL, 0, 0, x, y, w, h, r16, col};

    paint_rows(x, y, w, h, hud_ink_row, &t);
}

/* The grid alone, over a box of the screen. */
static void hud_fill(int x, int y, int w, int h) {
    const struct hud_ink t = {NULL, "", 0, 0, x, y, w, h, 0, {0, 0, 0}};

    paint_rows(x, y, w, h, hud_ink_row, &t);
}

/* The low-battery warning, where the other pages show it, over the grid. */
static void dial_status(void) {
    char s[sizeof(home.pill_buf)];

    if (pill_now(MODE_IDLE, s, sizeof(s))) {
        deck_status();
    } else {
        hud_fill(PILL_X, PILL_Y, PILL_W, PILL_H);
    }
}

static struct rgb dim(struct rgb c, int num, int den) {
    return (struct rgb){c.r * num / den, c.g * num / den, c.b * num / den};
}

/* The amber (accent) angle readout, top right. */
static void draw_dial_deg(void) {
    char s[12];

    deg_drawn = ((dial_knob16 >> 4) & (DIAL_TURN - 1)) * 360 / DIAL_TURN;
    snprintf(s, sizeof(s), "%03d DEG", deg_drawn);
    if (UI_LANDSCAPE) {
        hud_text(16, 88, 140, AL_LEFT, &font_s, s, 2, dial_modes[dial_mode].accent);
    } else {
        hud_text(222, 44, 82, AL_RIGHT, &font_s, s, 2, dial_modes[dial_mode].accent);
    }
}

/* The segments whose light changed since they were drawn, and the readout. */
static void dial_knob_update(void) {
    int lit = ((dial_knob16 >> 4) & (DIAL_TURN - 1)) * NSEG / DIAL_TURN;
    int deg = ((dial_knob16 >> 4) & (DIAL_TURN - 1)) * 360 / DIAL_TURN;

    if (!dial_shown()) {
        return;
    }
    if (lit != lit_drawn || dial_dir != dir_drawn) {
        int old_lit = lit_drawn, old_dir = dir_drawn;

        lit_drawn = lit;
        dir_drawn = dial_dir;
        for (int s = 0; s < NSEG; s++) {
            if (seg_level(s, old_lit, old_dir) != seg_level(s, lit, dial_dir)) {
                int x16, y16;

                /* its middle, then the 40 px box round it */
                dial_point(s * DIAL_TURN / NSEG + DIAL_TURN / NSEG / 2, 112 * 16, HB * 16,
                           HB * 16, &x16, &y16);
                hud_box(x16 / 16 - 20, y16 / 16 - 20, 40, 40);
            }
        }
    }
    if (abs(deg - deg_drawn) >= 2) {
        draw_dial_deg();
    }
}

static void draw_dial(void) {
    const struct rgb tint = dial_modes[dial_mode].main, accent = dial_modes[dial_mode].accent;
    const struct rgb ice = dial_modes[dial_mode].ice;
    char mode[16];
    int sw = (UI_W - 32) / DM_COUNT;
    int n = ALL_PAGES, x0 = L->dl_dots_cx - (n - 1) * 7 - 4;

    lit_drawn = ((dial_knob16 >> 4) & (DIAL_TURN - 1)) * NSEG / DIAL_TURN;
    dir_drawn = dial_dir;
    if (!comp_h) {
        compose(0, UI_H, draw_dial);
        return;
    }
    hud_fill(0, 0, UI_W, UI_H);

    hud_text(16, 22, 150, AL_LEFT, &font_m, "JOG DIAL", 3, ice);
    snprintf(mode, sizeof(mode), "MODE: %s", dial_modes[dial_mode].name);
    hud_text(16, 44, 200, AL_LEFT, &font_s, mode, 2, tint);
    hud_text(16, 62, 220, AL_LEFT, &font_s, "TAP CORE TO SWITCH", 1, dim(tint, 1, 2));
    hud_rect(UI_W - 16 - 36, 8, 36, 4, 32, (struct rgb){136, 136, 142});
    draw_dial_deg();
    for (int i = 0; i < DM_COUNT; i++) {
        bool on = i == dial_mode;

        if (UI_LANDSCAPE) {
            int cy = DL_LIST_Y + i * DL_LIST_H;

            hud_text(16, cy, 136, AL_LEFT, &font_s, dial_modes[i].name, 2,
                     on ? ice : dim(tint, 2, 5));
            hud_rect(16, cy + 12, 60, 2, 0, on ? accent : dim(tint, 1, 5));
        } else {
            hud_text(16 + i * sw, 418, sw, AL_CENTER, &font_s, dial_modes[i].name, 2,
                     on ? ice : dim(tint, 2, 5));
            hud_rect(16 + i * sw + 16, 432, sw - 32, 2, 0, on ? accent : dim(tint, 1, 5));
        }
    }
    for (int i = 0; i < n; i++) {
        hud_rect(x0 + i * 14, L->dl_dots_y - 4, 8, 8, 64,
                 i == DIAL_PAGE + 1 ? HUD_WHITE : (struct rgb){50, 80, 100});
    }
    hud_box(0, 0, 2 * HB, 2 * HB);
    dial_status(); /* after the HUD: on its side the pill is over the HUD's square */
}

static void dial_set_mode(int m) {
    if (m == dial_mode) {
        return;
    }
    dial_mode = m;
    df.acc = 0;
    if (df.ring) {
        trackpad_dial_ctrl(m == DM_ZOOM); /* a finger still on the ring */
    }
    if (dial_shown()) {
        draw_dial(); /* every colour changes */
    }
}

/* d 1024ths of a turn (d16: in 1/16 of those), clockwise positive. */
static void dial_turn16(int d16) {
    const int step = dial_modes[dial_mode].step;

    dial_knob16 += d16;
    if (d16) {
        dial_dir = d16 > 0 ? 1 : -1; /* the trail follows the turn */
    }
    if (dial_mode == DM_SCROLL) {
        /* 1/16 notch per step/16: clockwise scrolls down */
        int n;

        df.acc += d16;
        n = df.acc / step;
        df.acc -= n * step;
        if (n) {
            trackpad_dial_wheel(CLAMP(-n, INT16_MIN, INT16_MAX));
        }
    } else {
        df.acc += d16 / 16;
        while (df.acc >= step || df.acc <= -step) {
            bool cw = df.acc > 0;

            df.acc += cw ? -step : step;
            if (dial_mode == DM_TABS) {
                dial_key(cw ? DIAL_TAB_NEXT : DIAL_TAB_PREV);
            } else if (dial_mode == DM_VOLUME) {
                dial_key(cw ? DIAL_VOL_UP : DIAL_VOL_DOWN);
            } else {
                trackpad_dial_wheel(cw ? 16 : -16); /* Ctrl is held: a notch zooms */
            }
        }
    }
    dial_knob_update();
}

static void glide_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(glide_work, glide_fn);

/* A flick in Scroll keeps it turning, slowing down, as on the trackpad. */
static void glide_fn(struct k_work *work) {
    if (!dial_shown() || dial_mode != DM_SCROLL || abs(glide_vel) < DL_GLIDE_MIN / 4) {
        glide_vel = 0;
        return;
    }
    dial_turn16(glide_vel * 16 * DL_GLIDE_MS / 1000);
    glide_vel = glide_vel * 31 / 32;
    k_work_reschedule_for_queue(&ui_q, &glide_work, K_MSEC(DL_GLIDE_MS));
}

/* Let go of everything: leaving the page, the panel closing. */
static void dial_release(void) {
    glide_vel = 0;
    k_work_cancel_delayable(&glide_work);
    if (df.ring) {
        trackpad_dial_ctrl(false);
    }
    df.id = GP_NO_ID;
    df.ring = df.core = false;
}

/* A finger on the dial's page. True if it is the dial's; false leaves it to
 * the page (turning, the pull). */
static bool dial_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    int dx = x - DL_X, dy = y - DL_Y, r2 = dx * dx + dy * dy;
    uint32_t now = k_uptime_get_32();

    if (phase == UI_DOWN) {
        if (df.id != GP_NO_ID) {
            return r2 <= (DL_R + DL_SLOP) * (DL_R + DL_SLOP); /* one finger turns it */
        }
        if (UI_LANDSCAPE ? x < DL_X - HB && y >= DL_LIST_Y - DL_LIST_H / 2 &&
                               y < DL_LIST_Y + DM_COUNT * DL_LIST_H - DL_LIST_H / 2
                         : y >= DL_SEG_Y - 8 && y < DL_SEG_Y + DL_SEG_H + 8 && x >= 20 &&
                               x < UI_W - 20) {
            dial_set_mode(UI_LANDSCAPE ? (y - (DL_LIST_Y - DL_LIST_H / 2)) / DL_LIST_H
                                       : (x - 20) * DM_COUNT / (UI_W - 40));
            return true;
        }
        if (r2 > (DL_R + DL_SLOP) * (DL_R + DL_SLOP)) {
            return false;
        }
        glide_vel = 0; /* a touch stops a glide */
        df.id = id;
        df.x0 = df.x = x;
        df.y0 = df.y = y;
        df.core = r2 < DL_IN * DL_IN;
        df.ring = !df.core;
        df.prev = dial_angle(dx, dy);
        df.t = now;
        df.vel = 0;
        df.acc = 0;
        if (df.ring && dial_mode == DM_ZOOM) {
            trackpad_dial_ctrl(true);
        }
        return true;
    }
    if (id != df.id) {
        return false;
    }
    if (phase == UI_MOVE) {
        df.x = x;
        df.y = y;
        if (df.ring) {
            int a = dial_angle(dx, dy), d = dial_delta(df.prev, a), dt = now - df.t;

            df.prev = a;
            if (d) {
                dial_turn16(d * 16);
                if (dt > 0) {
                    df.vel = (df.vel * 3 + d * 1000 / dt) / 4;
                }
                df.t = now;
            }
        }
        return true;
    }
    /* UI_UP */
    if (df.ring) {
        trackpad_dial_ctrl(false); /* the end of a zoom, or nothing */
    }
    if (df.core && abs(df.x - df.x0) < TAP_PX && abs(df.y - df.y0) < TAP_PX) {
        dial_set_mode((dial_mode + 1) % DM_COUNT);
    } else if (df.ring && dial_mode == DM_SCROLL && now - df.t < 60 &&
               abs(df.vel) >= DL_GLIDE_MIN) {
        glide_vel = df.vel;
        k_work_reschedule_for_queue(&ui_q, &glide_work, K_MSEC(DL_GLIDE_MS));
    }
    df.id = GP_NO_ID;
    df.ring = df.core = false;
    return true;
}

static bool follow_app(void);

/* The shortcut page, but for the black round it. */
static void draw_keys(void) {
    if (comp_h) {
        fill(0, 0, UI_W, UI_H, C_BLACK);
    }
    if (pick_slot >= 0) {
        text(20, text_y(&font_m, 22), 200, AL_LEFT, &font_m, "Pick one", 0, C_WHITE, C_BLACK);
        if (pick_slot < deck_pages[pick_from].n && !pick_for_editor) {
            text(UI_W - 120, text_y(&font_m, 22), 100, AL_RIGHT, &font_m, "Remove", 0, C_RED,
                 C_BLACK);
        }
    } else {
        rrect(UI_W - 16 - 36, 8, 36, 4, 32, C_GRAY, C_BLACK); /* pull the control center */
        paint_rows(MB_X, MB_Y, MB_D, MB_D, music_btn_row, NULL);
        deck_status();
    }
    for (int i = 0; i < MIN(shown()->n, DECK_KEYS); i++) {
        draw_key(i, false);
    }
    draw_dots(C_WHITE, C_BLACK);
}

static void draw_deck(void) {
    static bool picking; /* as drawn */

    follow_app(); /* first, so the pad opens on the app's page */
    page = PAGE_DECK;
    if (deck_page == DIAL_PAGE) {
        draw_dial();
    } else if (deck_page == PAD_PAGE) {
        draw_pad();
    } else if (deck_page == REMOTE_PAGE) {
        draw_remote();
    } else if (deck_page == MUSIC_PAGE) {
        draw_music();
    } else if (deck_page == DASH_PAGE) {
        draw_dash();
    } else {
        int n = MIN(shown()->n, DECK_KEYS), x, y;

        if (keys_up >= 0 && picking == (pick_slot >= 0)) {
            /* From one page of keys to another: the black stays, and only
             * the keys and words change. */
            for (int i = n; i < keys_up; i++) {
                key_at(i, &x, &y);
                fill(x, y, DK_KEY, DK_KEY, C_BLACK);
            }
            draw_keys();
        } else {
            compose(0, UI_H, draw_keys);
        }
        keys_up = n;
        picking = pick_slot >= 0;
    }
}

/* --- status events -------------------------------------------------------- */

static void status_work_fn(struct k_work *work) {
    if (!dongle_link_up()) {
        /* It may come back on another computer, one that says nothing. */
        host_info_forget();
    }
    if (!ready) {
        return;
    }
    if (panel && page == PAGE_CC) {
        draw_status(C_BLACK);
        draw_tiles();
    } else if (panel && page == PAGE_DECK && deck_page == DIAL_PAGE) {
        dial_status(); /* over the grid */
    } else if (panel && page == PAGE_DECK) {
        deck_status();
        if (deck_page == PAD_PAGE) {
            draw_pad_status(); /* the dongle came or went */
            draw_pad_btn(PAD_GAMES); /* dims off the dongle */
            draw_pad_captions();
        } else if (deck_page == REMOTE_PAGE) {
            draw_remote_status();
        }
#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
    } else if (panel && page == PAGE_OUTPUT) {
        draw_out_rows();
#endif
    } else if (panel && page == PAGE_TYPE) {
        ty_status(); /* it says where the keys go */
    } else if (!panel) {
        draw_pill(shown_mode); /* the low-battery warning comes and goes */
    }
}

static K_WORK_DEFINE(status_work, status_work_fn);

/* The deepest is the music screen, painted from ui_work_fn: some 2.6 KB. */
K_THREAD_STACK_DEFINE(ui_stack, 4096);
static struct k_work_q ui_q;

static int ui_event(const zmk_event_t *eh) {
    k_work_submit_to_queue(&ui_q, &status_work);
    return ZMK_EV_EVENT_BUBBLE;
}

void ui_status_changed(void) {
    k_work_submit_to_queue(&ui_q, &status_work);
}

ZMK_LISTENER(nexus_touchpad_ui, ui_event);
#if NEXUS_DONGLE
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_split_peripheral_status_changed);
#else
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_endpoint_changed);
#endif
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_battery_state_changed);
#endif
#if NEXUS_HOST_BLE
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_ble_active_profile_changed);
#endif
#if IS_ENABLED(CONFIG_ZMK_USB)
ZMK_SUBSCRIPTION(nexus_touchpad_ui, zmk_usb_conn_state_changed);
#endif

/* --- backlight and sleep -------------------------------------------------- */

enum bl_state { BL_FULL, BL_DIM, BL_OFF };
static enum bl_state bl_state;

static void backlight(int percent) {
    pwm_set_pulse_dt(&bl, (uint64_t)bl.period * percent / 100);
}

static void deep_sleep(void) {
    LOG_INF("deep sleep: touch to wake");
    backlight(0);
    /* Touch chip back to holding INT down while touched (the trackpad runs
     * it pulsing once per report): a held level is a sure wake. */
    i2c_reg_write_byte_dt(&touch_bus, 0xA4, 0);
    /* Reset is the panel's own sleep state; holding it there costs least. */
    flush();
    gpio_pin_configure_dt(&lcd_reset, GPIO_OUTPUT_ACTIVE);
    /* The touch chip keeps scanning slowly and pulls INT on a touch: that
     * level wakes the nRF, which then boots from the start. */
    gpio_pin_interrupt_configure_dt(&touch_int, GPIO_INT_LEVEL_ACTIVE);
    sys_poweroff();
}

/* Back to what's underneath: the shortcut pad, or the trackpad. */
static void panel_close(void) {
    uint32_t t = k_uptime_get_32();

    pad_release_all();
    remote_release();
    dial_release();
    music_release();
    if (deck) {
        draw_deck();
        return;
    }
    panel = false;
    draw_home();
    flush();
    page_drawn(t);
}

static void idle_work_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(idle_work, idle_work_fn);

/* The next step of dimming, after t. */
static void idle_in(k_timeout_t t) {
    k_work_reschedule_for_queue(&ui_q, &idle_work, t);
}

static void idle_work_fn(struct k_work *work) {
    if (!ready) {
        return;
    }
    switch (bl_state) {
    case BL_FULL:
        if (panel && page != PAGE_DECK) {
            panel_close(); /* left open: back to the trackpad or shortcut pad */
        }
        bl_state = BL_DIM;
        backlight(MIN(CONFIG_NEXUS_TOUCHPAD_BL_DIM, level));
        idle_in(K_SECONDS(OFF_DELAY_S));
        break;
    case BL_DIM:
        bl_state = BL_OFF;
        backlight(0);
        panel_sleep(true);
        if (CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S) {
            idle_in(K_SECONDS(CONFIG_NEXUS_TOUCHPAD_SLEEP_AFTER_S - dim_s - OFF_DELAY_S));
        }
        break;
    case BL_OFF:
#if IS_ENABLED(CONFIG_ZMK_USB) || defined(CONFIG_NEXUS_TOUCHPAD_USB_DIRECT)
        if (plugged()) {
            /* Plugged in: stay awake, look again later. */
            idle_in(K_SECONDS(60));
            break;
        }
#endif
        deep_sleep();
        break;
    }
}

static void wake(void) {
    if (bl_state != BL_FULL) {
        if (bl_state == BL_OFF) {
            panel_sleep(false);
        }
        bl_state = BL_FULL;
        backlight(level);
    }
}

static void orient_changed(void); /* the hooks, below */

/* Brightness, kept across restarts (deep sleep is one). */
#if IS_ENABLED(CONFIG_SETTINGS)
static int ui_settings_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    uint8_t v;
    uint16_t d;
    struct nexus_prefs p;
    bool old = false;

    if (settings_name_steq(name, "level", NULL) && len == sizeof(v) &&
        read_cb(cb_arg, &v, sizeof(v)) == sizeof(v) && v >= LEVEL_MIN && v <= 100) {
        level = v;
        if (ready && bl_state == BL_FULL) {
            backlight(level);
        }
    } else if ((settings_name_steq(name, "prefs2", NULL) ||
                (old = settings_name_steq(name, "prefs", NULL))) && len == sizeof(p) &&
               read_cb(cb_arg, &p, sizeof(p)) == sizeof(p) && p.speed >= PREF_SPEED_MIN &&
               p.speed <= PREF_SPEED_MAX && p.scroll_px >= PREF_SCROLL_MIN &&
               p.scroll_px <= PREF_SCROLL_MAX) {
        /* "prefs" is from before scrolling started as a mouse wheel's: all
         * but its direction still counts, until "prefs2" is saved. They
         * load in any order. */
        static bool have2;

        if (!old) {
            nexus_prefs = p;
            have2 = true;
        } else if (!have2) {
            p.natural = nexus_prefs.natural;
            nexus_prefs = p;
        }
    } else if (settings_name_steq(name, "left", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        nexus_left_handed = v != 0;
    } else if (settings_name_steq(name, "palm", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        nexus_palm_guard = v != 0;
    } else if (settings_name_steq(name, "theme", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        dash_theme = v % DASH_THEMES;
    } else if (settings_name_steq(name, "wave", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        mw_load(v);
    } else if (settings_name_steq(name, "smooth", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        nexus_smooth_motion = v != 0;
    } else if (settings_name_steq(name, "btprof", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        ble_direct_set_profile(v); /* the Output screen's Bluetooth profile */
    } else if (settings_name_steq(name, "output", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v)) {
        /* The Output screen's choice: Dongle, USB or Bluetooth. */
        usb_direct_choose(v < OUT_COUNT && (v != OUT_BLE || NEXUS_BLE_DIRECT)
                              ? v
                              : OUT_DONGLE);
    } else if (settings_name_steq(name, "orient", NULL) && len == sizeof(v) &&
               read_cb(cb_arg, &v, sizeof(v)) == sizeof(v) && v < ORIENT_COUNT) {
        nexus_orient = v; /* the touch turns at once; the screen on the UI queue */
        orient_changed();
    } else if (settings_name_steq(name, "dim", NULL) && len == sizeof(d) &&
               read_cb(cb_arg, &d, sizeof(d)) == sizeof(d)) {
        for (int i = 0; i < ARRAY_SIZE(dim_choices); i++) {
            if (dim_choices[i] == d) {
                dim_s = d;
            }
        }
    }
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(nexus_ui, "nexus_ui", NULL, ui_settings_set, NULL, NULL);
#endif

/* --- hooks from the trackpad -------------------------------------------- */

/* What the trackpad asked for, done by ui_work on the UI queue. */
enum { DO_WAKE, DO_MODE, DO_STRIP, DO_PANEL, DO_DECK, DO_ORIENT, DO_EDIT, DO_LINK, DO_HOST };
static atomic_t todo;
static volatile uint8_t want_mode;
static volatile bool want_strip;

struct touch_msg {
    uint8_t id, phase;
    int16_t x, y;
    bool dim; /* the screen was dimmed when it came */
};
static bool dim_touch; /* the last finger down came on a dimmed screen */

K_MSGQ_DEFINE(touch_q, sizeof(struct touch_msg), 32, 2);

static void ui_work_fn(struct k_work *work);
static K_WORK_DEFINE(ui_work, ui_work_fn);

static void ask(int what) {
    atomic_set_bit(&todo, what);
    k_work_submit_to_queue(&ui_q, &ui_work);
}

/* The saved orientation loaded after the first screen: turn and redraw. */
static void orient_changed(void) {
    if (ready) {
        ask(DO_ORIENT);
    }
}

bool ui_activity(void) {
    bool was_off = ready && bl_state == BL_OFF;

    if (bl_state != BL_FULL) {
        ask(DO_WAKE);
    }
    idle_in(K_SECONDS(dim_s));
    return was_off;
}

void ui_mode(enum gesture_mode mode) {
    want_mode = mode;
    ask(DO_MODE);
}

void ui_strip(bool active) {
    want_strip = active;
    ask(DO_STRIP);
}

bool ui_panel_shown(void) {
    return panel;
}

/* Open at once, as far as touch zones go; drawn by ui_work. */
void ui_panel_show(void) {
    if (ready && !panel) {
        panel = true;
        ask(DO_PANEL);
    }
}

/* Up at once, as far as touch zones go; drawn by ui_work. */
void ui_deck_show(void) {
    if (ready && !panel) {
        panel = true;
        deck = true;
        ask(DO_DECK);
    }
}

const uint8_t *deck_icon(int i) {
    static const uint8_t blank[DECK_ICON_BYTES];
    const uint8_t *user = deck_user_icon(i - DECK_USER_ICON);

    return i >= 0 && i < ICON_COUNT ? icon_bits[i] : user ? user : blank;
}
/* (deck_icon_rgb, for colour icons, is deck.c's: only user icons have one.) */

/* The web editor changed the pages: taken in and shown by ui_work. */
void ui_deck_changed(void) {
    ask(DO_EDIT);
}

/* The Bluetooth editor's window changed: its screen, if up, redraws. */
void ui_link_changed(void) {
    ask(DO_LINK);
}

void ui_host_changed(void) {
    ask(DO_HOST);
}

void ui_panel_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    /* ui_work lights the screen, and runs after the touch driver's work. */
    const struct touch_msg m = {id, phase, x, y, bl_state == BL_DIM};

    /* While a page is drawn they wait here. Moves alone never fill it: the
     * next one says as much, but a lost lift would leave a key held. */
    if (phase == UI_MOVE && k_msgq_num_free_get(&touch_q) <= 8) {
        return;
    }
    if (k_msgq_put(&touch_q, &m, K_NO_WAIT)) {
        k_msgq_purge(&touch_q);
        k_msgq_put(&touch_q, &m, K_NO_WAIT);
    }
    k_work_submit_to_queue(&ui_q, &ui_work);
}

/* T_DONE: a hold already acted; its lift does nothing. */
enum target {
    T_NONE, T_BT, T_BATTERY, T_SLIDER, T_OUTPUT, T_SCREEN, T_DECK, T_SETTINGS, T_DONE,
    /* the Settings page */
    T_BACK, T_SPEED, T_SCROLL, T_NATURAL, T_TAP, T_LEFT, T_PALM, T_SMOOTH, T_DIM, T_ORIENT, T_PAGE,
    /* Edit from PC, and its screen's button */
    T_LINK, T_LINK_BTN,
    /* the shortcut pad */
    T_KEY, T_PULL, T_REMOVE,
    /* the Output screen: a row (pt.key) */
    T_OUT_ROW,
};

/* The finger on the control center: the first one down. */
static struct {
    bool down;
    uint8_t id;
    uint8_t target;
    int8_t key;   /* T_KEY: which */
    int8_t hold;  /* on the shortcut pad: the button a hold would change */
    int16_t x0, y0, x, y;
} pt;

static bool inside(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static enum target hit(int x, int y) {
    if (page == PAGE_DECK) {
        bool corner = inside(x, y, UI_PULL_X, 0, UI_W - UI_PULL_X, UI_PULL_H);

        pt.key = key_hit(x, y);
        if (pick_slot >= 0 && corner) {
            return pick_slot < deck_pages[pick_from].n && !pick_for_editor ? T_REMOVE : T_PAGE;
        }
        return corner ? T_PULL : pt.key >= 0 ? T_KEY : T_PAGE;
    }
    if (page == PAGE_LINK) {
        struct box b = LK_BTN;

        return inside(x, y, 0, 0, 110, 44)            ? T_BACK
               : inside(x, y, b.x, b.y - 6, b.w, b.h + 12) ? T_LINK_BTN
                                                      : T_PAGE;
    }
#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
    if (page == PAGE_OUTPUT) {
        if (inside(x, y, 0, 0, 110, 44)) {
            return T_BACK;
        }
        for (int i = 0; i < OUT_ROWS; i++) {
            struct box r = out_row(i);

            if (inside(x, y, r.x, r.y, r.w, r.h)) {
                pt.key = i;
                return T_OUT_ROW;
            }
        }
        return T_PAGE;
    }
#endif
    if (page == PAGE_SETTINGS) {
        /* T_PAGE: elsewhere on the page; a tap there doesn't close it. */
        const struct box *g1 = &L->g1, *g2 = &L->g2;

        if (inside(x, y, 0, 0, 110, 44)) {
            return T_BACK;
        }
        if (IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE) && inside(x, y, UI_W - 130, 0, 130, 44)) {
            return T_LINK;
        }
        for (int r = 0; r < 2; r++) {
            if (inside(x, y, g1->x, g1->y + r * SROW_H, g1->w, SROW_H)) {
                return T_SPEED + r;
            }
        }
        for (int r = 0; r < 5; r++) {
            if (inside(x, y, g2->x, g2->y + r * SWROW_H, g2->w, SWROW_H)) {
                return T_NATURAL + r;
            }
        }
        for (int r = 0; r < 2; r++) {
            if (inside(x, y, SEG_X, SEG_Y(r) - 8, SEG_W, SEG_H + 16)) {
                return T_DIM + r;
            }
        }
        return T_PAGE;
    }
    const struct {
        const struct box *b;
        enum target t;
    } tiles[] = {
        {&L->bt, T_BT},      {&L->batt, T_BATTERY},  {&L->slider, T_SLIDER},
        {&L->out, T_OUTPUT}, {&L->scr, T_SCREEN},    {&L->deck_btn, T_DECK},
        {&L->set_btn, T_SETTINGS},
    };

    for (int i = 0; i < ARRAY_SIZE(tiles); i++) {
        const struct box *b = tiles[i].b;

        if (inside(x, y, b->x, b->y, b->w, b->h)) {
            return tiles[i].t;
        }
    }
    return T_NONE;
}

static void save_prefs(void) {
#if IS_ENABLED(CONFIG_SETTINGS)
    settings_save_one("nexus_ui/prefs2", &nexus_prefs, sizeof(nexus_prefs));
    settings_save_one("nexus_ui/dim", &dim_s, sizeof(dim_s));
    settings_save_one("nexus_ui/left", &nexus_left_handed, sizeof(nexus_left_handed));
    settings_save_one("nexus_ui/palm", &nexus_palm_guard, sizeof(nexus_palm_guard));
    settings_save_one("nexus_ui/smooth", &nexus_smooth_motion, sizeof(nexus_smooth_motion));
    settings_save_one("nexus_ui/orient", &nexus_orient, sizeof(nexus_orient));
#endif
}

/* A finger at x on Settings slider row r. */
static void slide_pref(int r, int x) {
    int v = (x - (L->g1.x + SP_IN + KNOB)) * 1000 / (HS_W - 2 * KNOB);
    int was = slider_value(r);

    set_slider_value(r, v);
    if (slider_value(r) != was) {
        draw_hslider(r);
    }
}

/* Brightness from a finger at y on the slider; redraws only the rows that
 * changed. */
static void slide(int y) {
    int lv = CLAMP((L->slider.y + L->slider.h - y) * 100 / L->slider.h, LEVEL_MIN, 100);
    int was = split_of(level), now = split_of(lv);

    if (lv == level) {
        return;
    }
    level = lv;
    backlight(level);
    if (was != now) {
        slider_rows(MIN(was, now), MAX(was, now));
    }
}

static void link_show(void); /* ui_link.c, below */
static void link_button(void);

static void tap(enum target t) {
    switch (t) {
    case T_BT:
#if NEXUS_HOST_BLE
        zmk_ble_prof_next(); /* redrawn by the profile event */
#endif
        break;
    case T_OUTPUT:
#if !NEXUS_DONGLE
        zmk_endpoint_toggle_preferred_transport();
#elif IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_USB_DIRECT)
        draw_output();
#endif
        break;
#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
    case T_OUT_ROW: { /* use it: the dongle, USB, or a Bluetooth profile */
        uint8_t out = pt.key == 0 ? OUT_DONGLE : pt.key == 1 ? OUT_USB : OUT_BLE;

        if (out == OUT_BLE) {
            uint8_t prof = pt.key - 2;

            ble_direct_set_profile(prof);
#if IS_ENABLED(CONFIG_SETTINGS)
            settings_save_one("nexus_ui/btprof", &prof, sizeof(prof));
#endif
        }
        usb_direct_choose(out);
#if IS_ENABLED(CONFIG_SETTINGS)
        settings_save_one("nexus_ui/output", &out, sizeof(out));
#endif
        draw_out_rows();
        break;
    }
#endif
    case T_BATTERY: /* the dashboard has the rest; up from it is the trackpad */
        deck = true;
        deck_page = DASH_PAGE;
        draw_deck();
        break;
    case T_SCREEN:
        panel_close();
        bl_state = BL_DIM; /* straight to off; a touch wakes it */
        idle_in(K_NO_WAIT);
        break;
    case T_NONE:
        panel_close();
        break;
    case T_DECK:
        deck = !deck; /* then close onto it, or back onto the trackpad */
        panel_close();
        break;
    case T_SETTINGS:
        draw_settings();
        break;
    case T_BACK:
        if (page == PAGE_LINK) {
            draw_settings(); /* the window stays as it is */
        } else {
            draw_panel();
        }
        break;
    case T_LINK:
        link_show();
        break;
    case T_LINK_BTN:
        link_button();
        break;
    case T_NATURAL:
        nexus_prefs.natural = !nexus_prefs.natural;
        draw_switch(0);
        save_prefs();
        break;
    case T_TAP:
        nexus_prefs.tap_to_click = !nexus_prefs.tap_to_click;
        draw_switch(1);
        save_prefs();
        break;
    case T_LEFT:
        /* The strip moves when the home screen is next drawn. */
        nexus_left_handed = !nexus_left_handed;
        draw_switch(2);
        save_prefs();
        break;
    case T_PALM:
        nexus_palm_guard = !nexus_palm_guard;
        draw_switch(3);
        save_prefs();
        break;
    case T_SMOOTH:
        nexus_smooth_motion = !nexus_smooth_motion;
        draw_switch(4);
        save_prefs();
        break;
    case T_DIM:
        dim_s = dim_choices[CLAMP((pt.x - SEG_X) * (int)ARRAY_SIZE(dim_choices) / SEG_W, 0,
                                  (int)ARRAY_SIZE(dim_choices) - 1)];
        draw_dim_choice();
        idle_in(K_SECONDS(dim_s));
        save_prefs();
        break;
    case T_ORIENT: {
        int o = CLAMP((pt.x - SEG_X) * ORIENT_COUNT / SEG_W, 0, ORIENT_COUNT - 1);

        if (o != nexus_orient) {
            nexus_orient = o; /* the touch turns at once */
            save_prefs();
            apply_orient();
            draw_settings(); /* laid out the new way */
        }
        break;
    }
    default:
        break;
    }
}

/* A finger held still on the Bluetooth tile: forget the device paired on
 * this profile (ZMK's "clear bonds"), so another one can pair. */
static void forget_work_fn(struct k_work *work) {
    if (!panel || !pt.down || (pt.target != T_BT && pt.target != T_OUT_ROW)) {
        return;
    }
#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
    if (pt.target == T_OUT_ROW) { /* a Bluetooth profile: forget its computer */
        pt.target = T_DONE;
        ble_direct_forget(pt.key - 2);
        draw_out_rows();
        return;
    }
#endif
    pt.target = T_DONE;
#if NEXUS_HOST_BLE
    LOG_INF("forgetting the device on BT%d", zmk_ble_active_profile_index() + 1);
    zmk_ble_clear_bonds();
#elif NEXUS_DONGLE
    /* Forget the dongle: the link drops and the touchpad advertises to any
     * NEXUS dongle, which pairs it afresh (and drops its own stale key for
     * it). For moving to another dongle, or after a reset on either side. */
    LOG_INF("forgetting the dongle");
    bt_unpair(BT_ID_DEFAULT, NULL);
#endif
    draw_tiles(); /* clearing raises no event; show "Ready to pair" now */
}

static K_WORK_DELAYABLE_DEFINE(forget_work, forget_work_fn);

static bool still(void) {
    return abs(pt.x - pt.x0) < TAP_PX && abs(pt.y - pt.y0) < TAP_PX;
}

#include "ui_edit.c" /* the button editor: hold a shortcut button */
#include "ui_link.c" /* Edit from PC: the Bluetooth editor's window */
#include "ui_music.c" /* the music screen */
#include "ui_dash.c"  /* the dashboard: the shortcut pad's last page */

/* --- TV remote: its keyboard ------------------------------------------------------- */

/*
 * The remote's Keyboard button: the button editor's keyboard, each key sent
 * as it is tapped (a search box on the TV fills as you type), with the
 * arrows, Backspace and Enter. Above it an echo of what was typed since the
 * last Enter; the TV's own box is the truth. A key lights while held.
 * < Remote goes back.
 */
static struct {
    char echo[40];
    int8_t lit; /* the key lit (an index into ty_keys), or -1 */
} ty = {.lit = -1};

static const struct {
    struct box field, where; /* where: the line saying where the keys go */
    int16_t act_y, kb_y;
} ty_geo[2] = {
    {{16, 56, 288, 40}, {20, 106, 280, 20}, 253, 480 - KB_TALL - 12},
    {{16, 48, 448, 40}, {140, 95, 190, KB_H}, 95, 320 - KB_TALL - 12}, /* by the arrows */
};

static void draw_ty_where(void) {
    const struct box *w = &ty_geo[UI_LANDSCAPE].where;
    char s[32];
    bool up = remote_where(s, sizeof(s));

    rrect(w->x, w->y + w->h / 2 - 4, 8, 8, 64, up ? C_GREEN : C_GRAY3, C_BLACK);
    text(w->x + 14, text_y(&font_s, w->y + w->h / 2), w->w - 14, AL_LEFT, &font_s, s, 0, C_GRAY,
         C_BLACK);
}

/* ←, →, Enter, then the keyboard's keys. */
#define TY_ACTS 3

static const int8_t left_art[][4] = {{3, 9, 16, 9}, {3, 9, 9, 3}, {3, 9, 9, 15}};
static const int8_t right_art[][4] = {{3, 9, 16, 9}, {16, 9, 10, 3}, {16, 9, 10, 15}};

static int ty_keys(struct kb_key *out) {
    const struct box *f = &ty_geo[UI_LANDSCAPE].field;
    int y = ty_geo[UI_LANDSCAPE].act_y;

    out[0] = (struct kb_key){{f->x, y, 56, KB_H}, 0, KB_CHAR};
    out[1] = (struct kb_key){{f->x + 62, y, 56, KB_H}, 0, KB_CHAR};
    out[2] = (struct kb_key){{f->x + f->w - 120, y, 120, KB_H}, '\n', KB_CHAR};
    return TY_ACTS + kb_keys(f->x, ty_geo[UI_LANDSCAPE].kb_y, f->w, out + TY_ACTS);
}

static void draw_ty_key(const struct kb_key *k, int i, bool on) {
    const struct box *b = &k->b;

    if (i == 0 || i == 1) {
        sym_cap(b->x, b->y, b->w, b->h, i ? right_art : left_art, 3, 19, on);
    } else if (i == 2) {
        cap(b->x, b->y, b->w, b->h, "Enter", !on, false); /* blue; grey while held */
    } else if (on) {
        char s[2] = {kb_char(k->c), '\0'};

        cap(b->x, b->y, b->w, b->h, k->kind == KB_SPACE ? "space" : s, true, false);
    } else {
        draw_kb_key(k);
    }
}

/* What was typed since the last Enter, its end showing. */
static void draw_ty_field(void) {
    const struct box *f = &ty_geo[UI_LANDSCAPE].field;
    char shown[sizeof(ty.echo) + 2];

    rrect(f->x, f->y, f->w, f->h, 10 * 16, C_TILE, C_BLACK);
    if (!ty.echo[0]) {
        text(f->x + 14, text_y(&font_s, f->y + f->h / 2), f->w - 28, AL_LEFT, &font_s,
             "Type here: each key goes as you tap", 0, C_GRAY3, C_TILE);
        return;
    }
    snprintf(shown, sizeof(shown), "%s|", ty.echo);
    const char *from = shown;

    while (from[1] && text_w(&font_m, from, 0) > f->w - 28) {
        from++;
    }
    text(f->x + 14, text_y(&font_m, f->y + f->h / 2), f->w - 28, AL_LEFT, &font_m, from, 0,
         C_WHITE, C_TILE);
}

static void draw_ty_keys(void) {
    struct kb_key keys[TY_ACTS + KB_KEYS];

    if (!comp_h) { /* another layer: all at once */
        compose(ty_geo[UI_LANDSCAPE].kb_y, KB_TALL, draw_ty_keys);
        return;
    }
    int n = ty_keys(keys);

    fill(0, ty_geo[UI_LANDSCAPE].kb_y, UI_W, KB_TALL, C_BLACK); /* the layers' rows differ */
    for (int i = 0; i < n; i++) {
        draw_ty_key(&keys[i], i, false);
    }
}

static void draw_type(void) {
    remote_release(); /* the finger that opened it holds nothing */
    page = PAGE_TYPE;
    ty.lit = -1;
    if (!comp_h) {
        compose(0, UI_H, draw_type);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    ed_header("Keyboard", deck_page == REMOTE_PAGE ? "< Remote" : "< Back", NULL);
    draw_ty_field();
    draw_ty_where();
    draw_ty_keys();
}

static void ty_echo(char c) {
    size_t n = strlen(ty.echo);

    if (c == '\b') {
        if (n) {
            ty.echo[n - 1] = '\0';
        }
        return;
    }
    if (n + 1 >= sizeof(ty.echo)) { /* full: the oldest goes */
        memmove(ty.echo, ty.echo + 1, n);
        n--;
    }
    ty.echo[n] = c;
    ty.echo[n + 1] = '\0';
}

/* Where the keys go changed. */
static void ty_status(void) {
    draw_ty_where();
}

/* Any finger: a key down sends it and lights; up puts it back. */
static void type_touch(enum ui_touch phase, int16_t x, int16_t y) {
    struct kb_key keys[TY_ACTS + KB_KEYS];
    int n = ty_keys(keys);

    if (phase == UI_UP && ty.lit >= 0) {
        draw_ty_key(&keys[ty.lit], ty.lit, false);
        ty.lit = -1;
    }
    if (phase != UI_DOWN) {
        return;
    }
    if (y < 44 && x < 110) { /* < Remote */
        ty.echo[0] = '\0';
        ed.kb_layer = 0;
        ed.shift = false;
        draw_deck();
        return;
    }
    for (int i = 0; i < n; i++) {
        const struct kb_key *k = &keys[i];

        if (!inside(x, y, k->b.x - 2, k->b.y - 2, k->b.w + 4, k->b.h + 4)) {
            continue;
        }
        if (i < TY_ACTS) {
            remote_tap(i == 0 ? RM_LEFT : i == 1 ? RM_RIGHT : RM_OK);
            if (i == 2) { /* sent: the echo starts again */
                ty.echo[0] = '\0';
                draw_ty_field();
            }
        } else if (k->kind == KB_SHIFT || k->kind == KB_LAYER) {
            if (k->kind == KB_LAYER) {
                ed.kb_layer = !ed.kb_layer;
                ed.shift = false;
            } else if (ed.kb_layer == 0) {
                ed.shift = !ed.shift;
            }
            draw_ty_keys();
            return;
        } else {
            char c = k->kind == KB_BKSP ? '\b' : kb_char(k->c);

            remote_type(c);
            ty_echo(c);
            draw_ty_field();
            if (ed.shift && c != '\b') { /* one capital, as a phone's */
                ed.shift = false;
                draw_ty_keys();
                return;
            }
        }
        if (ty.lit >= 0) {
            draw_ty_key(&keys[ty.lit], ty.lit, false);
        }
        ty.lit = i;
        draw_ty_key(k, i, true);
        return;
    }
}

/* The app in front on the computer has a page: turn to it, once, when the
 * app changes. Never off the pages after the shortcuts, nor under a
 * finger, nor while a button is being changed. True if the page changed. */
static int8_t follow_to = -1;

static bool follow_app(void) {
    if (follow_to < 0 || pt.down || pick_slot >= 0) {
        return false;
    }
    int to = follow_to;

    follow_to = -1;
    if (deck_page >= deck_page_count || deck_page == to) {
        return false;
    }
    deck_page = to;
    return true;
}

/* Sideways on the shortcut pad: the next page (dir 1) or the one before;
 * right from the first, back to the trackpad. */
static void deck_turn(int dir) {
    int next = deck_page + dir;

    if (pick_slot >= 0) { /* the catalog's pages only */
        if (next >= 0 && next < deck_page_count) {
            deck_page = next;
            deck_from_default(&pick_cat, &deck_defaults[next]);
            draw_deck();
        }
        return;
    }
    pad_release_all(); /* nothing stays held off the game pad */
    remote_release();
    dial_release();
    music_release();
    if (next < 0) {
        deck = false;
        panel_close();
    } else if (next <= DASH_PAGE) {
        deck_page = next;
        draw_deck();
    }
}

/* Back to the pad's page, the button as it is now. */
static void pick_end(void) {
    if (pick_for_editor) {
        edit_catalog_done(NULL);
        return;
    }
    deck_page = pick_from;
    pick_slot = -1;
    draw_deck();
}

/* The button becomes s (NULL: it goes, the ones after move up). */
static void pick_done(const struct shortcut *s) {
    struct deck_page *pg = &deck_pages[pick_from];
    int i = pick_slot;

    if (pick_for_editor) {
        edit_catalog_done(s);
        return;
    }
    if (s && i <= pg->n && i < DECK_KEYS) {
        pg->keys[i] = *s;
        pg->n = MAX(pg->n, i + 1);
    } else if (!s && i < pg->n) {
        memmove(&pg->keys[i], &pg->keys[i + 1], (pg->n - i - 1) * sizeof(pg->keys[0]));
        pg->n--;
    }
    deck_save(pick_from);
    pick_end();
}

/* Held still long enough on a shortcut page: pick. */
static void pick_work_fn(struct k_work *work) {
    if (!pt.down || !still() || !panel || page != PAGE_DECK || pick_slot >= 0 ||
        deck_page >= deck_page_count || pt.hold < 0) {
        return;
    }
    if (pt.target == T_KEY) {
        draw_key(pt.key, false);
    }
    pt.target = T_DONE; /* its lift does nothing */
    if (pt.hold < deck_pages[deck_page].n) {
        edit_open(deck_page, pt.hold);
        return;
    }
    pick_from = deck_page;
    pick_slot = pt.hold;
    deck_from_default(&pick_cat, &deck_defaults[deck_page]);
    draw_deck();
}

static K_WORK_DELAYABLE_DEFINE(pick_work, pick_work_fn);

static void deck_touch(enum ui_touch phase, int16_t x, int16_t y) {
    if (dash_shown() && dash_touch(phase, x, y)) {
        return;
    }
    switch (phase) {
    case UI_DOWN:
        if (pt.target == T_KEY) {
            draw_key(pt.key, true);
        }
        /* A hold changes a button, or adds one in the first empty place. */
        pt.hold = -1;
        if (pick_slot < 0 && deck_page < deck_page_count) {
            int s = pt.target == T_KEY ? pt.key : pt.target == T_PAGE ? slot_at(x, y) : -1;
            int n = deck_pages[deck_page].n;

            if (s >= 0 && (s < n || n < DECK_KEYS)) {
                pt.hold = MIN(s, n);
                k_work_reschedule_for_queue(&ui_q, &pick_work, K_MSEC(PICK_MS));
            }
        }
        break;
    case UI_MOVE:
        if (pt.target == T_PULL) {
            if (y - pt.y0 >= UI_PULL_OPEN) {
                k_work_cancel_delayable(&pick_work);
                pt.target = T_DONE;
                draw_panel();
            }
        } else if (pt.target != T_DONE &&
                   MAX(abs(x - pt.x0), pt.y0 - y) >= DK_SWIPE) {
            /* Sideways: turn the page. Up: back to the trackpad, as the
             * control center closes. */
            bool up = pt.y0 - y > abs(x - pt.x0);

            if (pt.target == T_KEY) {
                /* A flick: moves can arrive merged, so the key may still be
                 * drawn pressed, and the last page doesn't turn. */
                draw_key(pt.key, false);
            }
            pt.target = T_DONE;
            if (up && pick_slot >= 0) {
                pick_end(); /* changed nothing */
            } else if (up) {
                deck = false;
                panel_close();
            } else {
                deck_turn(x < pt.x0 ? 1 : -1);
            }
        } else if (pt.target == T_KEY && !still()) {
            draw_key(pt.key, false); /* slid off: not a press */
            pt.target = T_PAGE;
        }
        if (!still()) {
            k_work_cancel_delayable(&pick_work); /* moved: not a hold */
        }
        break;
    case UI_UP:
        k_work_cancel_delayable(&pick_work);
        if (pt.target == T_KEY && pick_slot >= 0 && pt.key < shown()->n) {
            pick_done(&shown()->keys[pt.key]);
        } else if (pt.target == T_REMOVE && still()) {
            pick_done(NULL);
        } else if (pt.target == T_KEY && pt.key < deck_pages[deck_page].n) {
            draw_key(pt.key, false);
            deck_send(&deck_pages[deck_page].keys[pt.key]);
        } else if ((pt.target == T_PULL || pt.target == T_PAGE) && still() && pick_slot < 0 &&
                   deck_page < deck_page_count && pt.y0 < DK_Y &&
                   (pt.x0 >= MB_X - 8 || (head.one[0] && pt.x0 > head_x() - 16))) {
            /* The music button or the song: the music. The time: the dashboard. */
            bool dash = pt.x0 < MB_X - 8 && !head.song;

            mu_from = deck_page;
            deck_page = dash ? DASH_PAGE : MUSIC_PAGE;
            draw_deck();
        } else if (pt.target == T_PAGE && still() && !dim_touch && mu_on_cover(pt.x0, pt.y0)) {
            mw_next();
        }
        break;
    }
}

static void panel_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    if (!ready || !panel) {
        pt.down = false;
        pad_release_all();
        remote_release();
        dial_release();
        music_release();
        return;
    }
    /* The game pad takes every finger on its buttons; everything else
     * follows one finger, the first down. */
    if (page == PAGE_DECK && deck_page == PAD_PAGE && pad_touch(id, phase, x, y)) {
        return;
    }
    if (page == PAGE_DECK && deck_page == REMOTE_PAGE && remote_touch(id, phase, x, y)) {
        return;
    }
    if (page == PAGE_DECK && deck_page == MUSIC_PAGE && music_touch(id, phase, x, y)) {
        return;
    }
    if (page == PAGE_TYPE) { /* every finger types */
        type_touch(phase, x, y);
        return;
    }
    if (page == PAGE_DECK && deck_page == DIAL_PAGE && dial_touch(id, phase, x, y)) {
        return;
    }
    if (phase == UI_DOWN) {
        if (pt.down) {
            return;
        }
        pt.id = id;
    } else if (!pt.down || id != pt.id) {
        return;
    }
    if (page == PAGE_DECK || page == PAGE_EDIT) {
        if (phase == UI_DOWN) {
            pt.down = true;
            pt.target = page == PAGE_EDIT ? T_PAGE : hit(x, y);
            pt.x0 = pt.x = x;
            pt.y0 = pt.y = y;
        } else if (!pt.down) {
            return;
        } else if (phase == UI_MOVE) {
            pt.x = x;
            pt.y = y;
        } else {
            pt.down = false;
        }
        if (page == PAGE_EDIT) {
            edit_touch(phase, x, y);
        } else {
            deck_touch(phase, x, y);
        }
        return;
    }
    switch (phase) {
    case UI_DOWN:
        pt.down = true;
        pt.target = hit(x, y);
        pt.x0 = pt.x = x;
        pt.y0 = pt.y = y;
        if (pt.target == T_SPEED || pt.target == T_SCROLL) {
            slide_pref(pt.target == T_SPEED ? 0 : 1, x); /* a tap on the track jumps there */
        }
        if (pt.target == T_BT || (pt.target == T_OUT_ROW && pt.key >= 2)) {
            k_work_reschedule_for_queue(&ui_q, &forget_work, K_MSEC(FORGET_MS));
        }
        break;
    case UI_MOVE:
        if (!pt.down) {
            break;
        }
        pt.x = x;
        pt.y = y;
        if (!still()) {
            k_work_cancel_delayable(&forget_work); /* moved: not a hold */
        }
        if (pt.target == T_SLIDER) {
            slide(y);
        } else if (pt.target == T_SPEED || pt.target == T_SCROLL) {
            slide_pref(pt.target == T_SPEED ? 0 : 1, x);
        } else if (pt.y0 - y >= SWIPE_PX) {
            pt.down = false;
            panel_close();
        }
        break;
    case UI_UP:
        k_work_cancel_delayable(&forget_work);
        if (!pt.down) {
            break;
        }
        pt.down = false;
        if (pt.target == T_SLIDER) {
#if IS_ENABLED(CONFIG_SETTINGS)
            settings_save_one("nexus_ui/level", &level, sizeof(level));
#endif
        } else if (pt.target == T_SPEED || pt.target == T_SCROLL) {
            save_prefs();
        } else if (still()) {
            tap(pt.target);
        }
        break;
    }
}

/* The time on the trackpad and the top of a shortcut page, if either reads
 * differently now; and again when the minute turns. */
static void clock_show(void);
static void clock_work_fn(struct k_work *work) {
    clock_show();
}

static K_WORK_DELAYABLE_DEFINE(clock_work, clock_work_fn);

static void clock_show(void) {
    const struct host_info h = host_info_get();
    char clock[sizeof(home.clock)], date[sizeof(home.date)];

    if (!ready || bl_state == BL_OFF) {
        return; /* waking comes back here */
    }
    if (!panel) {
        clock_says(clock, date);
        if (strcmp(clock, home.clock) || strcmp(date, home.date)) {
            strcpy(home.clock, clock);
            strcpy(home.date, date);
            home_box(CLK_X, CLK_Y, CLK_W, STRIP_TOP - CLK_Y);
        }
    } else if (page == PAGE_DECK && deck_page < deck_page_count && pick_slot < 0) {
        struct head now;

        head_load(&now);
        if (memcmp(&now, &head, sizeof(now))) {
            deck_status();
        }
    }
    if (h.clock < 86400) {
        uint32_t ms = (h.clock % 60 * 1000 + (k_uptime_get_32() - h.at)) % 60000;

        k_work_reschedule_for_queue(&ui_q, &clock_work, K_MSEC(60020 - ms));
    }
}

static void ui_work_fn(struct k_work *work) {
    struct touch_msg m, next;

    if (!ready) {
        return;
    }
    if (atomic_test_and_clear_bit(&todo, DO_WAKE)) {
        wake();
        clock_show(); /* it stood still while the screen was off */
    }
    if (atomic_test_and_clear_bit(&todo, DO_ORIENT) && orient_applied != nexus_orient) {
        apply_orient();
        if (!panel) {
            draw_home();
        } else if (page == PAGE_SETTINGS) {
            draw_settings();
        } else if (page == PAGE_DECK) {
            draw_deck();
        } else if (page == PAGE_EDIT) {
            draw_edit();
        } else if (page == PAGE_LINK) {
            draw_link();
#ifdef CONFIG_NEXUS_TOUCHPAD_USB_DIRECT
        } else if (page == PAGE_OUTPUT) {
            draw_output();
#endif
        } else if (page == PAGE_TYPE) {
            draw_type();
        } else {
            draw_panel();
        }
    }
    if (atomic_test_and_clear_bit(&todo, DO_EDIT)) {
        if (!deck_take_staged()) {
            /* An icon only (added, replaced, deleted): redraw what shows it;
             * an editor that is open stays open. */
            if (panel && page == PAGE_EDIT) {
                draw_edit();
            } else if (panel && page == PAGE_DECK && deck_page < deck_page_count) {
                draw_deck();
            }
        } else {
            /* The pages were replaced: what was being picked or edited may
             * be gone, so that ends, unsaved. */
            if (pick_slot >= 0) {
                deck_page = pick_from;
                pick_slot = -1;
            }
            if (ed.screen != ED_OFF) {
                deck_page = ed.from;
                ed.screen = ED_OFF;
                page = PAGE_DECK;
            }
            pick_for_editor = false;
            if (panel && page == PAGE_DECK && deck_page < deck_page_count) {
                pt.down = false; /* the key under a finger may be gone */
                draw_deck();
            }
        }
    }
    if (atomic_test_and_clear_bit(&todo, DO_LINK) && panel && page == PAGE_LINK) {
        draw_link();
    }
    if (atomic_test_and_clear_bit(&todo, DO_HOST)) {
        static uint8_t app_page;
        const struct host_info h = host_now();

        /* No page is no news: the dongle hasn't heard from the computer. */
        if (h.page && h.page != app_page) {
            app_page = h.page;
            follow_to = h.page <= deck_page_count ? h.page - 1 : -1;
        }
        clock_show();
        dash_sample();
        if (panel && page == PAGE_DECK && deck_page == MUSIC_PAGE) {
            mu_update();
        } else if (panel && page == PAGE_DECK && deck_page == DASH_PAGE) {
            dash_update();
        }
    }
    if (atomic_test_and_clear_bit(&todo, DO_DECK) && panel && deck) {
        draw_deck();
    }
    if (atomic_test_and_clear_bit(&todo, DO_PANEL) && panel) {
        draw_panel();
    }
    while (!k_msgq_get(&touch_q, &m, K_NO_WAIT)) {
        /* Only the latest of a run of moves of one finger matters. */
        if (m.phase == UI_MOVE && !k_msgq_peek(&touch_q, &next) && next.phase == UI_MOVE &&
            next.id == m.id) {
            continue;
        }
        if (m.phase == UI_DOWN) {
            dim_touch = m.dim;
        }
        panel_touch(m.id, m.phase, m.x, m.y);
    }
    if (panel && deck && page == PAGE_DECK && follow_app()) {
        draw_deck();
    }
    if (atomic_test_and_clear_bit(&todo, DO_MODE)) {
        shown_mode = want_mode;
        if (!panel) {
            draw_pill(shown_mode);
        }
    }
    if (atomic_test_and_clear_bit(&todo, DO_STRIP) && !panel) {
        draw_strip(want_strip);
    }
}

/* --- boot ----------------------------------------------------------------- */

static void boot_work_fn(struct k_work *work) {
    apply_orient(); /* the saved orientation, if it has loaded yet */
    draw_home();
    flush();
    display_blanking_off(disp);
    bl_state = BL_FULL;
    backlight(level);
    ready = true;
    if (orient_applied != nexus_orient) {
        ask(DO_ORIENT); /* it loaded while the first screen was drawn */
    }
    idle_in(K_SECONDS(dim_s));
    LOG_INF("ui drawn");
}

static K_WORK_DEFINE(boot_work, boot_work_fn);

static int ui_init(void) {
    if (!device_is_ready(disp) || !pwm_is_ready_dt(&bl)) {
        LOG_ERR("display or backlight PWM not ready");
        return 0;
    }

    k_thread_create(&blit_thread, blit_stack, K_THREAD_STACK_SIZEOF(blit_stack), blitter, NULL,
                    NULL, NULL, UI_PRIO - 1, 0, K_NO_WAIT);
    k_thread_name_set(&blit_thread, "ui_blit");
    k_work_queue_init(&ui_q);
    k_work_queue_start(&ui_q, ui_stack, K_THREAD_STACK_SIZEOF(ui_stack), UI_PRIO, NULL);
    k_thread_name_set(&ui_q.thread, "ui");
    watch_start(&ui_q, &deck_page);
    /* The first screen is drawn on the UI queue, so boot doesn't wait ~0.3 s
     * for it. */
    k_work_submit_to_queue(&ui_q, &boot_work);
    return 0;
}

SYS_INIT(ui_init, APPLICATION, 99);
