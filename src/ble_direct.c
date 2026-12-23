/*
 * Bluetooth direct: chosen on the Output screen, the touchpad pairs with a
 * computer (or a TV) as a Bluetooth mouse and keyboard of its own (HID over
 * GATT, as ZMK's hog.c, with usb_direct.c's reports), beside its link to
 * the dongle. Five profiles, one computer each, one in use at a time.
 *
 * Each profile is a Bluetooth identity of its own (an address): profile p
 * is identity p + 1. ZMK's split code advertises only to the last bond on
 * the first identity, so a computer bonded there could take the dongle's
 * place; and with an address each, a computer only ever sees its own
 * profile advertise, so two never fight over the touchpad. (On the dongle a
 * second identity couldn't advertise while it scanned for the halves; the
 * touchpad never scans.)
 *
 * There is one advertiser. While this is chosen and its computer is not
 * connected, it advertises for it, so the dongle, if gone too, waits until
 * the computer is there; then the dongle gets its advertising back. The
 * Bluetooth editor's window, while open, goes first.
 *
 * Pairing: only on the profile in use while it has no computer (Just
 * Works, as a ZMK keyboard pairs; its own computer may pair again), and an
 * empty profile only advertises for two minutes after it is chosen
 * (BLE_DIRECT_CLOSED after): open to anyone
 * nearby, so not for long, and not on battery all day. Choosing it again
 * opens it again. Holding a profile's row on the Output screen forgets its
 * computer (ui.c).
 *
 * Advertising for its computer stays at 100-150 ms, as a ZMK keyboard's: a
 * paired computer or TV only listens in short bursts in the background, and
 * at 1 s (tried) a touchpad that had restarted was missed: it never
 * reconnected until paired again.
 *
 * ZMK's split peripheral takes every connection for the dongle's: after
 * this computer leaves it advertises to the dongle it still has. As
 * editor_ble.c does, that advertising is stopped.
 */
#include <errno.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zmk/split/bluetooth/uuid.h>

#include "ble_direct.h"
#include "editor_ble.h"
#include "host_info.h"
#include "ui.h"
#include "usb_direct.h"

LOG_MODULE_REGISTER(ble_direct, LOG_LEVEL_INF);

static struct {
    int prof;        /* the profile in use */
    int id;          /* its identity (prof + 1), -1 until made */
    bool on;         /* chosen */
    bool advertising, encrypted;
    int err;         /* the last advertising failure */
    int64_t open_until; /* an empty profile's pairing window */
    struct bt_conn *computer;
} b = {.id = -1};

/* --- HID over GATT ----------------------------------------------------------- */

struct report_ref {
    uint8_t id, type; /* type: 1 input, 3 feature */
} __packed;

/* usb_direct.c's input reports without their ID byte: keys, media, mouse. */
static struct input {
    uint8_t len;
    uint8_t body[9];
} inputs[3] = {{8}, {2}, {9}};

static const struct report_ref refs[] = {{1, 1}, {2, 1}, {3, 1}};
static const struct report_ref ref_res = {3, 3};
static const uint8_t hid_info[] = {0x11, 0x01, 0x00, 0x03}; /* HID 1.11, wake, connectable */

static ssize_t read_info(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
                         uint16_t len, uint16_t offset) {
    return bt_gatt_attr_read(conn, attr, buf, len, offset, hid_info, sizeof(hid_info));
}

static ssize_t read_map(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
                        uint16_t len, uint16_t offset) {
    return bt_gatt_attr_read(conn, attr, buf, len, offset, usb_direct_report_desc,
                             usb_direct_report_desc_len);
}

static ssize_t read_ref(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
                        uint16_t len, uint16_t offset) {
    return bt_gatt_attr_read(conn, attr, buf, len, offset, attr->user_data,
                             sizeof(struct report_ref));
}

static ssize_t read_input(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
                          uint16_t len, uint16_t offset) {
    const struct input *in = attr->user_data;

    return bt_gatt_attr_read(conn, attr, buf, len, offset, in->body, in->len);
}

/* The scroll resolution multiplier, as over USB. */
static ssize_t read_res(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
                        uint16_t len, uint16_t offset) {
    uint8_t res = usb_direct_res(OUT_BLE);

    return bt_gatt_attr_read(conn, attr, buf, len, offset, &res, sizeof(res));
}

static ssize_t write_res(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
                         uint16_t len, uint16_t offset, uint8_t flags) {
    if (offset || len != 1) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }
    usb_direct_set_res(OUT_BLE, *(const uint8_t *)buf);
    return len;
}

static ssize_t write_ctrl(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
                          uint16_t len, uint16_t offset, uint8_t flags) {
    return len; /* suspend, exit suspend: nothing to do */
}

static void ccc_changed(const struct bt_gatt_attr *attr, uint16_t value) {
    usb_direct_recheck(); /* listening now (or not) */
}

#define INPUT_REPORT(i)                                                                            \
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT, BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,           \
                           BT_GATT_PERM_READ_ENCRYPT, read_input, NULL, &inputs[i]),               \
        BT_GATT_CCC(ccc_changed, BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT),          \
        BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_ref, NULL,     \
                           (void *)&refs[i])

BT_GATT_SERVICE_DEFINE(
    hids_svc, BT_GATT_PRIMARY_SERVICE(BT_UUID_HIDS),
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_INFO, BT_GATT_CHRC_READ, BT_GATT_PERM_READ, read_info,
                           NULL, NULL),
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT_MAP, BT_GATT_CHRC_READ, BT_GATT_PERM_READ_ENCRYPT,
                           read_map, NULL, NULL),
    INPUT_REPORT(0), INPUT_REPORT(1), INPUT_REPORT(2),
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT,
                           BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                           BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT, read_res,
                           write_res, NULL),
    BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_ref, NULL,
                       (void *)&ref_res),
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_CTRL_POINT, BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                           BT_GATT_PERM_WRITE, NULL, write_ctrl, NULL));

/* The companion's lines (host_info_direct), as the dongle takes them: a write
 * holds any part of one. Its own UUIDs, so that no companion takes it for the
 * dongle. Named to come after every other service: a paired computer keeps the
 * handles it knows. */
static struct bt_uuid_128 host_svc_uuid = BT_UUID_INIT_128(
    BT_UUID_128_ENCODE(0x438c3e23, 0xd558, 0x48e9, 0xb52f, 0x12f300a5c396));
static struct bt_uuid_128 host_rx_uuid = BT_UUID_INIT_128(
    BT_UUID_128_ENCODE(0xcefe3bba, 0x4361, 0x425e, 0x932e, 0x6637fb5069f7));

static ssize_t host_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
                          uint16_t len, uint16_t offset, uint8_t flags) {
    if (conn != b.computer) {
        return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
    }
    host_info_direct(OUT_BLE, buf, len);
    return len;
}

BT_GATT_SERVICE_DEFINE(zz_nexus_host_svc, BT_GATT_PRIMARY_SERVICE(&host_svc_uuid),
                       BT_GATT_CHARACTERISTIC(&host_rx_uuid.uuid, BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                                              BT_GATT_PERM_WRITE_ENCRYPT, NULL, host_write, NULL));

/* Input report i's value: after the service, two of info and the map, four
 * attributes each (declaration, value, CCC, reference). */
#define INPUT_ATTR(i) (&hids_svc.attrs[6 + 4 * (i)])

/* b.computer is read once here, and wherever the UI or a key's thread uses it:
 * the Bluetooth thread clears it the moment the computer leaves, also between
 * two reads. Zephyr answers for a connection that has just ended; for NULL it
 * faults. */
static bool ready(struct bt_conn *c) {
    return c && b.encrypted && bt_gatt_is_subscribed(c, INPUT_ATTR(2), BT_GATT_CCC_NOTIFY);
}

bool ble_direct_ready(void) {
    return ready(b.computer);
}

int ble_direct_send(const uint8_t *report, size_t len) {
    struct bt_conn *c = b.computer;
    int i = report[0] - 1;

    if (i < 0 || i >= (int)ARRAY_SIZE(inputs) || len - 1 != inputs[i].len || !ready(c)) {
        return -ENODEV;
    }
    memcpy(inputs[i].body, report + 1, len - 1);
    return bt_gatt_notify(c, INPUT_ATTR(i), report + 1, len - 1);
}

/* --- pairing ------------------------------------------------------------------- */

static void count_bond(const struct bt_bond_info *info, void *n) {
    (*(int *)n)++;
}

bool ble_direct_paired(int profile) {
    int n = 0;

    bt_foreach_bond(profile + 1, count_bond, &n);
    return n > 0;
}

static bool paired(void) {
    return ble_direct_paired(b.prof);
}

bool ble_direct_may_pair(struct bt_conn *conn) {
    struct bt_conn_info info;

    if (bt_conn_get_info(conn, &info) || info.id == BT_ID_DEFAULT) {
        return true; /* the dongle's identity: ZMK's own pairing */
    }
    if (!b.on || info.id != b.id) {
        return false;
    }
    /* Empty, or its own computer pairing again (Android TVs do), as ZMK lets
     * it (with CONFIG_BT_SMP_ALLOW_UNAUTH_OVERWRITE). */
    return !paired() || bt_addr_le_is_bonded(info.id, info.le.dst);
}

/* --- advertising ---------------------------------------------------------------- */

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA_BYTES(BT_DATA_GAP_APPEARANCE, 0xC2, 0x03), /* a mouse */
    BT_DATA_BYTES(BT_DATA_UUID16_ALL, 0x12, 0x18),     /* HID */
};

static const struct bt_data sd[] = {
    BT_DATA(BT_DATA_NAME_COMPLETE, "NEXUS Touchpad", 14),
};

/* ZMK's own advertising for the dongle (split/bluetooth/peripheral.c),
 * after ours stopped it: to its bonded dongle, or to any. */
static const struct bt_data dongle_ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA_BYTES(BT_DATA_UUID16_SOME, 0x0f, 0x18),
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, ZMK_SPLIT_BT_SERVICE_UUID),
};

static void last_bond(const struct bt_bond_info *info, void *addr) {
    bt_addr_le_copy(addr, &info->addr);
}

static void dongle_advertising(void) {
    bt_addr_le_t addr = bt_addr_le_none;

    if (editor_ble_dongle_up()) {
        return;
    }
    bt_foreach_bond(BT_ID_DEFAULT, last_bond, &addr);
    if (bt_addr_le_cmp(&addr, BT_ADDR_LE_NONE)) {
        bt_le_adv_start(BT_LE_ADV_CONN_DIR_LOW_DUTY(&addr), NULL, 0, NULL, 0);
    } else {
        bt_le_adv_start(BT_LE_ADV_CONN_FAST_2, dongle_ad, ARRAY_SIZE(dongle_ad), NULL, 0);
    }
}

/* Make identities up to id once each (Zephyr keeps them with the bonds):
 * they come in order, so a profile's identity is always the same one. */
static int make_identity(int id) {
    bt_addr_le_t addrs[CONFIG_BT_ID_MAX];
    size_t n = ARRAY_SIZE(addrs);

    bt_id_get(addrs, &n);
    while ((int)n <= id) {
        int made = bt_id_create(NULL, NULL);

        if (made < 0) {
            return made;
        }
        n = made + 1;
    }
    return id;
}

static void update_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(update, update_fn);

#define OPEN_MS 120000

/* Chosen (again): an empty profile's window opens. */
static void fresh(void) {
    b.open_until = k_uptime_get() + OPEN_MS;
}

/* Advertise for the computer while that is wanted; again every few
 * seconds, in case another stopped ours (ZMK's, the editor's). */
static void update_fn(struct k_work *w) {
    if (b.on && b.id != b.prof + 1) {
        if (!bt_is_ready()) {
            k_work_reschedule(&update, K_SECONDS(1));
            return;
        }
        int id = make_identity(b.prof + 1);

        if (id < 0) {
            LOG_ERR("no identity of its own (%d)", id);
            b.err = id;
            ui_status_changed();
            return;
        }
        b.id = id;
    }
    int64_t now = k_uptime_get();
    bool waiting = b.on && b.id >= 0 && !b.computer && (paired() || now < b.open_until);
    bool want = waiting && editor_ble_state() == EDITOR_BLE_OFF;

    if (want) {
        struct bt_le_adv_param param = *BT_LE_ADV_CONN_FAST_2;
        int err;

        param.id = b.id;
        bt_le_adv_stop(); /* whatever runs: ZMK's for the dongle, or ours */
        err = bt_le_adv_start(&param, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
        if (err != b.err) {
            LOG_INF("advertising for the computer: %d", err);
        }
        b.advertising = !err;
        b.err = err;
    } else if (b.advertising) {
        bt_le_adv_stop();
        b.advertising = false;
        dongle_advertising();
    }
    if (waiting) { /* again soon: the window shuts, or the editor's closed */
        k_work_reschedule(&update, K_SECONDS(want ? 10 : 2));
    }
    ui_status_changed();
}

void ble_direct_enable(bool on) {
    struct bt_conn *c = b.computer;

    if (on == b.on) {
        return;
    }
    b.on = on;
    b.err = 0;
    fresh();
    if (!on && c) {
        bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    }
    /* At boot it comes from the settings, before Bluetooth is ready. */
    k_work_reschedule(&update, K_MSEC(on ? 500 : 0));
}

void ble_direct_set_profile(int profile) {
    struct bt_conn *c = b.computer;

    if (profile < 0 || profile >= BLE_DIRECT_PROFILES) {
        return;
    }
    fresh();
    if (profile == b.prof) { /* chosen again: its window opens again */
        if (b.on) {
            k_work_reschedule(&update, K_NO_WAIT);
        }
        return;
    }
    b.prof = profile;
    b.id = -1; /* its identity, made if new, at the update */
    b.err = 0;
    if (c) {
        bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    }
    if (b.on) {
        b.advertising = false; /* the old profile's: the update restarts it as this one */
        k_work_reschedule(&update, K_MSEC(100));
    }
}

int ble_direct_profile(void) {
    return b.prof;
}

void ble_direct_forget(int profile) {
    if (profile < 0 || profile >= BLE_DIRECT_PROFILES) {
        return;
    }
    LOG_INF("forgetting BT %d's computer", profile + 1);
    bt_unpair(profile + 1, NULL); /* drops its link too */
    if (b.on && profile == b.prof) {
        fresh(); /* open for the next one */
        k_work_reschedule(&update, K_MSEC(300));
    }
}

enum ble_direct_state ble_direct_state(void) {
    if (!b.on) {
        return BLE_DIRECT_OFF;
    }
    if (b.computer && b.encrypted) {
        return BLE_DIRECT_CONNECTED;
    }
    if (b.err && !b.advertising) {
        return BLE_DIRECT_FAILED;
    }
    if (paired()) {
        return BLE_DIRECT_WAITING;
    }
    return k_uptime_get() < b.open_until ? BLE_DIRECT_PAIRING : BLE_DIRECT_CLOSED;
}

int ble_direct_error(void) {
    return b.err;
}

/* --- connections ------------------------------------------------------------------ */

/* After the computer has gone: ZMK, taking it for the dongle's link, now
 * advertises to the dongle; stop that if the dongle is still here, then
 * ours (if wanted). Twice: ZMK's fast advertising gives way to a slow one
 * after 1.28 s. */
static void after_computer_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(after_computer, after_computer_fn);
static bool after_again;

static void after_computer_fn(struct k_work *w) {
    if (editor_ble_dongle_up() && editor_ble_state() == EDITOR_BLE_OFF) {
        bt_le_adv_stop();
        b.advertising = false;
    }
    update_fn(NULL);
    if (after_again) {
        after_again = false;
        k_work_reschedule(&after_computer, K_MSEC(1200));
    }
}

/* As a ZMK keyboard: the computer encrypts by itself (with its keys, or
 * pairing when it reads the encrypted map). With a security request at once
 * a Realme TV (Android) never reconnected until forgotten: Android may pair
 * again on one, which a taken profile refused. Asked only if it hasn't
 * encrypted after 2 s. */
static void secure_fn(struct k_work *w) {
    if (b.computer && !b.encrypted) {
        bt_conn_set_security(b.computer, BT_SECURITY_L2);
    }
}
static K_WORK_DELAYABLE_DEFINE(secure, secure_fn);

static void on_connected(struct bt_conn *conn, uint8_t err) {
    struct bt_conn_info info;

    if (err || bt_conn_get_info(conn, &info) || info.id == BT_ID_DEFAULT ||
        info.role != BT_CONN_ROLE_PERIPHERAL) {
        return; /* the dongle's, or the editor's */
    }
    b.advertising = false; /* a connection ends connectable advertising */
    if (!b.on || b.computer || info.id != b.id) { /* late, for a profile left behind */
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        return;
    }
    b.computer = bt_conn_ref(conn);
    b.encrypted = false;
    k_work_cancel_delayable(&update);
    k_work_reschedule(&secure, K_SECONDS(2));
    dongle_advertising(); /* the dongle's turn, if gone */
    ui_status_changed();
    LOG_INF("a computer connected");
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason) {
    if (conn != b.computer) {
        return;
    }
    bt_conn_unref(b.computer);
    b.computer = NULL;
    b.encrypted = false;
    usb_direct_recheck();
    after_again = true;
    k_work_reschedule(&after_computer, K_MSEC(300));
    LOG_INF("the computer left (reason 0x%02x)", reason);
}

static void on_security(struct bt_conn *conn, bt_security_t level, enum bt_security_err err) {
    if (conn != b.computer) {
        return;
    }
    b.encrypted = !err && level >= BT_SECURITY_L2;
    if (err) {
        LOG_WRN("the computer couldn't pair or encrypt (%d)", err);
    }
    usb_direct_recheck();
    ui_status_changed();
}

BT_CONN_CB_DEFINE(ble_direct_conn_cb) = {
    .connected = on_connected,
    .disconnected = on_disconnected,
    .security_changed = on_security,
};
