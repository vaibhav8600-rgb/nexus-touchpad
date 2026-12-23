/*
 * USB direct: one firmware, with or without the dongle. As the dongle's
 * peripheral the touchpad can't talk to a computer itself (ZMK builds no
 * HID for a split peripheral), so this is a small USB mouse and keyboard of
 * its own, beside the editor's serial port.
 *
 * It listens to the same input events the dongle gets (movement, wheels,
 * buttons, the pinch's Ctrl, the shortcut pad's key lanes, the game pad)
 * and only sends them while it is in charge (st.out): over USB while
 * plugged into a computer and either chosen (the Output screen) or no dongle
 * connected; over Bluetooth (ble_direct.c) while chosen and its paired
 * computer is connected. Then the dongle's link stays up (the halves never
 * notice) but gets nothing: ip_usb_gate.c stops the touchpad's events on
 * their way to it. Chosen Dongle, the dongle comes first: plugged in to
 * charge beside it, this sends nothing. Whenever a link stops being in
 * charge, everything held on it is let go first.
 */
#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/class/usb_hid.h>
#include <zephyr/usb/usb_device.h>

#include <dt-bindings/zmk/keys.h>
#include <zmk/event_manager.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/split/bluetooth/peripheral.h>

#include "deck.h"
#include "editor_ble.h"
#include "gamepad.h"
#include "host_info.h"
#include "ui.h"
#include "ble_direct.h"
#include "usb_direct.h"

LOG_MODULE_REGISTER(usb_direct, LOG_LEVEL_INF);

enum { ID_KEYS = 1, ID_MEDIA = 2, ID_MOUSE = 3, ID_HOST = 4 };

/* The companion's lines come in reports of this much text, NULs to the end
 * (host_info_direct), over the control endpoint: with the ID one packet. */
#define HOST_REPORT 63
#define HOST_DESC_LEN 28

/* Keyboard, media keys and mouse, as ZMK's own (app/include/zmk/hid.h), so
 * every computer treats it as it treats the dongle. The mouse's wheels go
 * in 1/16 notch when the computer sets the resolution multiplier (Windows,
 * Linux): smooth scrolling. Items Zephyr has no macro for are raw bytes.
 * Bluetooth's report map too (ble_direct.c), without the last collection: that
 * is for the companion's lines, a device of its own that any program may open
 * (the editor keeps the serial port), and there they have a service. Its
 * feature report is 1 while the input goes to USB: when to talk. */
const uint8_t usb_direct_report_desc[] = {
    HID_USAGE_PAGE(HID_USAGE_GEN_DESKTOP),
    HID_USAGE(HID_USAGE_GEN_DESKTOP_KEYBOARD),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_REPORT_ID(ID_KEYS),
    HID_USAGE_PAGE(HID_USAGE_GEN_KEYBOARD),
    HID_USAGE_MIN8(0xE0), /* the 8 modifiers, a bit each */
    HID_USAGE_MAX8(0xE7),
    HID_LOGICAL_MIN8(0),
    HID_LOGICAL_MAX8(1),
    HID_REPORT_SIZE(1),
    HID_REPORT_COUNT(8),
    HID_INPUT(0x02),
    HID_REPORT_SIZE(8), /* reserved */
    HID_REPORT_COUNT(1),
    HID_INPUT(0x01),
    HID_USAGE_MIN8(0), /* six keys */
    HID_USAGE_MAX8(0xFF),
    HID_LOGICAL_MAX16(0xFF, 0x00),
    HID_REPORT_COUNT(6),
    HID_INPUT(0x00),
    HID_END_COLLECTION,

    HID_USAGE_PAGE(0x0C), /* consumer: play, volume, ... */
    HID_USAGE(0x01),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_REPORT_ID(ID_MEDIA),
    HID_LOGICAL_MIN8(0),
    HID_LOGICAL_MAX16(0xFF, 0x0F),
    HID_USAGE_MIN8(0),
    HID_USAGE_MAX16(0xFF, 0x0F),
    HID_REPORT_SIZE(16),
    HID_REPORT_COUNT(1),
    HID_INPUT(0x00),
    HID_END_COLLECTION,

    HID_USAGE_PAGE(HID_USAGE_GEN_DESKTOP),
    HID_USAGE(HID_USAGE_GEN_DESKTOP_MOUSE),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_REPORT_ID(ID_MOUSE),
    HID_USAGE(HID_USAGE_GEN_DESKTOP_POINTER),
    HID_COLLECTION(HID_COLLECTION_PHYSICAL),
    HID_USAGE_PAGE(HID_USAGE_GEN_BUTTON),
    HID_USAGE_MIN8(1),
    HID_USAGE_MAX8(5),
    HID_LOGICAL_MIN8(0),
    HID_LOGICAL_MAX8(1),
    HID_REPORT_SIZE(1),
    HID_REPORT_COUNT(5),
    HID_INPUT(0x02),
    HID_REPORT_SIZE(3),
    HID_REPORT_COUNT(1),
    HID_INPUT(0x01),
    HID_USAGE_PAGE(HID_USAGE_GEN_DESKTOP),
    HID_USAGE(HID_USAGE_GEN_DESKTOP_X),
    HID_USAGE(HID_USAGE_GEN_DESKTOP_Y),
    HID_LOGICAL_MIN16(0x00, 0x80),
    HID_LOGICAL_MAX16(0xFF, 0x7F),
    HID_REPORT_SIZE(16),
    HID_REPORT_COUNT(2),
    HID_INPUT(0x06),
    HID_COLLECTION(HID_COLLECTION_LOGICAL),
    HID_USAGE(0x48), /* resolution multiplier, for the wheel */
    HID_LOGICAL_MIN8(0),
    HID_LOGICAL_MAX8(15),
    0x35, 0x01, /* physical min 1 */
    0x45, 0x10, /* physical max 16 */
    HID_REPORT_SIZE(4),
    HID_REPORT_COUNT(1),
    0xA4, /* push */
    HID_FEATURE(0x02),
    HID_USAGE(HID_USAGE_GEN_DESKTOP_WHEEL),
    HID_LOGICAL_MIN16(0x00, 0x80),
    HID_LOGICAL_MAX16(0xFF, 0x7F),
    0x35, 0x00, /* physical min 0 */
    0x45, 0x00, /* physical max 0 */
    HID_REPORT_SIZE(16),
    HID_REPORT_COUNT(1),
    HID_INPUT(0x06),
    HID_END_COLLECTION,
    HID_COLLECTION(HID_COLLECTION_LOGICAL),
    HID_USAGE(0x48), /* resolution multiplier, for AC Pan */
    0xB4,            /* pop */
    HID_FEATURE(0x02),
    HID_USAGE_PAGE(0x0C),
    0x0A, 0x38, 0x02, /* usage AC Pan (0x238): sideways scroll */
    HID_LOGICAL_MIN16(0x00, 0x80),
    HID_LOGICAL_MAX16(0xFF, 0x7F),
    0x35, 0x00,
    0x45, 0x00,
    HID_REPORT_SIZE(16),
    HID_REPORT_COUNT(1),
    HID_INPUT(0x06),
    HID_END_COLLECTION,
    HID_END_COLLECTION,
    HID_END_COLLECTION,
    /* HOST_DESC_LEN from here */
    0x06, 0x4E, 0xFF, /* usage page: vendor's, 0xFF4E */
    HID_USAGE(0x01),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_REPORT_ID(ID_HOST),
    HID_USAGE(0x02),
    HID_LOGICAL_MIN8(0),
    HID_LOGICAL_MAX8(0x7F),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(HOST_REPORT),
    HID_OUTPUT(0x02),
    HID_USAGE(0x03),
    HID_REPORT_COUNT(1),
    HID_FEATURE(0x02),
    HID_END_COLLECTION,
};

const size_t usb_direct_report_desc_len = sizeof(usb_direct_report_desc) - HOST_DESC_LEN;

struct keys_report {
    uint8_t id, mods, reserved, keys[6];
} __packed;

struct media_report {
    uint8_t id;
    uint16_t usage;
} __packed;

struct mouse_report {
    uint8_t id, buttons;
    int16_t x, y, wheel, pan;
} __packed;

/* What the shortcut pad's game pad presses on its own: arrows, X, Z, ... */
#define PAD_KEY(name, label, act, key) key,
static const uint32_t pad_keys[] = {PAD_BUTTONS(PAD_KEY)};
#undef PAD_KEY

#define UNITS CONFIG_NEXUS_TRACKPAD_WHEEL_UNITS /* the trackpad's wheel steps a notch */

static const struct device *hid;
static K_SEM_DEFINE(in_ready, 1, 1);
static K_MUTEX_DEFINE(lock);

static struct {
    bool powered;               /* VBUS: a computer or a charger */
    bool configured, suspended; /* USB's state */
    enum nexus_out choice;      /* chosen on the Output screen */
    enum nexus_out out;         /* in charge now */
    uint32_t lane[NEXUS_LANES]; /* the shortcut pad's keys: a HID usage each, or 0 */
    bool pad[PAD_COUNT];        /* game pad buttons held */
    bool ctrl;                  /* the pinch's Ctrl (INPUT_BTN_5) */
    uint8_t buttons;            /* left, right, middle */
    int32_t x, y;               /* movement not sent yet */
    int32_t wheel, pan;         /* scroll not sent yet, in UNITS x the host's multiplier */
    uint8_t res[OUT_COUNT];     /* each host's multipliers - 1: wheel low nibble, pan high */
    struct keys_report keys;    /* as last sent */
    uint16_t media;
    uint8_t sent_buttons;
} st = {.keys = {.id = ID_KEYS}};

static bool dongle_up(void) {
#if IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE)
    return editor_ble_dongle_up(); /* ZMK's own flag is wrong after the editor's link */
#else
    return zmk_split_bt_peripheral_is_connected();
#endif
}

enum nexus_out usb_direct_out(void) {
    return st.out;
}

enum nexus_out usb_direct_choice(void) {
    return st.choice;
}

bool usb_direct_plugged(void) {
    return st.configured;
}

bool usb_direct_powered(void) {
    return st.powered || st.configured;
}

/* --- reports --------------------------------------------------------------- */

static int send(const void *report, size_t len) {
    if (st.out == OUT_BLE) {
        return ble_direct_send(report, len);
    }
    if (!st.configured || st.suspended) {
        return -ENODEV;
    }
    k_sem_take(&in_ready, K_MSEC(30)); /* the last one went (ZMK waits as long) */
    int err = hid_int_ep_write(hid, report, len, NULL);

    if (err) {
        k_sem_give(&in_ready);
    }
    return err;
}

static void add_key(struct keys_report *r, uint32_t usage) {
    uint16_t id = usage & 0xFFFF;

    if ((usage >> 16) != 0x07 || !id) {
        return;
    }
    if (id >= 0xE0 && id <= 0xE7) {
        r->mods |= BIT(id - 0xE0);
        return;
    }
    for (size_t i = 0; i < ARRAY_SIZE(r->keys); i++) {
        if (r->keys[i] == id) {
            return;
        }
        if (!r->keys[i]) {
            r->keys[i] = id;
            return;
        }
    }
}

static void retry_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(retry, retry_fn);

/* A report that didn't go (Bluetooth's buffers full, USB still busy) is
 * tried again soon, not only at the next event: a key's release that never
 * went would otherwise hold it down, repeating on the host. Not while the
 * link is down (-ENODEV): it is let go of when it goes anyway. */
static void sent(int err) {
    if (err && err != -ENODEV) {
        k_work_reschedule(&retry, K_MSEC(5));
    }
}

/* Send what changed since the last time. Movement that doesn't go waits
 * for the next try (it is only taken off once sent), unless there is no
 * computer to take it. */
static void flush(void) {
    struct keys_report k = {.id = ID_KEYS, .mods = st.ctrl ? BIT(0) : 0};
    uint16_t media = 0;

    for (int i = 0; i < NEXUS_LANES; i++) {
        add_key(&k, st.lane[i]);
        if ((st.lane[i] >> 16) == 0x0C && !media) {
            media = st.lane[i] & 0xFFFF;
        }
    }
    for (int b = 0; b < PAD_COUNT; b++) {
        if (st.pad[b]) {
            add_key(&k, pad_keys[b] & 0xFFFFFF); /* the usage, not ZMK's mod bits */
        }
    }
    if (memcmp(&k, &st.keys, sizeof(k))) {
        int err = send(&k, sizeof(k));

        if (!err) {
            st.keys = k;
        }
        sent(err);
    }
    if (media != st.media) {
        struct media_report m = {ID_MEDIA, media};
        int err = send(&m, sizeof(m));

        if (!err) {
            st.media = media;
        }
        sent(err);
    }

    struct mouse_report r = {
        .id = ID_MOUSE,
        .buttons = st.buttons,
        .x = CLAMP(st.x, -INT16_MAX, INT16_MAX),
        .y = CLAMP(st.y, -INT16_MAX, INT16_MAX),
        .wheel = CLAMP(st.wheel / UNITS, -INT16_MAX, INT16_MAX),
        .pan = CLAMP(st.pan / UNITS, -INT16_MAX, INT16_MAX),
    };

    if (r.x || r.y || r.wheel || r.pan || r.buttons != st.sent_buttons) {
        int err = send(&r, sizeof(r));

        if (!err) {
            st.x -= r.x;
            st.y -= r.y;
            st.wheel -= r.wheel * UNITS;
            st.pan -= r.pan * UNITS;
            st.sent_buttons = r.buttons;
        } else if (err == -ENODEV) {
            /* The computer sleeps: kept, it would all come at once at wake. */
            st.x = st.y = st.wheel = st.pan = 0;
        }
        sent(err);
    }
}

static void retry_fn(struct k_work *w) {
    ARG_UNUSED(w);
    k_mutex_lock(&lock, K_FOREVER);
    if (st.out != OUT_DONGLE) {
        flush();
    }
    k_mutex_unlock(&lock);
}

/* Nothing held on this computer any more: before another link takes over. */
static void let_go(void) {
    memset(st.lane, 0, sizeof(st.lane));
    memset(st.pad, 0, sizeof(st.pad));
    st.ctrl = false;
    st.buttons = 0;
    st.x = st.y = st.wheel = st.pan = 0;
    flush();
}

/* --- input --------------------------------------------------------------------- */

/* The host's multiplier for the wheel (pan: true), 1 to 16. */
static int mult(bool pan) {
    return ((st.res[st.out] >> (pan ? 4 : 0)) & 0x0F) + 1;
}

static void take(const struct input_event *e) {
    if (e->type == INPUT_EV_REL) {
        switch (e->code) {
        case INPUT_REL_X:
            st.x += e->value;
            break;
        case INPUT_REL_Y:
            st.y += e->value;
            break;
        case INPUT_REL_WHEEL: /* 1/UNITS notch in, 1/multiplier notch out */
            st.wheel += e->value * mult(false);
            break;
        case INPUT_REL_HWHEEL:
            st.pan += e->value * mult(true);
            break;
        }
        return;
    }
    if (e->type != INPUT_EV_KEY) {
        return;
    }
    if (e->code >= NEXUS_LANE_CODE && e->code < NEXUS_LANE_CODE + NEXUS_LANES) {
        st.lane[e->code - NEXUS_LANE_CODE] = e->value;
    } else if (e->code >= PAD_CODE_BASE && e->code < PAD_CODE_BASE + PAD_COUNT) {
        st.pad[e->code - PAD_CODE_BASE] = e->value;
    } else if (e->code == INPUT_BTN_5) {
        st.ctrl = e->value;
    } else if (e->code >= INPUT_BTN_0 && e->code <= INPUT_BTN_2) {
        WRITE_BIT(st.buttons, e->code - INPUT_BTN_0, e->value);
    }
}

static void on_input(struct input_event *e, void *user_data) {
    ARG_UNUSED(user_data);
    k_mutex_lock(&lock, K_FOREVER);
    take(e); /* kept while the dongle has it too: a key let go later lets go here */
    if (st.out == OUT_DONGLE) {
        st.x = st.y = st.wheel = st.pan = 0;
    } else if (e->sync) {
        flush();
    }
    k_mutex_unlock(&lock);
}

INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(DT_NODELABEL(touch)), on_input, NULL);

/* --- who is in charge -------------------------------------------------------- */

static void recheck_fn(struct k_work *w) {
    ARG_UNUSED(w);
    static const char *const names[] = {"the dongle", "USB", "Bluetooth"};

    k_mutex_lock(&lock, K_FOREVER);
    enum nexus_out now = st.choice == OUT_BLE && ble_direct_ready() ? OUT_BLE
                         : st.configured && (st.choice == OUT_USB || !dongle_up()) ? OUT_USB
                                                                                    : OUT_DONGLE;
    enum nexus_out was = st.out;

    if (now != was && was != OUT_DONGLE) {
        let_go(); /* on the link that is going */
    }
    st.out = now;
    k_mutex_unlock(&lock);
    if (now != was) {
        LOG_INF("output: %s", names[now]);
        host_info_switch();
        ui_status_changed();
    }
}

/* Later, not at once: the dongle's link state settles in a moment (ZMK's
 * event can come before editor_ble.c has seen the link). */
static K_WORK_DELAYABLE_DEFINE(recheck, recheck_fn);

/* Bluetooth starts before (it is only in charge once its computer is
 * there) and stops after: anything held there is let go first. */
void usb_direct_choose(enum nexus_out choice) {
    st.choice = choice;
    if (choice == OUT_BLE) {
        ble_direct_enable(true);
    }
    recheck_fn(NULL); /* at once: the tile shows the result */
    if (choice != OUT_BLE) {
        ble_direct_enable(false);
    }
}

void usb_direct_recheck(void) {
    k_work_reschedule(&recheck, K_MSEC(20));
}

uint8_t usb_direct_res(enum nexus_out out) {
    return st.res[out];
}

void usb_direct_set_res(enum nexus_out out, uint8_t res) {
    k_mutex_lock(&lock, K_FOREVER);
    st.res[out] = res;
    st.wheel = st.pan = 0; /* counted at the old multiplier */
    k_mutex_unlock(&lock);
    LOG_INF("%s: scroll in 1/%d notch", out == OUT_BLE ? "Bluetooth" : "USB", (res & 0x0F) + 1);
}

void usb_direct_status(enum usb_dc_status_code status, const uint8_t *param) {
    bool powered = usb_direct_powered();

    ARG_UNUSED(param);
    switch (status) {
    case USB_DC_CONNECTED: /* VBUS came */
        st.powered = true;
        break;
    case USB_DC_CONFIGURED:
        st.configured = true;
        st.suspended = false;
        break;
    case USB_DC_RESUME:
        st.suspended = false;
        k_work_reschedule(&retry, K_MSEC(50)); /* a key let go while it slept */
        break;
    case USB_DC_SUSPEND: /* the computer sleeps: nothing goes, nothing hangs */
        st.suspended = true;
        break;
    case USB_DC_DISCONNECTED: /* VBUS went */
        st.powered = false;
        st.configured = false;
        break;
    case USB_DC_RESET:
    case USB_DC_ERROR:
        st.configured = false;
        break;
    default:
        return;
    }
    if (powered != usb_direct_powered()) {
        ui_status_changed(); /* the battery's "Plugged in" */
    }
    k_work_reschedule(&recheck, K_MSEC(50));
}

static int dongle_changed(const zmk_event_t *eh) {
    ARG_UNUSED(eh);
    k_work_reschedule(&recheck, K_MSEC(50));
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(usb_direct, dongle_changed);
ZMK_SUBSCRIPTION(usb_direct, zmk_split_peripheral_status_changed);

/* --- USB HID --------------------------------------------------------------------- */

static void in_ready_cb(const struct device *dev) {
    ARG_UNUSED(dev);
    k_sem_give(&in_ready);
}

#define OUTPUT 0x0200 /* wValue: report type in the high byte, ID in the low */
#define FEATURE 0x0300

static int get_report(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                      uint8_t **data) {
    static uint8_t res[2];

    ARG_UNUSED(dev);
    if (setup->wValue == (FEATURE | ID_MOUSE)) {
        res[1] = st.res[OUT_USB];
    } else if (setup->wValue == (FEATURE | ID_HOST)) {
        res[1] = st.out == OUT_USB;
    } else {
        return -ENOTSUP;
    }
    res[0] = setup->wValue & 0xFF;
    *data = res;
    *len = sizeof(res);
    return 0;
}

static int set_report(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                      uint8_t **data) {
    ARG_UNUSED(dev);
    if (setup->wValue == (OUTPUT | ID_HOST) && *len > 1 && *len <= 1 + HOST_REPORT) {
        host_info_direct(OUT_USB, (const char *)*data + 1, *len - 1);
        return 0;
    }
    if (setup->wValue != (FEATURE | ID_MOUSE) || *len != 2) {
        return -ENOTSUP;
    }
    usb_direct_set_res(OUT_USB, (*data)[1]);
    return 0;
}

static const struct hid_ops ops = {
    .int_in_ready = in_ready_cb,
    .get_report = get_report,
    .set_report = set_report,
};

/* Before deck.c starts USB (APPLICATION 90): the interface must be there. */
static int usb_direct_init(void) {
    hid = device_get_binding("HID_0");
    if (!hid) {
        LOG_ERR("no HID_0");
        return 0;
    }
    usb_hid_register_device(hid, usb_direct_report_desc, sizeof(usb_direct_report_desc), &ops);
    usb_hid_init(hid);
    return 0;
}

SYS_INIT(usb_direct_init, APPLICATION, 80);
