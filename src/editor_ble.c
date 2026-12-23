/*
 * The shortcut editor over Bluetooth, for a touchpad that is the NEXUS
 * dongle's peripheral: Anastasia UI connects straight to it, beside the
 * dongle's link, and speaks deck.c's line protocol.
 *
 * Only when asked on the glass (Settings > Edit from PC): it advertises for
 * two minutes and shows a 6-digit code; the computer's first line must be
 * "A <code>" (three wrong and it closes), and nothing else is answered until
 * then. One computer at a time; two idle minutes close it. A computer that
 * connects and leaves without unlocking doesn't end the window: it goes on
 * advertising for the rest of its two minutes. That is Windows' doing on a
 * laptop this touchpad was once paired with on its own (the same address):
 * it connects by itself, fails to encrypt with a key the touchpad no longer
 * has, and drops, within seconds; the screen then says to forget the
 * touchpad there (editor_ble_old_pairing). The computer may
 * never pair: a bond would make ZMK's split code advertise to it instead of
 * the dongle (it advertises to whatever is bonded). So the link is not
 * encrypted: the code keeps others out, not out of earshot.
 *
 * ZMK's split peripheral assumes its one connection is the dongle's. Two
 * things follow, both put right here:
 *  - the computer leaving reads as "disconnected" (the screen's dongle
 *    status) and makes ZMK advertise to the dongle it is still connected to:
 *    that advertising is stopped, and "connected" raised again;
 *  - the dongle leaving while the window is open: the window closes first,
 *    so ZMK's advertising to get it back can start.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>

#include <zmk/events/split_peripheral_status_changed.h>

#include "ble_direct.h"
#include "deck.h"
#include "editor_ble.h"
#include "ui.h"

LOG_MODULE_REGISTER(editor_ble, LOG_LEVEL_INF);

#define WINDOW_MS 120000
#define WINDOW K_MSEC(WINDOW_MS) /* waiting for a computer */
#define IDLE K_SECONDS(120)   /* a connected computer saying nothing */
#define TRIES 3               /* wrong codes before it closes */

/* 6e584e00-... "nX N": the service, the computer's lines in, the answers out. */
#define UUID_SVC BT_UUID_128_ENCODE(0x6e584e00, 0x1c6f, 0x4a8b, 0x9a3e, 0x4e4558555300)
#define UUID_RX BT_UUID_128_ENCODE(0x6e584e01, 0x1c6f, 0x4a8b, 0x9a3e, 0x4e4558555300)
#define UUID_TX BT_UUID_128_ENCODE(0x6e584e02, 0x1c6f, 0x4a8b, 0x9a3e, 0x4e4558555300)

static struct bt_uuid_128 svc_uuid = BT_UUID_INIT_128(UUID_SVC);
static struct bt_uuid_128 rx_uuid = BT_UUID_INIT_128(UUID_RX);
static struct bt_uuid_128 tx_uuid = BT_UUID_INIT_128(UUID_TX);

static struct {
    bool open;                /* the window: advertising, or a computer connected */
    bool unlocked;
    bool old_pairing;         /* a computer failed to encrypt: see the top */
    uint8_t tries, drops, why;
    uint32_t code;
    int64_t until;            /* when the window's two minutes end */
    struct bt_conn *computer; /* the editor's connection */
    struct bt_conn *dongle;   /* any other: ZMK's, to the dongle */
} s;

static void close_because(enum editor_ble_why why);

/* --- the computer's lines in --------------------------------------------- */

#define LINE 128

static char rx_line[LINE];
static size_t rx_n;
static bool rx_long;

static void idle_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(idle_work, idle_fn);

static ssize_t rx_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
                        uint16_t len, uint16_t offset, uint8_t flags) {
    const char *b = buf;

    if (conn != s.computer) {
        return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
    }
    k_work_reschedule(&idle_work, IDLE);
    for (uint16_t i = 0; i < len; i++) {
        if (b[i] == '\n') {
            rx_line[rx_long ? 0 : rx_n] = '\0';
            deck_line_in(rx_long ? "!" : rx_line, LINK_BLE);
            rx_n = 0;
            rx_long = false;
        } else if (rx_n < LINE - 1) {
            rx_line[rx_n++] = b[i];
        } else {
            rx_long = true;
        }
    }
    return len;
}

static void tx_ccc(const struct bt_gatt_attr *attr, uint16_t value) {}

BT_GATT_SERVICE_DEFINE(editor_svc, BT_GATT_PRIMARY_SERVICE(&svc_uuid),
                       BT_GATT_CHARACTERISTIC(&rx_uuid.uuid,
                                              BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                                              BT_GATT_PERM_WRITE, NULL, rx_write, NULL),
                       BT_GATT_CHARACTERISTIC(&tx_uuid.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE,
                                              NULL, NULL, NULL),
                       BT_GATT_CCC(tx_ccc, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE));

/* --- the answers out: notifications as big as the link takes ------------- */

static char tx_buf[244];
static size_t tx_n;

void editor_ble_flush(void) {
    struct bt_conn *c = s.computer;

    for (int tries = 0; tx_n && c && tries < 200; tries++) {
        int err = bt_gatt_notify(c, &editor_svc.attrs[4], tx_buf, tx_n);

        if (!err) {
            tx_n = 0;
        } else if (err == -ENOMEM) {
            k_msleep(5); /* the link's buffers are full: wait for it */
        } else {
            break; /* gone */
        }
    }
    if (tx_n) { /* the editor times out on this answer: say why, in the log */
        LOG_WRN("editor: %u bytes of an answer dropped (link full or gone)", (unsigned)tx_n);
    }
    tx_n = 0;
}

void editor_ble_putc(char c) {
    struct bt_conn *link = s.computer; /* once: it may leave between two reads */
    size_t room = link ? MIN(MAX(bt_gatt_get_mtu(link), 23) - 3, sizeof(tx_buf)) : 20;

    tx_buf[tx_n++] = c;
    if (tx_n >= room) {
        editor_ble_flush();
    }
}

/* --- the code -------------------------------------------------------------- */

bool editor_ble_unlocked(void) {
    return s.unlocked;
}

const char *editor_ble_unlock(const char *line) {
    if (line[0] != 'A' || line[1] != ' ') {
        return "locked: send A and the code on the touchpad";
    }
    if ((uint32_t)strtoul(line + 2, NULL, 10) == s.code && strlen(line + 2) == 6) {
        s.unlocked = true;
        ui_link_changed();
        return NULL;
    }
    if (++s.tries >= TRIES) {
        close_because(EDITOR_BLE_WHY_CODE);
        return "wrong code: closed";
    }
    return "wrong code";
}

/* --- the window ------------------------------------------------------------- */

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, UUID_SVC),
};
static const struct bt_data sd[] = {
    BT_DATA(BT_DATA_NAME_COMPLETE, "NEXUS Touchpad", 14),
};

static bool advertising;

static void stop_advertising(void) {
    if (advertising) {
        bt_le_adv_stop();
        advertising = false;
    }
}

static int start_advertising(void) {
    int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_2, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

    advertising = !err;
    return err;
}

static void window_fn(struct k_work *w) {
    if (!s.computer) {
        LOG_INF("editor window closed: no computer came");
        close_because(EDITOR_BLE_WHY_TIMEOUT);
    }
}

static K_WORK_DELAYABLE_DEFINE(window_work, window_fn);

static void idle_fn(struct k_work *w) {
    if (s.computer) {
        LOG_INF("editor idle: closed");
        close_because(EDITOR_BLE_WHY_IDLE);
    }
}

int editor_ble_open(void) {
    int err;

    if (s.open) {
        return 0;
    }
    if (!s.dongle) {
        return -ENOTCONN; /* ZMK may be advertising for the dongle: leave it be */
    }
    if (sys_csrand_get(&s.code, sizeof(s.code))) {
        s.code = sys_rand32_get();
    }
    s.code %= 1000000;
    s.unlocked = false;
    s.old_pairing = false;
    s.tries = s.drops = 0;
    s.why = EDITOR_BLE_WHY_NONE;
    bt_le_adv_stop(); /* Bluetooth direct's, if it runs: the window goes first */
    err = start_advertising();
    if (err) {
        LOG_ERR("editor advertising failed (%d)", err);
        return err;
    }
    s.open = true;
    s.until = k_uptime_get() + WINDOW_MS;
    k_work_reschedule(&window_work, WINDOW);
    ui_link_changed();
    LOG_INF("editor window open");
    return 0;
}

static void close_because(enum editor_ble_why why) {
    struct bt_conn *c = s.computer; /* once: it may leave between two reads */

    stop_advertising();
    k_work_cancel_delayable(&window_work);
    k_work_cancel_delayable(&idle_work);
    if (c) {
        bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    }
    s.open = false;
    s.unlocked = false;
    s.why = why;
    ui_link_changed();
}

void editor_ble_close(void) {
    close_because(EDITOR_BLE_WHY_STOPPED);
}

enum editor_ble_state editor_ble_state(void) {
    if (!s.open) {
        return EDITOR_BLE_OFF;
    }
    if (!s.computer) {
        return EDITOR_BLE_WAITING;
    }
    return s.unlocked ? EDITOR_BLE_EDITING : EDITOR_BLE_CONNECTED;
}

uint32_t editor_ble_code(void) {
    return s.code;
}

bool editor_ble_dongle_up(void) {
    return s.dongle != NULL;
}

enum editor_ble_why editor_ble_why(void) {
    return s.why;
}

uint8_t editor_ble_drops(void) {
    return s.drops;
}

bool editor_ble_old_pairing(void) {
    return s.old_pairing;
}

/* --- connections --------------------------------------------------------------- */

/* After the computer has gone: ZMK, thinking its link went, advertises to the
 * dongle it still has. Stop that, and say it is still connected. */
static void after_computer_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(after_computer, after_computer_fn);
static bool after_again;

static void after_computer_fn(struct k_work *w) {
    if (s.dongle) {
        bt_le_adv_stop(); /* ZMK's, to the dongle it still has (or ours) */
        advertising = false;
        raise_zmk_split_peripheral_status_changed(
            (struct zmk_split_peripheral_status_changed){.connected = true});
        if (s.open && !s.computer && start_advertising()) {
            close_because(EDITOR_BLE_WHY_FAILED);
        }
    }
    if (after_again) { /* once more, in case ZMK's came late (it times out at 1.28 s) */
        after_again = false;
        k_work_reschedule(&after_computer, K_MSEC(600));
    }
}

static void on_connected(struct bt_conn *conn, uint8_t err) {
    struct bt_conn_info info;

    if (err || bt_conn_get_info(conn, &info) || info.role != BT_CONN_ROLE_PERIPHERAL ||
        info.id != BT_ID_DEFAULT) {
        return; /* another identity: Bluetooth direct's computer (ble_direct.c) */
    }
    if (advertising && !s.computer) { /* ours: only the window advertises now */
        advertising = false;          /* a connection ends connectable advertising */
        s.computer = bt_conn_ref(conn);
        rx_n = 0; /* not the end of a line the last one never finished */
        rx_long = false;
        k_work_cancel_delayable(&window_work);
        k_work_reschedule(&idle_work, IDLE);
        /* Slow and steady: the dongle's 7.5 ms link comes first. */
        bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(24, 40, 0, 400));
        ui_link_changed();
        LOG_INF("editor: a computer connected (%u before it this window)", s.drops);
    } else if (!s.dongle) {
        s.dongle = bt_conn_ref(conn);
    }
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason) {
    if (conn == s.computer) {
        bool done = s.unlocked;

        bt_conn_unref(s.computer);
        s.computer = NULL;
        s.unlocked = false;
        k_work_cancel_delayable(&idle_work);
        if (reason == BT_HCI_ERR_PIN_OR_KEY_MISSING || reason == BT_HCI_ERR_AUTH_FAIL) {
            s.old_pairing = true;
        }
        if (done || !s.open) {
            s.open = false;
            s.why = done ? EDITOR_BLE_WHY_DONE : s.why;
        } else {
            /* Left without unlocking: wait on, for the rest of the window
             * (advertising starts again after ZMK's, below). */
            int64_t left = s.until - k_uptime_get();

            s.drops++;
            k_work_reschedule(&window_work, K_MSEC(MAX(left, 1000)));
        }
        /* After ZMK's own work for this: it runs on the same queue, sooner. */
        after_again = true;
        k_work_reschedule(&after_computer, K_MSEC(300));
        ui_link_changed();
        LOG_INF("editor: the computer left (reason 0x%02x)%s", reason,
                done ? "" : ", not unlocked: waiting on");
    } else if (conn == s.dongle) {
        bt_conn_unref(s.dongle);
        s.dongle = NULL;
        LOG_WRN("editor: the dongle's link went (reason 0x%02x)", reason);
        if (s.open) { /* ZMK must be free to advertise for it */
            close_because(EDITOR_BLE_WHY_DONGLE);
        }
    }
}

/* A computer that can't encrypt: it holds a key from an old pairing. */
static void on_security(struct bt_conn *conn, bt_security_t level, enum bt_security_err err) {
    if (conn == s.computer && err) {
        LOG_WRN("editor: the computer couldn't encrypt (%d): an old pairing?", err);
        if (err == BT_SECURITY_ERR_PIN_OR_KEY_MISSING) {
            s.old_pairing = true;
            ui_link_changed();
        }
    }
}

BT_CONN_CB_DEFINE(editor_ble_conn_cb) = {
    .connected = on_connected,
    .disconnected = on_disconnected,
    .security_changed = on_security,
};

/* No pairing for the editor's computer: only the dongle bonds here (see the
 * top). Bluetooth direct's computer, on its own identity, only while that
 * is open to one (ble_direct.c). */
static enum bt_security_err pairing_accept(struct bt_conn *conn,
                                           const struct bt_conn_pairing_feat *const feat) {
    return conn == s.computer || !ble_direct_may_pair(conn) ? BT_SECURITY_ERR_PAIR_NOT_ALLOWED
                                                            : BT_SECURITY_ERR_SUCCESS;
}

static struct bt_conn_auth_cb auth = {
    .pairing_accept = pairing_accept,
};

static int editor_ble_init(void) {
    int err = bt_conn_auth_cb_register(&auth);

    if (err) {
        LOG_ERR("pairing guard not registered (%d)", err);
    }
    return 0;
}

SYS_INIT(editor_ble_init, APPLICATION, 91);
