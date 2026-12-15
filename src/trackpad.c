/*
 * FT6336U as a relative trackpad, read once per report: the chip is set to
 * report at CONFIG_NEXUS_TRACKPAD_REPORT_HZ and to pulse INT for each
 * report, and each pulse reads it straight away. A 10 ms poll backs that up
 * while a finger is down (a lift, a missed pulse). Each frame goes out as
 * REL_X/Y, wheel and button events for ZMK's input listener.
 *
 * With the UI on, a lone finger keeps the zone it landed in (layout.h):
 * touch area -> gesture engine, strip -> scroll, top right corner -> pulled
 * down, opens the control center. Once a second finger lands, every finger
 * goes to the gesture engine, wherever it landed; the engine decides
 * between pointing (first finger), scrolling and pinching. While the
 * control center is open, a finger that lands goes to it instead.
 *
 * Scroll goes out in the host's wheel units: with smooth scrolling (HID
 * resolution multiplier) a notch is up to 16 units, so the page glides
 * instead of jumping a notch at a time. A pinch holds INPUT_BTN_5, which the
 * listener's input processor turns into Ctrl, and sends whole wheel notches:
 * Ctrl + wheel is zoom in browsers, editors and image viewers.
 */
#define DT_DRV_COMPAT focaltech_ft6336_trackpad

#include <stdlib.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "ui.h" /* first: NEXUS_HOST_BLE picks the headers below */

#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
#include <zmk/pointing/resolution_multipliers.h>
#endif
#if NEXUS_HOST_BLE
#include <zephyr/bluetooth/conn.h>
#include <zmk/ble.h>
#include <zmk/endpoints.h>
#endif

#include "dial.h"
#include "ft6336_frame.h"
#include "gestures.h"
#include "layout.h"
#include "prefs.h"

LOG_MODULE_REGISTER(trackpad, CONFIG_NEXUS_TRACKPAD_LOG_LEVEL);

#define REG_TD_STATUS 0x02
#define REG_PERIOD_ACTIVE 0x88 /* report rate while touched, in 10 Hz */
#define REG_G_MODE 0xA4        /* INT: 0 held low while touched, 1 a pulse per report */
#define REG_G_CTRL 0x86        /* 1: drop to the slow monitor scan when nothing touches */
#define MAX_ID 16      /* touch ID is 4 bits */
#define MAX_ERRORS 5   /* failed reads in a row before a down finger counts as lifted */

struct nexus_prefs nexus_prefs = {
    .speed = CONFIG_NEXUS_TRACKPAD_SPEED,
    .scroll_px = CONFIG_NEXUS_TRACKPAD_SCROLL_PX,
    .natural = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_NATURAL_SCROLL),
    .tap_to_click = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_TAP_TO_CLICK),
};

bool nexus_left_handed;
bool nexus_palm_guard = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_PALM_GUARD);
bool nexus_smooth_motion = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_SMOOTH_MOTION);

static const char *const zone_name[] = {"area", "strip", "corner", "control center",
                                         "shortcut corner"};

struct tp_config {
    struct i2c_dt_spec bus;
    struct gpio_dt_spec int_gpio;
    struct gpio_dt_spec reset_gpio;
    uint16_t width, height;
    bool inverted_x, inverted_y, swapped;
};

struct tp_data {
    const struct device *dev;
    struct gpio_callback int_cb;
    struct k_work_delayable work;
    struct gestures g;
    int32_t rem_x, rem_y;   /* pointer remainders, 1/100 count */
    int16_t carry_x, carry_y; /* a stroke's held-back start still to go, touch px */
    uint32_t speed;           /* finger speed, 1/100 px per 10 ms, over two reports */
    int16_t turn_x, turn_y;   /* a 1 px turn waiting for the next report */
    int8_t dir_x, dir_y;      /* the way each axis last moved: -1, 0, 1 */
    int32_t acc_sx, acc_sy; /* scroll travel not yet a wheel unit, px x units */
    int32_t acc_zoom;       /* pinch travel not yet a notch, px */
    uint8_t mode;           /* enum gesture_mode last shown */
    bool strip_on;          /* a finger is scrolling on the strip */
    int8_t chip; /* -1 not read yet, 0 not answering, 1 answering: logged on change */
    uint16_t present;      /* touch IDs down last frame */
    uint8_t zone[MAX_ID];  /* zone each finger landed in */
    int16_t last_y[MAX_ID]; /* each finger's y last frame, for strip scroll */
    int16_t start_y[MAX_ID]; /* where it landed, for the corner pulls */
    uint16_t palm;         /* touch IDs landed on the palm edge: ignored till they lift */
    /* This touch, for the strip rule and the log line when it ends. */
    uint8_t touch_max;     /* most fingers at once */
    uint8_t last_n;
    uint16_t flips;        /* finger count changes */
    struct ft_track trk;   /* stable finger IDs, by position */
    struct ft_point prev[2]; /* last frame used, to skip repeats */
    uint8_t prev_n;
    uint8_t errors;        /* failed reads in a row */
    bool configured;       /* report rate and INT mode set */
    uint8_t rate;          /* report rate the chip took, 10 Hz */
    uint32_t last_t;       /* when the last new frame came, ms */
    bool waking;           /* this touch woke a dark screen: it does nothing else */
    bool strip_tap;        /* a lone finger on the strip that hasn't moved: maybe a tap */
    uint32_t strip_t;      /* when it landed */
    int16_t rel[4];        /* x, y, wheel, pan not sent yet (Bluetooth busy) */
    int16_t dial_rem;      /* the jog dial's scroll not yet a wheel unit, 1/16 */
    bool dial_ctrl;        /* Ctrl (INPUT_BTN_5) held for the dial's zoom */
    uint32_t held_t;       /* since when */
    uint32_t sent_t;       /* when movement last went */
    struct k_work_delayable send_work;
    int16_t smooth_x, smooth_y; /* Smooth motion: the third held for the next report */
    struct k_work_delayable smooth_work;
};

/*
 * Palm guard: a finger that lands on the bottom edge (layout.h) is a thumb
 * resting by the keyboard. It is taken out of the frame here, for as long as
 * it stays down, so it points, clicks and scrolls nothing, doesn't turn
 * another finger's pointing into a two-finger gesture, and doesn't keep the
 * screen awake. Not while the control center or the shortcut pad is up:
 * their buttons reach the edge. The chip reports no contact size (weight and
 * area always read 0), so where it lands is the tell.
 */
static uint8_t drop_palms(struct tp_data *data, uint8_t n, struct ft_point *raw) {
    uint16_t ids = 0;
    uint8_t live = 0;

    for (int i = 0; i < n; i++) {
        ids |= BIT(raw[i].id);
    }
    data->palm &= ids; /* lifted: forgotten */
    for (int i = 0; i < n; i++) {
        const struct ft_point *p = &raw[i];
        bool landing = !(data->present & BIT(p->id)) && !(data->palm & BIT(p->id));

        if (landing && nexus_palm_guard && !ui_panel_shown() &&
            ui_palm_at(p->x, p->y, nexus_left_handed)) {
            data->palm |= BIT(p->id);
            LOG_INF("palm ignored: x=%d y=%d", p->x, p->y);
        }
        if (!(data->palm & BIT(p->id))) {
            raw[live++] = *p;
        }
    }
    for (int i = live; i < n; i++) {
        raw[i] = (struct ft_point){0};
    }
    return live;
}

static enum ui_zone zone_at(int16_t x, int16_t y) {
#ifdef CONFIG_NEXUS_TOUCHPAD_UI
    return ui_panel_shown() ? ZONE_PANEL : ui_zone_at(x, y, nexus_left_handed);
#else
    return ZONE_PAD; /* no drawing, no zones: the whole glass is the area */
#endif
}

/* Acceleration grows with the step only up to here: uncapped, one 47 px
 * report (a finger rolling off the glass) flung the pointer 740 counts. */
#define ACCEL_CAP_PX 24

/*
 * Pointer gain, percent: speed + accel by the finger's own speed in px per
 * 10 ms (so it feels the same whatever rate the chip reports at), averaged
 * over two reports. Not by the report's size: the chip's steps come in lumps
 * (2, 3, 7 px at a steady hand) and a stroke's held-back start comes out in
 * one report, and gain by those made the pointer surge. One gain for both
 * axes keeps the direction. Less half a px/10 ms, it matches the old
 * per-report gain at a steady speed (replayed strokes: 99%).
 * ponytail: linear speed + accel; tune on the real glass.
 */
static int32_t gain(struct tp_data *data, uint16_t step, uint32_t dt) {
    data->speed = (data->speed + step * 1000 / dt) / 2; /* 1/100 px per 10 ms */

    int32_t a = CLAMP((int32_t)data->speed - 50, 0, ACCEL_CAP_PX * 100);

    return nexus_prefs.speed + CONFIG_NEXUS_TRACKPAD_ACCEL * a / 100;
}

/* The movement held back at a stroke's start goes out over a few reports,
 * at most 1.5 of the finger's steps each, not in one leap; a steady stroke
 * passes untouched. Everything left goes when the finger lifts. */
static void pace_catch_up(struct tp_data *data, struct gesture_out *out, bool lifted) {
    int32_t cx = data->carry_x + out->dx, cy = data->carry_y + out->dy;
    int32_t len = MAX(abs(cx), abs(cy)), lim = out->step * 3 / 2 + 2;

    if (!lifted && len > lim) {
        out->dx = cx * lim / len;
        out->dy = cy * lim / len;
    } else {
        out->dx = cx;
        out->dy = cy;
    }
    data->carry_x = cx - out->dx;
    data->carry_y = cy - out->dy;
}

/* The chip's +-1 px noise shivered the pointer back and forth, 2 counts a
 * px: a 1 px turn waits for the next report, which either confirms it or
 * cancels it out. Replayed strokes: tiny reversals 4.5 -> 0.6 per 100. */
static int16_t steady_turn(int16_t d, int16_t *held, int8_t *dir) {
    d += *held;
    *held = 0;
    if (d && *dir && (d > 0) != (*dir > 0) && abs(d) <= 1) {
        *held = d;
        return 0;
    }
    if (d) {
        *dir = d > 0 ? 1 : -1;
    }
    return d;
}

static int16_t pointer(int16_t d, int32_t pct, int32_t *rem) {
    int32_t v = d * pct + *rem;
    int32_t out = v / 100;

    *rem = v - out * 100;
    return out;
}

/*
 * Wheel units per notch the host expects: with smooth scrolling, what it
 * negotiated through the resolution multiplier (1-16); without, the Kconfig
 * value (1 = classic notches; a split peripheral can't see the host's).
 */
static int units_per_notch(bool horizontal) {
#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
    struct zmk_pointing_resolution_multipliers m =
        zmk_pointing_resolution_multipliers_get_current_profile();

    return (horizontal ? m.hor_wheel : m.wheel) + 1;
#else
    ARG_UNUSED(horizontal);
    return CONFIG_NEXUS_TRACKPAD_WHEEL_UNITS;
#endif
}

/* d px of scroll -> wheel units, a notch per scroll_px, keeping the rest. */
static int16_t wheel(int16_t d, int units, int32_t *acc) {
    int32_t px = MAX(nexus_prefs.scroll_px, 1), out;

    *acc += d * units;
    out = *acc / px;
    *acc -= out * px;
    return out;
}

/* GESTURE_BTN_* bit -> input code. Zoom is a spare button the listener's
 * input processor maps to Ctrl. */
static const uint16_t button_code[] = {INPUT_BTN_0, INPUT_BTN_1, INPUT_BTN_2, INPUT_BTN_5};

/*
 * Bluetooth sends a report per connection event (~15 ms with Windows) at
 * best; the chip makes one every ~13 ms. ZMK queues up to 20, and the
 * Bluetooth stack holds a few more, so the pointer trailed the finger. Over
 * Bluetooth movement and scroll add up here and go at most once per
 * connection interval, and not while ZMK still has one waiting: nothing
 * piles up anywhere. USB keeps up, so nothing waits there.
 */
#if NEXUS_HOST_BLE
extern struct k_msgq zmk_hog_mouse_msgq; /* ZMK's Bluetooth mouse queue, hog.c */
#endif

#define HOLD_MAX_MS 50 /* never hold longer: a queue stuck while disconnected */

static const uint16_t rel_code[] = {INPUT_REL_X, INPUT_REL_Y, INPUT_REL_WHEEL, INPUT_REL_HWHEEL};

/* Connection interval in ms, rounded down; 0 if not on Bluetooth. */
static uint32_t ble_interval_ms(void) {
#if NEXUS_HOST_BLE
    static uint16_t logged;
    struct bt_conn *conn;
    struct bt_conn_info info;
    uint32_t ms = 0;

    if (zmk_endpoint_get_selected().transport != ZMK_TRANSPORT_BLE) {
        return 0;
    }
    conn = zmk_ble_active_profile_conn();
    if (!conn) {
        return 0;
    }
    if (!bt_conn_get_info(conn, &info)) {
        ms = info.le.interval * 5 / 4; /* 1.25 ms units */
        if (info.le.interval != logged) {
            logged = info.le.interval;
            LOG_INF("Bluetooth interval %u.%02u ms", ms, info.le.interval * 125 % 100);
        }
    }
    bt_conn_unref(conn);
    return ms;
#else
    return 0;
#endif
}

/* How long movement must still wait, ms; 0 = send now. */
static uint32_t ble_wait_ms(struct tp_data *data, uint32_t now) {
    uint32_t since = now - data->sent_t;
#if NEXUS_HOST_BLE
    uint32_t interval = ble_interval_ms();

    if (!interval) {
        return 0;
    }
    if (since < interval) {
        return interval - since;
    }
    return k_msgq_num_used_get(&zmk_hog_mouse_msgq) > 0 ? 1 : 0; /* drains soon */
#elif NEXUS_DONGLE
    /* To the dongle every axis is its own split notification, and ZMK's
     * split queue can't be seen from here: sent every frame (~150 a second)
     * it overflowed whenever the link slowed, and the backlog helped drop
     * the link. So movement goes at the dongle's own pace, adding up in
     * between. */
    return since < CONFIG_NEXUS_TRACKPAD_DONGLE_PACE_MS
               ? CONFIG_NEXUS_TRACKPAD_DONGLE_PACE_MS - since
               : 0;
#else
    ARG_UNUSED(since);
    return 0;
#endif
}

/* Send what's held, unless Bluetooth is still busy (then try again soon);
 * now = send regardless, before a click so it lands where the pointer is. */
static void send_rel(struct tp_data *data, bool now) {
    int last = -1;

    for (int i = 0; i < ARRAY_SIZE(data->rel); i++) {
        if (data->rel[i]) {
            last = i;
        }
    }
    if (last < 0) {
        return;
    }
    uint32_t t = k_uptime_get_32();
    uint32_t wait = now ? 0 : ble_wait_ms(data, t);

    /* Wake once when it may go, not every millisecond until then. */
    if (wait && t - data->held_t < HOLD_MAX_MS) {
        k_work_reschedule(&data->send_work, K_MSEC(MIN(wait, HOLD_MAX_MS - (t - data->held_t))));
        return;
    }
    data->sent_t = t;
    for (int i = 0; i <= last; i++) {
        if (data->rel[i]) {
            input_report_rel(data->dev, rel_code[i], data->rel[i], i == last, K_FOREVER);
            data->rel[i] = 0;
        }
    }
}

static void add_rel(struct tp_data *data, int16_t x, int16_t y, int16_t w, int16_t h);

/*
 * The jog dial (ui.c): its scroll, in 1/16 notch, and Ctrl held while it
 * zooms. Asked for from the UI thread, sent from send_work, on the same queue
 * as the finger's own movement, so the two never race. Ctrl goes down before
 * the dial's wheel and up after it, as a pinch's does.
 */
static atomic_t dial_wheel16;
static atomic_t dial_ctrl_want;
static struct tp_data *dial_tp;

void trackpad_dial_wheel(int16_t v) {
    if (dial_tp) {
        atomic_add(&dial_wheel16, v);
        k_work_reschedule(&dial_tp->send_work, K_NO_WAIT);
    }
}

void trackpad_dial_ctrl(bool held) {
    if (dial_tp) {
        atomic_set(&dial_ctrl_want, held);
        k_work_reschedule(&dial_tp->send_work, K_NO_WAIT);
    }
}

static void dial_flush(struct tp_data *data) {
    bool ctrl = atomic_get(&dial_ctrl_want);
    int v = atomic_clear(&dial_wheel16);

    if (ctrl && !data->dial_ctrl) {
        send_rel(data, true);
        input_report_key(data->dev, INPUT_BTN_5, 1, true, K_FOREVER);
        data->dial_ctrl = true;
    }
    if (v) {
        int u;

        data->dial_rem = CLAMP(data->dial_rem + v * units_per_notch(false), -32000, 32000);
        u = data->dial_rem / 16;
        data->dial_rem -= u * 16;
        if (u) {
            add_rel(data, 0, 0, CLAMP(u, INT16_MIN, INT16_MAX), 0);
        }
    }
    if (!ctrl && data->dial_ctrl) {
        send_rel(data, true); /* the last of the zoom first */
        input_report_key(data->dev, INPUT_BTN_5, 0, true, K_FOREVER);
        data->dial_ctrl = false;
    }
}

static void send_work_fn(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct tp_data *data = CONTAINER_OF(dwork, struct tp_data, send_work);

    dial_flush(data);
    send_rel(data, false);
}

static void add_rel(struct tp_data *data, int16_t x, int16_t y, int16_t w, int16_t h) {
    const int16_t d[] = {x, y, w, h};
    bool held = false;

    for (int i = 0; i < ARRAY_SIZE(d); i++) {
        held |= data->rel[i] != 0;
        data->rel[i] = CLAMP(data->rel[i] + d[i], INT16_MIN, INT16_MAX);
    }
    if (!held) {
        data->held_t = k_uptime_get_32();
    }
    send_rel(data, false);
}

/*
 * Smooth motion (Settings): the chip reports every ~13.4 ms, which a 120 or
 * 144 Hz screen shows as uneven steps. Half of each report's movement goes at
 * once and the other half half a report later, so the pointer moves twice as
 * often in even steps: ~0.25 report (~3 ms) later on average, never waiting
 * for the next report. Off by default; off, nothing here runs.
 */
static void smooth_flush(struct tp_data *data) {
    if (data->smooth_x || data->smooth_y) {
        int16_t x = data->smooth_x, y = data->smooth_y;

        data->smooth_x = data->smooth_y = 0;
        add_rel(data, x, y, 0, 0);
    }
}

static void smooth_work_fn(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);

    smooth_flush(CONTAINER_OF(dwork, struct tp_data, smooth_work));
}

static void buttons(const struct device *dev, uint8_t mask, int value) {
    if (mask) {
        smooth_flush(dev->data); /* a click lands where the pointer ends */
        send_rel(dev->data, true);
    }
    for (int b = 0; b < ARRAY_SIZE(button_code); b++) {
        if (mask & BIT(b)) {
            input_report_key(dev, button_code[b], value, true, K_FOREVER);
        }
    }
}

/* Report rate and a pulse per report; read back so the log shows what the
 * chip took. Retried on each read until it works. */
static void configure(const struct device *dev) {
    const struct tp_config *cfg = dev->config;
    struct tp_data *data = dev->data;
    uint8_t rate = 0;

    if (i2c_reg_write_byte_dt(&cfg->bus, REG_PERIOD_ACTIVE,
                              CONFIG_NEXUS_TRACKPAD_REPORT_HZ / 10) ||
        i2c_reg_write_byte_dt(&cfg->bus, REG_G_MODE, 1) ||
        i2c_reg_write_byte_dt(&cfg->bus, REG_G_CTRL, 1)) {
        return;
    }
    i2c_reg_read_byte_dt(&cfg->bus, REG_PERIOD_ACTIVE, &rate);
    LOG_INF("touch chip reports at %u0 Hz, INT pulsing per report", rate);
    data->rate = rate;
    data->configured = true;
}

/* Fingers down (0-2) into pts, turned to match how the module is held; or
 * a negative error if the chip didn't answer. */
static int read_frame(const struct device *dev, struct ft_point *pts) {
    const struct tp_config *cfg = dev->config;
    struct tp_data *data = dev->data;
    uint8_t buf[FT6336_FRAME_LEN];
    int err = i2c_burst_read_dt(&cfg->bus, REG_TD_STATUS, buf, sizeof(buf));

    if (err) {
        if (data->chip != 0) {
            LOG_ERR("touch chip not answering (%d): check SDA/SCL and its power", err);
        }
        data->chip = 0;
        return err;
    }
    if (data->chip != 1) {
        LOG_INF("touch chip answering");
    }
    data->chip = 1;

    uint8_t n = ft6336_parse(buf, pts);

    for (int i = 0; i < n; i++) {
        struct ft_point *p = &pts[i];

        if (cfg->inverted_x) {
            p->x = cfg->width - 1 - p->x;
        }
        if (cfg->inverted_y) {
            p->y = cfg->height - 1 - p->y;
        }
        if (cfg->swapped) {
            int16_t t = p->x;

            p->x = p->y;
            p->y = t;
        }
    }
    return n;
}

static void tp_work(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct tp_data *data = CONTAINER_OF(dwork, struct tp_data, work);
    const struct device *dev = data->dev;
    struct ft_point raw[2] = {0};
    struct gesture_point area[2];
    struct gesture_out out;
    int r = read_frame(dev, raw);
    uint8_t n;
    uint8_t n_area = 0;
    uint16_t present = 0;
    int16_t strip_dy = 0;

    if (r < 0) {
        /* One failed read is not a lift: a fake lift would click or drop a
         * drag. Retry; only a chip that stays silent counts as nothing down
         * (which also lets go of a held tap). */
        if (data->last_n && ++data->errors < MAX_ERRORS) {
            k_work_reschedule(dwork, K_MSEC(CONFIG_NEXUS_TRACKPAD_POLL_MS));
            return;
        }
        n = 0;
    } else {
        data->errors = 0;
        n = r;
        if (!data->configured) {
            configure(dev);
        }
    }

    /* A ghost report (a crossing point, not a finger) is skipped, before it
     * can confuse the tracker: like a repeat, it carries nothing new. */
    if (ft6336_ghost(n, raw)) {
        LOG_DBG("ghost skipped: (%d,%d) (%d,%d)", raw[0].x, raw[0].y, raw[1].x, raw[1].y);
        k_work_reschedule(dwork, K_MSEC(CONFIG_NEXUS_TRACKPAD_POLL_MS));
        return;
    }

    /* The chip's own IDs can swap between two fingers side by side. */
    ft6336_track(&data->trk, n, raw);
    n = drop_palms(data, n, raw);

    /* The poll and the interrupt can both read before the chip has a new
     * report. Feeding that repeat in would be a zero step followed by a
     * double one, and acceleration would make the pointer lurch. */
    if (n && ft6336_same(n, raw, data->prev_n, data->prev)) {
        if (ui_activity() && !data->last_n) {
            data->waking = true;
        }
        k_work_reschedule(dwork, K_MSEC(CONFIG_NEXUS_TRACKPAD_POLL_MS));
        return;
    }
    memcpy(data->prev, raw, sizeof(raw));
    data->prev_n = n;

    /* Time since the last new frame, for acceleration: bounded, so a first
     * frame or two reports close together can't fling the pointer. */
    uint32_t now = k_uptime_get_32();
    uint32_t dt = CLAMP(now - data->last_t, 5, 30);

    data->last_t = now;

    /* Probe build only (CONFIG_NEXUS_TRACKPAD_LOG_LEVEL_DBG): every report,
     * with the chip's weight and area. Two fingers merged into one point
     * read as one finger with a larger area. */
    if (n) {
        LOG_DBG("n=%u  %u:(%d,%d) w%u a%u  %u:(%d,%d) w%u a%u", n, raw[0].id, raw[0].x, raw[0].y,
                raw[0].weight, raw[0].area, raw[1].id, raw[1].x, raw[1].y, raw[1].weight,
                raw[1].area);
    }

    /* A touch on a dark screen only lights it, as a phone's does: no click,
     * no pointer movement, until every finger lifts. */
    if (n && ui_activity() && !data->last_n) {
        data->waking = true;
    }
    if (data->waking) {
        data->last_n = n;
        if (n) {
            k_work_reschedule(dwork, K_MSEC(CONFIG_NEXUS_TRACKPAD_POLL_MS));
        } else {
            data->waking = false;
        }
        return;
    }

    if (n != data->last_n) {
        if (n && data->last_n) {
            data->flips++;
        }
        if (!n && data->last_n) {
            /* Many flips on a two-finger touch = the chip losing a finger. */
            LOG_INF("up: %u finger(s) at most, count changed %u time(s)", data->touch_max,
                    data->flips);
            data->touch_max = 0;
            data->flips = 0;
        }
        data->last_n = n;
    }
    data->touch_max = MAX(data->touch_max, n);

    for (int i = 0; i < n; i++) {
        const struct ft_point *p = &raw[i];

        present |= BIT(p->id);
        enum ui_zone z;

        if (!(data->present & BIT(p->id))) {
            data->zone[p->id] = zone_at(p->x, p->y);
            data->last_y[p->id] = data->start_y[p->id] = p->y;
            /* The chip's rate setting rides along: the boot log is gone by
             * the time a USB log is open. */
            LOG_INF("down: x=%d y=%d w%u a%u, %s, rate setting %u0 Hz", p->x, p->y, p->weight,
                    p->area, zone_name[data->zone[p->id]], data->rate);
            if (data->zone[p->id] == ZONE_STRIP) {
                data->strip_tap = true;
                data->strip_t = now;
            }
            if (data->zone[p->id] == ZONE_PANEL) {
                ui_panel_touch(p->id, UI_DOWN, p->x, p->y);
            }
        }
        z = data->zone[p->id];
        /* The strip and the corner take a finger only while it has been
         * alone all touch: once a second finger lands, it's a two-finger
         * gesture until every finger lifts, wherever they landed. A finger
         * on the control center or the shortcut pad never points; each
         * one goes there with its ID (the game pad takes two at once). */
        if (z == ZONE_PANEL) {
            ui_panel_touch(p->id, UI_MOVE, p->x, p->y);
        } else if (z == ZONE_PULL && data->touch_max == 1) {
            if (p->y - data->start_y[p->id] >= UI_PULL_OPEN) {
                ui_panel_show();
            }
        } else if (z == ZONE_PULL_DECK && data->touch_max == 1) {
            if (p->y - data->start_y[p->id] >= UI_PULL_OPEN) {
                ui_deck_show();
            }
        } else if (z == ZONE_STRIP && data->touch_max == 1) {
            strip_dy += p->y - data->last_y[p->id];
            if (abs(p->y - data->start_y[p->id]) > GESTURE_SLOP_PX) {
                data->strip_tap = false; /* it scrolls */
            }
        } else {
            area[n_area++] = (struct gesture_point){p->x, p->y, p->id};
        }
        /* Every frame, so a strip finger left alone again resumes without
         * a jump. */
        data->last_y[p->id] = p->y;
    }
    uint16_t lifted = data->present & ~present;

    data->present = present;

    /* A quick tap on the strip is a middle click (open a link in a new tab,
     * close a tab). Not if it moved, lingered, or a second finger came. */
    if (data->touch_max > 1) {
        data->strip_tap = false;
    }
    if (!n && data->strip_tap) {
        data->strip_tap = false;
        if (nexus_prefs.tap_to_click && now - data->strip_t < GESTURE_TAP_MS) {
            buttons(dev, GESTURE_BTN_MIDDLE, 1);
            buttons(dev, GESTURE_BTN_MIDDLE, 0);
        }
    }
    for (int id = 0; id < MAX_ID; id++) {
        if ((lifted & BIT(id)) && data->zone[id] == ZONE_PANEL) {
            ui_panel_touch(id, UI_UP, 0, 0);
        }
    }

    data->g.cfg.tap_to_click = nexus_prefs.tap_to_click; /* the Settings page can change it */
    gestures_update(&data->g, n_area, area, now, &out);

    /* Release before press: a double tap releases the held first click and
     * clicks again in the same frame. */
    buttons(dev, out.release, 0);
    buttons(dev, out.press, 1);

    int32_t pct = gain(data, out.step, dt);

    pace_catch_up(data, &out, !n);
    out.dx = steady_turn(out.dx, &data->turn_x, &data->dir_x);
    out.dy = steady_turn(out.dy, &data->turn_y, &data->dir_y);

    int16_t mx = pointer(out.dx, pct, &data->rem_x);
    int16_t my = pointer(out.dy, pct, &data->rem_y);

    /* Two-finger scroll, its glide, and the strip: same direction rule (as
     * the phone app), see gesture_scroll_dir. */
    int16_t pan, whl;

    gesture_scroll_dir(out.sx, out.sy + strip_dy,
                       nexus_prefs.natural, &pan, &whl);

    int16_t wy = wheel(whl, units_per_notch(false), &data->acc_sy);
    int16_t wx = wheel(pan, units_per_notch(true), &data->acc_sx);

    /* Pinch: whole notches only, so every host zooms one step per notch. */
    data->acc_zoom += out.zoom;
    int16_t notches = data->acc_zoom / CONFIG_NEXUS_TRACKPAD_ZOOM_PX;

    data->acc_zoom -= notches * CONFIG_NEXUS_TRACKPAD_ZOOM_PX;
    wy += notches * units_per_notch(false);

    /* Smooth motion evens out the chip's lumpy steps: each report goes two
     * thirds now, a third with the next (or a report's time later, if the
     * finger stops). Replayed strokes: speed change between reports p90 82%
     * -> 54%, for ~4.5 ms. */
    smooth_flush(data); /* the third held from the last report */
    if (nexus_smooth_motion && (mx || my)) {
        data->smooth_x = mx / 3;
        data->smooth_y = my / 3;
        mx -= data->smooth_x;
        my -= data->smooth_y;
        k_work_reschedule(&data->smooth_work, K_MSEC(CLAMP(dt + 4, 10, 34)));
    }
    add_rel(data, mx, my, wy, wx);

    buttons(dev, out.click, 1);
    buttons(dev, out.click, 0);

    /* The screen shows the mode and the strip while they're in use. */
    enum gesture_mode mode = gestures_mode(&data->g);
    bool strip_on = strip_dy != 0 || (data->strip_on && n == 1 && data->touch_max == 1);

    if (mode != data->mode) {
        data->mode = mode;
        ui_mode(mode);
    }
    if (strip_on != data->strip_on) {
        data->strip_on = strip_on;
        ui_strip(strip_on);
    }

    if (n) {
        k_work_reschedule(dwork, K_MSEC(CONFIG_NEXUS_TRACKPAD_POLL_MS));
        return;
    }
    data->rem_x = data->rem_y = 0;
    data->speed = 0;
    data->turn_x = data->turn_y = data->dir_x = data->dir_y = 0;
    if (mode == MODE_IDLE) {
        data->acc_sx = data->acc_sy = data->acc_zoom = 0;
    }
    if (out.wake_ms) {
        /* A tap's click is held, or a scroll is gliding: come back. A new
         * touch's interrupt reschedules sooner. */
        k_work_reschedule(dwork, K_MSEC(out.wake_ms));
    }
}

static void tp_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins) {
    struct tp_data *data = CONTAINER_OF(cb, struct tp_data, int_cb);

    k_work_reschedule(&data->work, K_NO_WAIT);
}

static int tp_init(const struct device *dev) {
    const struct tp_config *cfg = dev->config;
    struct tp_data *data = dev->data;
    const struct gesture_cfg gcfg = {
        .tap_to_click = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_TAP_TO_CLICK),
        .long_press_right = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_LONG_PRESS_RIGHT),
        .momentum = IS_ENABLED(CONFIG_NEXUS_TRACKPAD_MOMENTUM),
    };
    int err;

    if (!i2c_is_ready_dt(&cfg->bus) || !gpio_is_ready_dt(&cfg->int_gpio)) {
        LOG_ERR("I2C or GPIO not ready");
        return -ENODEV;
    }

    data->dev = dev;
    data->chip = -1;
    gestures_init(&data->g, &gcfg);
    k_work_init_delayable(&data->work, tp_work);
    k_work_init_delayable(&data->send_work, send_work_fn);
    k_work_init_delayable(&data->smooth_work, smooth_work_fn);
    dial_tp = data;

    if (cfg->reset_gpio.port) {
        err = gpio_pin_configure_dt(&cfg->reset_gpio, GPIO_OUTPUT_ACTIVE);
        if (err) {
            return err;
        }
        k_msleep(5);
        gpio_pin_set_dt(&cfg->reset_gpio, 0);
    }

    err = gpio_pin_configure_dt(&cfg->int_gpio, GPIO_INPUT);
    if (!err) {
        err = gpio_pin_interrupt_configure_dt(&cfg->int_gpio, GPIO_INT_EDGE_TO_ACTIVE);
    }
    if (err) {
        LOG_ERR("INT pin setup failed (%d)", err);
        return err;
    }
    gpio_init_callback(&data->int_cb, tp_isr, BIT(cfg->int_gpio.pin));
    gpio_add_callback(cfg->int_gpio.port, &data->int_cb);

    /* First read once the chip is out of reset (~300 ms): logs whether it answers. */
    k_work_schedule(&data->work, K_MSEC(300));
    return 0;
}

#define TP_INST(n)                                                                                 \
    static struct tp_data tp_data_##n;                                                             \
    static const struct tp_config tp_config_##n = {                                                \
        .bus = I2C_DT_SPEC_INST_GET(n),                                                            \
        .int_gpio = GPIO_DT_SPEC_INST_GET(n, int_gpios),                                           \
        .reset_gpio = GPIO_DT_SPEC_INST_GET_OR(n, reset_gpios, {0}),                               \
        .width = DT_INST_PROP(n, screen_width),                                                    \
        .height = DT_INST_PROP(n, screen_height),                                                  \
        .inverted_x = DT_INST_PROP(n, inverted_x),                                                 \
        .inverted_y = DT_INST_PROP(n, inverted_y),                                                 \
        .swapped = DT_INST_PROP(n, swapped_x_y),                                                   \
    };                                                                                             \
    DEVICE_DT_INST_DEFINE(n, tp_init, NULL, &tp_data_##n, &tp_config_##n, POST_KERNEL,             \
                          CONFIG_INPUT_INIT_PRIORITY, NULL);

DT_INST_FOREACH_STATUS_OKAY(TP_INST)
