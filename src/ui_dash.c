/*
 * The dashboard: the shortcut pad's last page. Included by ui.c, as
 * ui_music.c is, for its painting helpers.
 *
 * The time and date, the weather, the computer's load, and how the touchpad
 * itself is doing. Everything on it was measured or said by somebody: what
 * nobody said is a dash. The time, the load and the weather come from the
 * computer through the dongle (host_info.h); the rest is the touchpad's own.
 *
 * Every line is kept as it was last drawn, and once a second only those that
 * read differently are drawn again.
 */

enum { DA_TIME, DA_WEATHER, DA_CPU, DA_MEM, DA_PAD, DA_LINK, DA_CARDS };

static const struct box da_box[2][DA_CARDS] = {
    {{16, 42, 288, 104}, {16, 156, 288, 76}, {16, 242, 139, 72}, {165, 242, 139, 72},
     {16, 324, 139, 122}, {165, 324, 139, 122}},
    {{16, 40, 294, 100}, {320, 40, 144, 100}, {16, 150, 142, 70}, {16, 230, 142, 70},
     {168, 150, 142, 150}, {320, 150, 144, 150}},
};

#define DA (da_box[UI_LANDSCAPE])
#define DA_IN 12  /* a card's padding */
#define DA_SKY 48 /* the weather's picture */
#define C_ORANGE RGB(255, 159, 10)
#define C_YELLOW RGB(255, 214, 10)
#define C_CLOUD RGB(228, 228, 236)
#define C_RAIN RGB(100, 180, 255)

enum {
    D_TIME, D_HALF, D_DATE,         /* "7:45", "PM", the date in full */
    D_TEMP, D_SKY, D_PLACE, D_RANGE,
    D_CPU, D_CPU_SAYS, D_MEM, D_MEM_SAYS,
    D_PAD,                          /* four rows */
    D_LINK = D_PAD + 4,             /* four */
    D_COUNT = D_LINK + 4
};

static struct {
    char s[D_COUNT][32];
    uint32_t news; /* bit n: s[n] is not what is on the glass */
    uint8_t cpu, mem, sky;
} dash;

static bool dash_shown(void) {
    return panel && page == PAGE_DECK && deck_page == DASH_PAGE;
}

static void dash_set(int i, const char *fmt, ...) {
    char now[sizeof(dash.s[0])];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(now, sizeof(now), fmt, ap);
    va_end(ap);
    if (strcmp(now, dash.s[i])) {
        strcpy(dash.s[i], now);
        dash.news |= BIT(i);
    }
}

/* Heap the firmware has left, in bytes, or -1. */
static int free_heap(void) {
#if defined(CONFIG_SYS_HEAP_RUNTIME_STATS) && K_HEAP_MEM_POOL_SIZE > 0
    extern struct k_heap _system_heap;
    struct sys_memory_stats st;

    if (!sys_heap_runtime_stats_get(&_system_heap.heap, &st)) {
        return st.free_bytes;
    }
#endif
    return -1;
}

static void dash_load(void) {
    static const char *const days[] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                       "Thursday", "Friday", "Saturday"};
    static const char *const skies[] = {"No weather yet", "Clear", "Partly cloudy", "Cloudy",
                                        "Fog",            "Rain",  "Snow",          "Storm"};
    /* The time and the weather stay true wherever the keys go; the load is
     * the dongle's computer's. */
    const struct host_info all = host_info_get(), h = host_now();
    uint32_t day, now = host_clock(&all, k_uptime_get_32(), &day);
    int up = k_uptime_get() / 60000, heap = free_heap();
    char name[16], sub[16];

    if (now == HOST_CLOCK_NONE) {
        dash_set(D_TIME, "-:--");
        dash_set(D_HALF, "");
        dash_set(D_DATE, "No time from a computer yet");
    } else {
        int m = now / 60;

        dash_set(D_TIME, "%d:%02d", (m / 60 + 11) % 12 + 1, m % 60);
        dash_set(D_HALF, m >= 720 ? "PM" : "AM");
        if (day) {
            const struct host_date d = host_date(day);

            dash_set(D_DATE, "%s, %d %s %d", days[d.wday], d.mday, month_names[d.month], d.year);
        } else {
            dash_set(D_DATE, "");
        }
    }

    bool sky = all.temp != HOST_TEMP_NONE;

    if (dash.sky != all.sky) {
        dash.sky = all.sky;
        dash.news |= BIT(D_SKY);
    }
    if (sky) {
        dash_set(D_TEMP, "%d`", all.temp);
        dash_set(D_RANGE, "%d / %d", all.high, all.low);
    } else {
        dash_set(D_TEMP, "--");
        dash_set(D_RANGE, "");
    }
    dash_set(D_SKY, "%s", skies[all.sky & 7]);
    dash_set(D_PLACE, "%s", all.place);

    dash.cpu = h.cpu;
    dash.mem = h.mem;
    if (h.cpu <= 100) {
        dash_set(D_CPU, "%d%%", h.cpu);
        dash_set(D_CPU_SAYS, h.cpu < 30 ? "Quiet" : h.cpu < 75 ? "Working" : "Busy");
    } else {
        dash_set(D_CPU, "--");
        dash_set(D_CPU_SAYS, "No reading");
    }
    if (h.mem <= 100) {
        dash_set(D_MEM, "%d%%", h.mem);
    } else {
        dash_set(D_MEM, "--");
    }
    if (h.mem_free) {
        dash_set(D_MEM_SAYS, "%d.%d GB free", h.mem_free / 10, h.mem_free % 10);
    } else {
        dash_set(D_MEM_SAYS, h.mem <= 100 ? "In use" : "No reading");
    }

#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    dash_set(D_PAD, "%d%%%s", zmk_battery_state_of_charge(), plugged() ? " +" : "");
#else
    dash_set(D_PAD, "-");
#endif
    if (up >= 1440) {
        dash_set(D_PAD + 1, "%d d %d h", up / 1440, up / 60 % 24);
    } else if (up >= 60) {
        dash_set(D_PAD + 1, "%d h %d min", up / 60, up % 60);
    } else {
        dash_set(D_PAD + 1, "%d min", up);
    }
    if (heap >= 0) {
        dash_set(D_PAD + 2, "%d.%d KB", heap / 1024, heap % 1024 * 10 / 1024);
    } else {
        dash_set(D_PAD + 2, "-");
    }
    if (page_ms) {
        dash_set(D_PAD + 3, "%d ms", page_ms);
    } else {
        dash_set(D_PAD + 3, "-");
    }

    out_says(name, sub);
    dash_set(D_LINK, "%s", name);
    dash_set(D_LINK + 1, "%s", sub);
    if (h.link && h.out >= 2) {
        dash_set(D_LINK + 2, "BT %d", h.out - 1);
    } else {
        dash_set(D_LINK + 2, h.link && h.out ? "USB" : "-");
    }
    dash_set(D_LINK + 3, h.link ? "Running" : "Not heard");
}

/* The weather's picture, on a card: enum host_sky, + SKY_NIGHT. */
static uint16_t sky_px(int x, int y, const void *p) {
    int sky = *(const uint8_t *)p & 7;
    bool night = *(const uint8_t *)p & SKY_NIGHT;
    uint16_t c = C_TILE;

    if (sky == SKY_CLEAR || sky == SKY_PARTLY) {
        int cx = (sky == SKY_CLEAR ? 24 : 32) * 16, cy = (sky == SKY_CLEAR ? 24 : 16) * 16;
        int r = (sky == SKY_CLEAR ? 10 : 9) * 16;

        if (night) {
            r += 32;
            c = mix(C_CLOUD, c,
                    disc(x, y, cx, cy, r) * (16 - disc(x, y, cx + r / 2, cy - r / 3, r)) / 16);
        } else {
            static const int8_t ray[8][2] = {{16, 0}, {11, 11}, {0, 16}, {-11, 11},
                                             {-16, 0}, {-11, -11}, {0, -16}, {11, -11}};
            int a = disc(x, y, cx, cy, r);

            for (int i = 0; i < 8 && sky == SKY_CLEAR; i++) {
                a = MAX(a, seg_ink(x, y, cx + ray[i][0] * 15, cy + ray[i][1] * 15,
                                   cx + ray[i][0] * 19, cy + ray[i][1] * 19, 40));
            }
            c = mix(C_YELLOW, c, a);
        }
    }
    if (sky == SKY_CLEAR) {
        return c;
    }
    /* A cloud, higher when something falls from it, with an edge of the card
     * round it where it hides the sun. */
    int up = (sky >= SKY_FOG ? 0 : 6) * 16, edge = 0;

    for (int grow = sky == SKY_PARTLY ? 40 : 0; grow >= 0; grow -= 40, edge++) {
        int a = MAX(MAX(disc(x, y, 14 * 16, 24 * 16 + up, 8 * 16 + grow),
                        disc(x, y, 24 * 16, 18 * 16 + up, 11 * 16 + grow)),
                    disc(x, y, 35 * 16, 25 * 16 + up, 7 * 16 + grow));

        a = MAX(a, x >= 14 && x < 35 && y * 16 >= 20 * 16 + up && y * 16 < 32 * 16 + up ? 16 : 0);
        c = mix(grow ? C_TILE : !sky ? C_FILL : sky >= SKY_RAIN ? C_GRAY : C_CLOUD, c, a);
    }
    for (int i = -1; i <= 1; i++) {
        int px = (24 + i * 9) * 16;

        if (sky == SKY_RAIN) {
            c = mix(C_RAIN, c, seg_ink(x, y, px + 16, 37 * 16, px - 32, 44 * 16, 40));
        } else if (sky == SKY_SNOW) {
            c = mix(C_WHITE, c, disc(x, y, px, (i ? 38 : 42) * 16, 36));
        } else if (sky == SKY_FOG && i < 1) {
            c = mix(C_GRAY, c,
                    seg_ink(x, y, 12 * 16, (43 + i * 5) * 16, 36 * 16, (43 + i * 5) * 16, 40));
        }
    }
    if (sky == SKY_STORM) {
        c = mix(C_YELLOW, c,
                MAX(seg_ink(x, y, 27 * 16, 28 * 16, 21 * 16, 37 * 16, 48),
                    MAX(seg_ink(x, y, 21 * 16, 37 * 16, 28 * 16, 37 * 16, 48),
                        seg_ink(x, y, 28 * 16, 37 * 16, 22 * 16, 46 * 16, 48))));
    }
    return c;
}

/* Line i is to be drawn: the page is being put together, or it changed. */
static bool dash_due(int i) {
    return comp_h || (dash.news & BIT(i));
}

static void dash_text(int i, int x, int cy, int w, enum align al, const struct aa_font *f,
                      uint16_t c) {
    if (dash_due(i)) {
        text(x, text_y(f, cy), w, al, f, dash.s[i], 0, c, C_TILE);
    }
}

/* A load: its name, the percent, a bar that warms as it fills, a word. */
static void dash_load_card(const struct box *b, const char *name, int i, int pct) {
    int x = b->x + DA_IN, w = b->w - 2 * DA_IN;

    if (comp_h) {
        text(x, text_y(&font_s, b->y + 20), 60, AL_LEFT, &font_s, name, 0, C_GRAY, C_TILE);
    }
    dash_text(i, x + 60, b->y + 20, w - 60, AL_RIGHT, &font_t, C_WHITE);
    if (dash_due(i)) {
        const struct rr bar = {w, 6, 48, pct <= 100 ? pct * w / 100 : 0, 0, 0,
                               pct > 90 ? C_RED : pct >= 75 ? C_ORANGE : C_BLUE, C_FILL, C_TILE};

        paint_rows(x, b->y + 37, w, 6, rr_row, &bar);
    }
    dash_text(i + 1, x, b->y + 56, w, AL_LEFT, &font_s, C_GRAY);
}

/* A title and four rows, each a name and a value. */
static void dash_rows_card(const struct box *b, const char *title, const char *const *names,
                           int i) {
    int x = b->x + DA_IN, w = b->w - 2 * DA_IN, step = (b->h - 34) / 4;

    if (comp_h) {
        text(x, text_y(&font_s, b->y + 18), w, AL_LEFT, &font_s, title, 0, C_WHITE, C_TILE);
    }
    for (int r = 0; r < 4; r++) {
        int cy = b->y + 28 + r * step + step / 2, nw = text_w(&font_s, names[r], 0);

        if (comp_h) {
            text(x, text_y(&font_s, cy), nw, AL_LEFT, &font_s, names[r], 0, C_GRAY, C_TILE);
        }
        dash_text(i + r, x + nw, cy, w - nw, AL_RIGHT, &font_s, C_WHITE);
    }
}

static void dash_cards(void) {
    static const char *const pad[] = {"Battery", "On for", "Free RAM", "Last page"};
    static const char *const link[] = {"Output", "Link", "Keys to", "PC app"};
    const struct box *t = &DA[DA_TIME], *k = &DA[DA_WEATHER];
    int x = t->x + 16, sx = k->x + (UI_LANDSCAPE ? 8 : 14), sy = k->y + (UI_LANDSCAPE ? 6 : 14);

    if (dash_due(D_TIME) || dash_due(D_HALF)) {
        text(x, t->y + 14, t->w - 32, AL_LEFT, &font_xl, dash.s[D_TIME], 0, C_WHITE, C_TILE);
        text(x + text_w(&font_xl, dash.s[D_TIME], 0) + 8, t->y + 41, 30, AL_LEFT, &font_m,
             dash.s[D_HALF], 0, C_GRAY, C_TILE);
    }
    dash_text(D_DATE, x, t->y + 81, t->w - 32, AL_LEFT, &font_m, C_GRAY);

    if (dash_due(D_SKY)) {
        paint(sx, sy, DA_SKY, DA_SKY, sky_px, &dash.sky);
    }
    if (UI_LANDSCAPE) { /* narrow: the picture and the temperature over the words */
        dash_text(D_TEMP, k->x + 58, k->y + 32, k->w - 58 - DA_IN, AL_RIGHT, &font_l, C_WHITE);
        dash_text(D_SKY, k->x + DA_IN, k->y + 65, k->w - 2 * DA_IN, AL_LEFT, &font_s, C_WHITE);
        dash_text(D_PLACE, k->x + DA_IN, k->y + 84, 72, AL_LEFT, &font_s, C_GRAY);
        dash_text(D_RANGE, k->x + DA_IN + 72, k->y + 84, k->w - 2 * DA_IN - 72, AL_RIGHT, &font_s,
                  C_GRAY);
    } else {
        dash_text(D_TEMP, k->x + 76, k->y + 28, 90, AL_LEFT, &font_l, C_WHITE);
        dash_text(D_SKY, k->x + 76, k->y + 56, 100, AL_LEFT, &font_s, C_GRAY);
        dash_text(D_PLACE, k->x + 176, k->y + 28, k->w - 176 - 16, AL_RIGHT, &font_s, C_WHITE);
        dash_text(D_RANGE, k->x + 176, k->y + 56, k->w - 176 - 16, AL_RIGHT, &font_s, C_GRAY);
    }

    dash_load_card(&DA[DA_CPU], "CPU", D_CPU, dash.cpu);
    dash_load_card(&DA[DA_MEM], "Memory", D_MEM, dash.mem);
    dash_rows_card(&DA[DA_PAD], "Touchpad", pad, D_PAD);
    dash_rows_card(&DA[DA_LINK], "Connection", link, D_LINK);
}

static void dash_page(void) {
    fill(0, 0, UI_W, UI_H, C_BLACK);
    rrect(GRAB_X, GRAB_Y, 36, 4, 32, C_GRAY, C_BLACK);
    text(20, text_y(&font_m, 22), 120, AL_LEFT, &font_m, "Dashboard", 0, C_WHITE, C_BLACK);
    draw_status(C_BLACK);
    for (int i = 0; i < DA_CARDS; i++) {
        const struct box *b = &DA[i];

        if (!off_band(b->y, b->h)) {
            rrect(b->x, b->y, b->w, b->h, 16 * 16, C_TILE, C_BLACK);
        }
    }
    dash_cards();
    draw_dots();
}

/* The lines that changed. */
static void dash_update(void) {
    dash_load();
    if (dash.news) {
        dash_cards();
        dash.news = 0;
    }
}

static void dash_tick_fn(struct k_work *work) {
    if (!dash_shown()) {
        return; /* draw_dash starts it again */
    }
    if (bl_state != BL_OFF) {
        dash_update();
    }
    k_work_reschedule_for_queue(&ui_q, k_work_delayable_from_work(work), K_SECONDS(1));
}

static K_WORK_DELAYABLE_DEFINE(dash_tick, dash_tick_fn);

static void draw_dash(void) {
    dash_load();
    compose(0, UI_H, dash_page);
    dash.news = 0;
    k_work_reschedule_for_queue(&ui_q, &dash_tick, K_SECONDS(1));
}
