/*
 * Edit from PC (Settings, top right, as the dongle's peripheral): the
 * Bluetooth editor's window (editor_ble.c), its code and how it is going.
 * Included by ui.c after ui_edit.c (for ed_header); PAGE_LINK.
 * tools/render_screens.py draws the same.
 */
#if IS_ENABLED(CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE)

static int link_err; /* the last open's: -ENOTCONN without the dongle */

static void draw_link(void) {
    static const char *const how[] = {
        "On your computer, in Anastasia UI:",
        "Touchpad shortcuts > Connect over Bluetooth,",
        "pick NEXUS Touchpad, then enter this code:",
    };
    /* A computer that paired with this touchpad on its own still holds that
     * key, connects by itself and fails: it has to forget the touchpad. */
    static const char *const forget[] = {
        "Your PC remembers this touchpad from before:",
        "in its Bluetooth settings remove NEXUS Touchpad,",
        "then connect from Anastasia again.",
    };
    static const char *const closed[] = {
        [EDITOR_BLE_WHY_TIMEOUT] = "Closed: no computer came",
        [EDITOR_BLE_WHY_IDLE] = "Closed: no edits for 2 minutes",
        [EDITOR_BLE_WHY_CODE] = "Closed: wrong code 3 times",
        [EDITOR_BLE_WHY_DONGLE] = "Closed: the dongle disconnected",
        [EDITOR_BLE_WHY_DONE] = "Done: your computer left",
        [EDITOR_BLE_WHY_FAILED] = "Closed: Bluetooth stopped",
    };
    enum editor_ble_state st = editor_ble_state();
    enum editor_ble_why why = editor_ble_why();
    bool old = editor_ble_old_pairing();
    const char *const *lines = old ? forget : how;
    const char *status = "Closed";
    uint16_t status_c = C_GRAY;
    struct box b = LK_BTN;
    char code[8] = "";

    page = PAGE_LINK;
    if (!comp_h) {
        compose(0, UI_H, draw_link);
        return;
    }
    fill(0, 0, UI_W, UI_H, C_BLACK);
    ed_header("Edit from PC", "< Back", NULL);
    for (int i = 0; i < ARRAY_SIZE(how); i++) {
        text(0, text_y(&font_s, L->lk_text_y + i * 19), UI_W, AL_CENTER, &font_s, lines[i], 0,
             old ? C_WHITE : C_GRAY, C_BLACK);
    }
    if (st != EDITOR_BLE_OFF) {
        uint32_t c = editor_ble_code();

        snprintf(code, sizeof(code), "%03u %03u", (unsigned)(c / 1000), (unsigned)(c % 1000));
    }
    rrect(UI_W / 2 - 100, L->lk_code_cy - 34, 200, 68, 14 * 16, C_TILE, C_BLACK);
    text(UI_W / 2 - 96, text_y(&font_l, L->lk_code_cy), 192, AL_CENTER, &font_l, code, 2,
         C_WHITE, C_TILE);
    switch (st) {
    case EDITOR_BLE_WAITING:
        status = old                   ? "Old pairing on your computer"
                 : editor_ble_drops() ? "A computer left: still waiting"
                                      : "Waiting for your computer";
        status_c = old ? C_RED : C_GRAY;
        break;
    case EDITOR_BLE_CONNECTED:
        status = "Connected: enter the code";
        status_c = C_BLUE;
        break;
    case EDITOR_BLE_EDITING:
        status = "Connected: editing";
        status_c = C_GREEN;
        break;
    default:
        if (link_err == -ENOTCONN) {
            status = "Connect the dongle first";
            status_c = C_RED;
        } else if (link_err) {
            status = "Couldn't open Bluetooth";
            status_c = C_RED;
        } else if (why < ARRAY_SIZE(closed) && closed[why]) {
            status = closed[why];
            status_c = why == EDITOR_BLE_WHY_DONE ? C_GREEN
                       : why == EDITOR_BLE_WHY_TIMEOUT || why == EDITOR_BLE_WHY_IDLE ? C_GRAY
                                                                                    : C_RED;
        }
    }
    text(0, text_y(&font_m, L->lk_status_cy), UI_W, AL_CENTER, &font_m, status, 0, status_c,
         C_BLACK);
    rrect(b.x, b.y, b.w, b.h, 12 * 16, C_TILE, C_BLACK);
    text(b.x, text_y(&font_m, b.y + b.h / 2), b.w, AL_CENTER, &font_m,
         st == EDITOR_BLE_OFF ? "Open again" : "Stop", 0, st == EDITOR_BLE_OFF ? C_BLUE : C_RED,
         C_TILE);
    text(0, text_y(&font_s, L->lk_note_cy), UI_W, AL_CENTER, &font_s,
         "Open for 2 minutes. Your computer never pairs.", 0, C_GRAY3, C_BLACK);
}

/* From Settings: open the window (if it isn't) and show it. */
static void link_show(void) {
    if (editor_ble_state() == EDITOR_BLE_OFF) {
        link_err = editor_ble_open();
    }
    draw_link();
}

static void link_button(void) {
    if (editor_ble_state() == EDITOR_BLE_OFF) {
        link_err = editor_ble_open();
    } else {
        editor_ble_close();
        link_err = 0;
    }
    draw_link();
}

#else
static void draw_link(void) {}
static void link_show(void) {}
static void link_button(void) {}
#endif
