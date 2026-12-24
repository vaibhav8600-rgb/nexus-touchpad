/*
 * The dashboard: the shortcut pad's last page. Included by ui.c after
 * ui_music.c, for their painting helpers.
 *
 * The time over a mountain with the weather, the computer's load as it has
 * been for two minutes, the song, ways to the other pages, and a strip of
 * smaller numbers: which computer it is and how the touchpad reaches it
 * first, and two more sets a tap away. Everything on it was measured or said
 * by somebody: what nobody said is a dash. The time, the load, the weather and
 * the song come from the computer (host_info.h); the rest is the touchpad's
 * own.
 *
 * Black and graphite, and one accent with a second beside it. A tap on the
 * mountain goes to the next theme: other accents, and the mountain in another
 * light (dash_aa.h). The song's line and play key take the cover's colour.
 *
 * One function draws the page, whatever lies on what (dash_page). Every line
 * is kept as last drawn, and once a second only the areas where one reads
 * differently are put together and sent again (compose_box).
 */
#include "dash_aa.h"

#if IS_ENABLED(CONFIG_SOC_SERIES_NRF52X)
#include <hal/nrf_temp.h>
#endif

/* What is drawn again on its own: the parts of the page, then parts of them. */
enum {
    DA_HEAD, DA_HERO, DA_CPU, DA_MEM, DA_PLAY, DA_KEYS, DA_FOOT, DA_CARDS,
    DA_LINE = DA_CARDS, /* how far the song is */
    DA_CELL,            /* four of the strip's */
    DA_COUNT = DA_CELL + 4
};

static const struct box da_box[2][DA_CARDS] = {
    {{0, 0, 320, 30}, {7, 31, 306, 116}, {7, 154, 149, 62}, {164, 154, 149, 62},
     {7, 224, 306, 112}, {7, 346, 306, 50}, {7, 406, 306, 42}},
    {{0, 0, 480, 32}, {6, 44, 256, 116}, {9, 160, 123, 60}, {138, 160, 123, 60},
     {268, 40, 204, 180}, {9, 231, 291, 57}, {308, 231, 164, 57}},
};

#define DA (da_box[UI_LANDSCAPE])
#define DA_R 12   /* a card's corners */
#define DA_SKY 36 /* the weather's picture */
#define DA_N 40   /* readings a graph shows, */
#define DA_EACH_MS 3000 /* one of these apart */
#define DA_CURVE 139    /* px across the wider graph */
#define DA_REST_MS 800  /* a finger down this long rests: no tap */
#define DA_TINT 44      /* of 256: how much of the cover's colour the song's card has */
#define DA_GLOW 5       /* px round the lit tile */

#define C_YELLOW RGB(255, 204, 0)
#define C_CLOUD RGB(228, 232, 244)
#define C_RAIN RGB(100, 180, 255)
#define C_INK2 RGB(168, 169, 178) /* the second words, */
#define C_INK3 RGB(138, 139, 148) /* and the third */
#define C_LINE RGB(58, 58, 65)
#define C_DOT RGB(66, 66, 74)
#define DEG "\177" /* the fonts' degree sign */

static const struct rgb d_white = {255, 255, 255}, d_grey = {186, 186, 200},
                        d_off = {84, 84, 92}, d_black = {0, 0, 0}, d_edge = {44, 44, 50};

static const struct dash_look {
    char name[8];
    struct rgb a, b; /* the two accents */
} dash_looks[] = { /* tools/gen_dash.py's THEMES have the mountain's light */
    {"Violet", {164, 92, 255}, {74, 158, 255}},
    {"Teal", {40, 206, 196}, {92, 150, 255}},
    {"Orange", {255, 122, 40}, {255, 190, 90}},
    {"Dusk", {255, 116, 160}, {186, 132, 255}},
    {"Aurora", {72, 224, 146}, {80, 190, 220}},
};

BUILD_ASSERT(ARRAY_SIZE(dash_looks) == DASH_THEMES && ARRAY_SIZE(hero_pal) == DASH_THEMES,
             "a look and a palette for every theme");

#define DT (&dash_looks[dash_theme])

enum {
    D_HEAD, /* what is lit in it, and the battery */
    D_TIME, D_HALF, D_DATE, D_TEMP, D_SKY, D_PLACE, D_RANGE, D_PIC, /* the mountain */
    D_CPU, D_CPU_SAYS, D_MEM, D_MEM_SAYS,
    D_TITLE, D_ARTIST, D_ALBUM, D_COVER,
    D_FILL, D_GONE, D_LEN,
    D_CAP,               /* the strip's four captions, */
    D_CELL = D_CAP + 4,  /* and what they say */
    D_COUNT = D_CELL + 4
};

static const uint8_t da_of[D_COUNT] = {
    [D_HEAD] = DA_HEAD,         [D_TIME] = DA_HERO,         [D_HALF] = DA_HERO,
    [D_DATE] = DA_HERO,         [D_TEMP] = DA_HERO,         [D_SKY] = DA_HERO,
    [D_PLACE] = DA_HERO,        [D_RANGE] = DA_HERO,        [D_PIC] = DA_HERO,
    [D_CPU] = DA_CPU,           [D_CPU_SAYS] = DA_CPU,      [D_MEM] = DA_MEM,
    [D_MEM_SAYS] = DA_MEM,      [D_TITLE] = DA_PLAY,        [D_ARTIST] = DA_PLAY,
    [D_ALBUM] = DA_PLAY,        [D_COVER] = DA_PLAY,        [D_FILL] = DA_LINE,
    [D_GONE] = DA_LINE,         [D_LEN] = DA_LINE,          [D_CAP] = DA_CELL,
    [D_CAP + 1] = DA_CELL + 1,  [D_CAP + 2] = DA_CELL + 2,  [D_CAP + 3] = DA_CELL + 3,
    [D_CELL] = DA_CELL,         [D_CELL + 1] = DA_CELL + 1, [D_CELL + 2] = DA_CELL + 2,
    [D_CELL + 3] = DA_CELL + 3,
};

/* What a finger can be on. */
enum {
    DH_NONE, DH_TILE, /* four, in order */
    DH_MORE = DH_TILE + 4,
    DH_SHUFFLE, DH_BACK, DH_PLAY, DH_NEXT, DH_REPEAT, /* the song's keys */
    DH_SONG, DH_THEME, DH_FOOT
};

/* The tiles: More has the other four. */
enum { DT_APPS, DT_MUSIC, DT_GAMES, DT_SET, DT_TV, DT_DIAL, DT_TYPE, DT_PANEL };

static const struct {
    char name[9];
    uint8_t icon;
} dash_tiles_[8] = {
    {"Apps", DI_APPS}, {"Music", DI_NOTE}, {"Games", DI_CONTROLLER}, {"Settings", DI_GEAR},
    {"TV", DI_TV}, {"Dial", DI_DIAL}, {"Type", DI_KEYBOARD}, {"Controls", DI_SLIDERS},
};

#define DASH_FEET 3 /* what the strip can be about: a tap goes to the next */

static struct {
    char s[D_COUNT][HOST_TEXT + 4];
    uint32_t news;  /* bit n: area n is not as it is on the glass */
    uint8_t sky, out, disk;
    bool usb, ble;  /* the header's: in use */
    bool here;      /* the computer is there */
    bool linked;    /* and the way to it */
    bool more;      /* the other tiles are up */
    uint8_t foot;   /* what the strip is about */
    uint8_t held;   /* DH_* under the finger */
    uint32_t since; /* when it came down */
    int fill;       /* the song's line, px */
    uint8_t was[2][DA_N]; /* the CPU's load and the memory's, oldest first; 255: none */
    uint32_t was_at;
    int16_t curve[2][DA_CURVE]; /* their graphs: a column's height, 1/16 px down the box */
} dash = {.was_at = 0};

static bool dash_shown(void) {
    return panel && page == PAGE_DECK && deck_page == DASH_PAGE;
}

/* --- what it says ----------------------------------------------------------- */

static void dash_set(int i, const char *fmt, ...) {
    char now[sizeof(dash.s[0])];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(now, sizeof(now), fmt, ap);
    va_end(ap);
    if (strcmp(now, dash.s[i])) {
        strcpy(dash.s[i], now);
        dash.news |= BIT(da_of[i]);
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

/* The touchpad's own temperature, its chip's, in degrees, or -100. Read
 * every ten seconds: what was measured since the last time, and the next one
 * begun. Not through Zephyr's driver: it waits for the chip without end, the
 * one such wait on the way here, and on the first start after a flash the
 * screen stopped for good as this page was opened. */
static int pad_temp(void) {
    static int t = -100;
#if IS_ENABLED(CONFIG_SOC_SERIES_NRF52X)
    static int64_t next;
    int64_t now = k_uptime_get();

    if (now >= next) {
        bool ready = next && now - next < 3000; /* or the page was away: too old */
        int32_t quarters = ready ? nrf_temp_result_get(NRF_TEMP) : 0; /* 0: none */

        t = quarters ? quarters / 4 : t;
        nrf_temp_task_trigger(NRF_TEMP, NRF_TEMP_TASK_START);
        next = now + (ready ? 10000 : 500);
    }
#endif
    return t;
}

/* The load as it comes in, whatever page is up: a reading every DA_EACH_MS,
 * the last one again where one is late. Longer without: the graph starts
 * over, there is nothing to show for the time between. */
static void dash_sample(void) {
    const struct host_info h = host_now();
    uint32_t now = k_uptime_get_32();
    int n = (now - dash.was_at) / DA_EACH_MS;

    if (h.cpu > 100 || h.mem > 100 || !n) {
        return;
    }
    const uint8_t v[2] = {h.cpu, h.mem};

    if (n > 5 || !dash.was_at) {
        memset(dash.was, 255, sizeof(dash.was));
        n = 1;
    }
    dash.was_at = MAX(now, 1);
    for (int k = 0; k < 2; k++) {
        memmove(dash.was[k], dash.was[k] + n, DA_N - n);
        memset(dash.was[k] + DA_N - n, v[k], n);
    }
    dash.news |= BIT(DA_CPU) | BIT(DA_MEM);
}

/* A load card's graph: along the bottom of it, or beside the number. */
static struct box dash_graph(int k) {
    const struct box *b = &DA[DA_CPU + k];

    return UI_LANDSCAPE ? (struct box){b->x + 78, b->y + 11, 43, 48}
                        : (struct box){b->x + 4, b->y + 35, DA_CURVE, 25};
}

/* Its curve: smooth, and never past a reading. As a sparkline's, its scale
 * fits what it shows, 20 points at least: the number over it says how much. */
static void dash_curve(int k) {
    const struct box b = dash_graph(k);
    uint8_t was[DA_N];
    int n = DA_N, lo = 100, hi = 0, low = b.h - (UI_LANDSCAPE ? 21 : 4); /* its least's row */

    memcpy(was, dash.was[k], sizeof(was));
    if (UI_LANDSCAPE) { /* hardly a px for each: two and two */
        n /= 2;
        for (int i = 0; i < n; i++) {
            was[i] = MAX(was[2 * i], was[2 * i + 1]) > 100 ? 255 : (was[2 * i] + was[2 * i + 1]) / 2;
        }
    }
    for (int i = 0; i < n; i++) {
        if (was[i] <= 100) {
            lo = MIN(lo, was[i]);
            hi = MAX(hi, was[i]);
        }
    }
    lo = MAX(lo - 2, 0);
    hi = MAX(hi, lo + 20);
    for (int x = 0; x < b.w; x++) {
        int at = x * (n - 2) * 64 / b.w, i = at >> 6, t = at & 63; /* 1/64 of a step */
        const uint8_t *v = was + i;

        if (v[0] > 100 || v[1] > 100 || v[2] > 100 || dash.s[k ? D_MEM : D_CPU][0] == '-') {
            dash.curve[k][x] = INT16_MAX;
            continue;
        }
        int y = v[0] * (64 - t) * (64 - t) + v[1] * (4096 + 128 * t - 2 * t * t) + v[2] * t * t;

        dash.curve[k][x] =
            low * 16 - (y / 32 - lo * 256) * ((low - 3) * 16) / ((hi - lo) * 256);
    }
}

/* How the song lies in its card, upright and on its side. */
static const struct dash_song {
    struct box cov, line;            /* the cover; the line, its times under it */
    int16_t x, w;                    /* the words */
    int16_t cap, title, artist, album; /* their middles */
    int16_t keys, times;
    int16_t key[5];                  /* the keys' middles; 0: none */
    uint8_t r, play_r;
} dash_songs[2] = {
    {{17, 233, 94, 94}, {122, 310, 183, 3}, 122, 183, 241, 260, 280, 295, 287, 324,
     {0, 234, 265, 296, 0}, 11, 14},
    {{278, 50, 92, 92}, {375, 126, 88, 3}, 375, 88, 57, 76, 94, 109, 184, 139,
     {290, 329, 370, 411, 450}, 15, 20},
};

#define DS (&dash_songs[UI_LANDSCAPE])

static void dash_minutes(int i, uint32_t up) {
    if (up >= 144000) {
        dash_set(i, "%d d", up / 1440); /* no room for the hours */
    } else if (up >= 1440) {
        dash_set(i, "%dd %dh", up / 1440, up / 60 % 24);
    } else {
        dash_set(i, "%dh %dm", up / 60, up % 60);
    }
}

/* A percent, or what nobody said. */
static void dash_percent(int i, int v) {
    dash_set(i, v <= 100 ? "%d%%" : "--", v);
}

/* The strip: the computer and the way to it, or more about both. */
static void dash_cells(const struct host_info *h) {
    static const char *const caps[DASH_FEET][4] = {{"", "", "Pad", "Uptime"},
                                                   {"Storage", "Network", "Battery", "Pad on"},
                                                   {"Volume", "Theme", "Memory", "Drawn"}};
    int heap = free_heap(), t = pad_temp();
    char name[16], sub[16];
    bool up = out_says(name, sub) && strcmp(sub, "Not connected");

    dash.linked = up;
    dash.usb = name[0] == 'U' ? up : name[0] == 'D' && up && h->out == 1;
    dash.ble = name[0] != 'U' && up;
    dash.here = h->link;
    dash.disk = h->disk;
    dash.out = name[0] == 'U' ? DI_USB : name[0] == 'B' ? DI_BLUETOOTH : DI_DONGLE;

    for (int i = dash.foot ? 0 : 2; i < 4; i++) {
        dash_set(D_CAP + i, "%s", caps[dash.foot][i]);
    }
    if (dash.foot == 1) {
        dash_percent(D_CELL, h->disk);
        if (h->net == HOST_NET_NONE) {
            dash_set(D_CELL + 1, "--");
        } else if (h->net < 10240) {
            dash_set(D_CELL + 1, h->net < 1000 ? "%d.%d KB/s" : "%d KB/s", h->net / 10,
                     h->net % 10);
        } else {
            dash_set(D_CELL + 1, h->net < 1024000 ? "%d.%d MB/s" : "%d MB/s", h->net / 10240,
                     h->net % 10240 * 10 / 10240);
        }
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
        dash_set(D_CELL + 2, "%d%%%s", zmk_battery_state_of_charge(), plugged() ? " +" : "");
#else
        dash_set(D_CELL + 2, "--");
#endif
        dash_minutes(D_CELL + 3, k_uptime_get() / 60000);
        return;
    }
    if (dash.foot == 2) {
        dash_percent(D_CELL, h->volume);
        dash_set(D_CELL + 1, "%s", DT->name);
        dash_set(D_CELL + 2, heap >= 0 ? "%d.%d KB" : "--", heap / 1024, heap % 1024 * 10 / 1024);
        dash_set(D_CELL + 3, page_ms ? "%d ms" : "--", page_ms);
        return;
    }

    dash_set(D_CAP, h->link ? "Connected" : "Not heard");
    dash_set(D_CELL, "%s", h->link && h->name[0] ? h->name : h->link ? "Computer" : "--");

    /* "Bluetooth 2": which computer is said first when it is not there. */
    if (name[0] == 'B' && name[9]) {
        dash_set(D_CAP + 1, up ? "Bluetooth" : "BT slot %s", name + 10);
        name[0] = '\0';
    } else {
        dash_set(D_CAP + 1, "%s", name);
    }
    if (!up) {
        dash_set(D_CELL + 1, "%s",
                 !strcmp(sub, "Not connected")    ? "Offline"
                 : !strcmp(sub, "Not plugged in") ? "Unplugged"
                 : !strcmp(sub, "Ready to pair")  ? "Pairing"
                                                  : sub);
    } else if (!name[0]) {
        dash_set(D_CELL + 1, "Slot %s", name + 10);
    } else if (name[0] == 'D' && h->out >= 2) {
        dash_set(D_CELL + 1, "BT %d", h->out - 1);
#if NEXUS_HOST_BLE
    } else if (name[0] == 'B') {
        dash_set(D_CELL + 1, "Slot %d", zmk_ble_active_profile_index() + 1);
#endif
    } else {
        dash_set(D_CELL + 1, "%s",
                 name[0] == 'D' ? h->out ? "USB" : "Linked"
                 : !strcmp(sub, "No dongle") ? sub : "Direct");
    }
    dash_set(D_CELL + 2, t > -100 ? "%d" DEG "C" : "--", t);
    if (h->up) {
        dash_minutes(D_CELL + 3, h->up);
    } else {
        dash_set(D_CELL + 3, "--");
    }
}

static void dash_load(void) {
    static const char days[7][4] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const skies[] = {"No weather yet", "Clear", "Partly cloudy", "Cloudy",
                                        "Fog",            "Rain",  "Snow",          "Storm"};
    /* The time and the weather stay true wherever the keys go; the load is
     * the computer's they go to. */
    const struct host_info all = host_info_get();
    uint32_t day, now = host_clock(&all, k_uptime_get_32(), &day);

    if (now == HOST_CLOCK_NONE) {
        dash_set(D_TIME, "-:--");
        dash_set(D_HALF, "");
        dash_set(D_DATE, "No time yet");
    } else {
        int m = now / 60;

        dash_set(D_TIME, "%d:%02d", (m / 60 + 11) % 12 + 1, m % 60);
        dash_set(D_HALF, m >= 720 ? "PM" : "AM");
        if (day) {
            const struct host_date d = host_date(day);

            dash_set(D_DATE, "%s, %d %.3s %d", days[d.wday], d.mday, month_names[d.month],
                     d.year);
        } else {
            dash_set(D_DATE, "");
        }
    }
    dash.sky = all.sky;
    dash_set(D_PIC, "%d", all.sky);
    if (all.temp != HOST_TEMP_NONE) {
        dash_set(D_TEMP, "%d", all.temp);
        dash_set(D_RANGE, "%d" DEG "/%d" DEG, all.high, all.low);
    } else {
        dash_set(D_TEMP, "--");
        dash_set(D_RANGE, "");
    }
    dash_set(D_SKY, "%s", skies[all.sky & 7]);
    dash_set(D_PLACE, "%s", all.place);

    mu_load(); /* the song, and the cover to draw */
    if (!mu.h.link) {
        mu.h.modes = 0; /* nobody to ask */
    }

    const struct host_info h = mu.h;
    int all_ = (h.mem_all + 5) / 10, used = h.mem_all - h.mem_free;

    if (h.cpu <= 100) {
        dash_set(D_CPU, "%d", h.cpu);
        dash_set(D_CPU_SAYS, h.cpu < 30 ? "Quiet" : h.cpu < 75 ? "Working" : "Busy");
    } else {
        dash_set(D_CPU, "--");
        dash_set(D_CPU_SAYS, "No data");
    }
    if (h.mem <= 100) {
        dash_set(D_MEM, "%d", h.mem);
    } else {
        dash_set(D_MEM, "--");
    }
    if (h.mem_free && used >= 1000) {
        dash_set(D_MEM_SAYS, "%d / %d GB", used / 10, all_);
    } else if (h.mem_free && used > 0) {
        dash_set(D_MEM_SAYS, "%d.%d / %d GB", used / 10, used % 10, all_);
    } else if (h.mem_free) { /* a computer that does not say how much there is */
        dash_set(D_MEM_SAYS, h.mem_free < 1000 ? "%d.%d GB free" : "%d GB free", h.mem_free / 10,
                 h.mem_free % 10);
    } else {
        dash_set(D_MEM_SAYS, h.mem <= 100 ? "In use" : "No data");
    }

    dash_set(D_TITLE, "%s", h.title[0] ? h.title : "Nothing playing");
    dash_set(D_ARTIST, "%s", h.title[0] ? h.artist : "");
    dash_set(D_ALBUM, "%s", h.title[0] ? h.album : "");
    dash_set(D_COVER, "%x %x %x %d %d %d", h.cover, h.accent, h.hue, mu.cov_px, h.playing,
             h.modes);
    dash.fill = h.len ? h.pos * DS->line.w / h.len : 0;
    dash_set(D_FILL, "%d", h.len ? dash.fill : -1);
    dash_set(D_GONE, "%s", mu.gone);
    dash_set(D_LEN, "%s", mu.len);

    dash_cells(&h);
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    dash_set(D_HEAD, "%d%d%d %d", dash.usb, dash.ble, plugged(), zmk_battery_state_of_charge());
#else
    dash_set(D_HEAD, "%d%d", dash.usb, dash.ble);
#endif
}

/* --- shapes, each over whatever the band has there -------------------------- */

static struct rgb rgb_between(struct rgb a, struct rgb b, int t) { /* t of 256 */
    over(&a, b.r, b.g, b.b, t);
    return a;
}

static uint16_t c565(struct rgb c) {
    return RGB(c.r, c.g, c.b);
}

/* Row y of a w x h box is painted: its corners as they were before, `was`
 * the r pixels at either end. */
static void uncorner(uint16_t *out, const uint16_t *was, int y, int w, int h, int r) {
    for (int x = 0; x < r && (y < r || y >= h - r); x++) {
        int a = rr_cover(x, y, w, h, r * 16);

        out[x] = be(mix(be(out[x]), be(was[x]), a));
        out[w - 1 - x] = be(mix(be(out[w - 1 - x]), be(was[2 * r - 1 - x]), a));
    }
}

static void keep_ends(uint16_t *was, const uint16_t *out, int w, int r) {
    memcpy(was, out, r * sizeof(*was));
    memcpy(was + r, out + w - r, r * sizeof(*was));
}

struct dash_card {
    int h;
    struct rgb top, bot, edge; /* from top to bottom, and the line round it */
};

#define PLAIN {21, 21, 25}, {10, 10, 13}, {44, 44, 50}

static void card_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_card *k = ctx;
    struct rgb c = rgb_between(k->top, k->bot, y * 256 / k->h);
    uint16_t was[2 * DA_R], q[4], ec = c565(k->edge);

    keep_ends(was, out, w, DA_R);
    for (int i = 0; i < 4; i++) {
        q[i] = be(pack(&c, i, y));
    }
    for (int x = 0; x < w; x++) {
        out[x] = q[x & 3];
    }
    if (y == 0 || y == k->h - 1) {
        run(out, w, ec);
    } else {
        out[0] = out[w - 1] = be(ec);
        for (int x = 1; x < DA_R && (y < DA_R || y >= k->h - DA_R); x++) {
            int a = rr_cover(x - 1, y - 1, w - 2, k->h - 2, (DA_R - 1) * 16);

            out[x] = be(mix(be(out[x]), ec, a));
            out[w - 1 - x] = be(mix(be(out[w - 1 - x]), ec, a));
        }
    }
    uncorner(out, was, y, w, k->h, DA_R);
}

static void d_card(const struct box *b, const struct dash_card *k) {
    paint_rows(b->x, b->y, b->w, b->h, card_row, k);
}

/* The mountain: inside its card upright; on its side it has none, and the
 * picture's own edges go into the black. */
static void hero_row(int y, int w, uint16_t *out, const void *ctx) {
    const uint16_t *pal = hero_pal[dash_theme];
    uint16_t was[2 * (DA_R - 1)];

    if (UI_LANDSCAPE) {
        const uint8_t *p = hero_side + y * w;

        for (int x = 0; x < w; x++) {
            out[x] = pal[16 + p[x]];
        }
        return;
    }
    const uint8_t *p = hero_up + y * w / 2;

    keep_ends(was, out, w, DA_R - 1);
    for (int x = 0; x < w; x += 2, p++) {
        out[x] = pal[*p >> 4];
        out[x + 1] = pal[*p & 15];
    }
    uncorner(out, was, y, w, sizeof(hero_up) / (HERO_UP_W / 2), DA_R - 1);
}

/* A line down, gone at both ends. */
static void soft_row(int y, int w, uint16_t *out, const void *ctx) {
    out[0] = be(mix(RGB(150, 150, 160), be(out[0]), MIN(y, *(const int *)ctx - 1 - y) * 2 / 3));
}

struct dash_graph_ {
    const int16_t *at;
    int h, from, to; /* the words over it, px across: it steps back there */
    struct rgb c;
};

static void graph_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_graph_ *g = ctx;

    for (int x = 0; x < w; x++) {
        int at = g->at[x], d = y * 16 + 8 - at;
        int a = g->at[MAX(x - 1, 0)], b = g->at[MIN(x + 1, w - 1)];
        /* Where the readings begin there is nothing to lean from. */
        int lean = a == INT16_MAX || b == INT16_MAX ? 0 : abs(b - a) / 2;

        if (at == INT16_MAX || d <= -20 - lean) {
            continue;
        }
        /* Under the line a little of its colour, less the further down. */
        int ink = d > 0 ? 80 * (g->h * 16 - d) / (g->h * 16) * (g->h - y) / g->h : 0;

        if (d < 20 + lean) {
            d = abs(d) * 16 / isqrt(256 + lean * lean); /* across the line, not down it */
            ink = MAX(ink, CLAMP(20 - d, 0, 16) * 16);
        }
        ink = ink * MIN((x + 6) * 3, w) / w; /* the oldest readings are fainter */
        if (g->to > 0) {
            ink = ink * CLAMP(MAX(g->from - x, x - g->to) * 26, 40, 256) / 256;
        }
        struct rgb c = {(be(out[x]) >> 11) * 8, (be(out[x]) >> 5 & 63) * 4,
                        (be(out[x]) & 31) * 8};

        if (ink > 0) {
            over(&c, g->c.r, g->c.g, g->c.b, ink);
            out[x] = be(pack(&c, x, y));
        }
    }
}

struct dash_shape {
    int h, r16, a; /* a of 16 */
    uint16_t c;
    bool rim; /* only its rim, that a card on it leaves to be seen */
};

static void shape_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_shape *s = ctx;
    int r = (s->r16 + 15) / 16;

    if (y >= r && y < s->h - r) {
        r = 0; /* no corner on this row */
    }
    r = MIN(r, w / 2);
    if (s->a == 16) {
        run(out + r, w - 2 * r, s->c);
    } else {
        for (int x = r; x < w - r; x++) {
            if (s->rim && x >= DA_R && y >= DA_R && y < s->h - DA_R) {
                x = MAX(x, w - DA_R);
                if (x >= w - r) {
                    break;
                }
            }
            out[x] = be(mix(s->c, be(out[x]), s->a));
        }
    }
    for (int x = 0; x < r; x++) {
        int a = rr_cover(x, y, w, s->h, s->r16) * s->a / 16;

        if (a) {
            out[x] = be(mix(s->c, be(out[x]), a));
            out[w - 1 - x] = be(mix(s->c, be(out[w - 1 - x]), a));
        }
    }
}

/* A rounded box in one colour, a of 16 of it. */
static void d_shape(int x, int y, int w, int h, int r16, uint16_t c, int a) {
    const struct dash_shape s = {h, r16, a, c};

    paint_rows(x, y, w, h, shape_row, &s);
}

struct dash_words {
    const struct aa_font *f;
    const char *s;
    int track;
    uint16_t c;
    bool bold; /* a second time, most of it, a third of a px on */
};

static void words_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_words *t = ctx;
    int pen = 0;

    for (const char *s = t->s; *s; s++) {
        const struct aa_glyph *g = glyph_of(t->f, *s);
        const uint8_t *bits = t->f->bits + g->off + (y - g->y) * ((g->w + 1) / 2);

        for (int gx = 0, last = 0; y >= g->y && y < g->y + g->h && gx < g->w + t->bold; gx++) {
            int ink = gx == g->w ? 0 : gx & 1 ? bits[gx / 2] & 0xF : bits[gx / 2] >> 4;
            int a = t->bold ? MIN(ink + last * 7 / 16, 15) : ink, x = pen + g->x + gx;

            last = ink;
            if (a && x >= 0 && x < w) {
                out[x] = be(mix(t->c, be(out[x]), a + (a >> 3)));
            }
        }
        pen += g->adv + t->track;
    }
}

/* Text by its capitals' centre: from x, about it, or up to it. */
static void d_words(int x, int cy, enum align al, const struct dash_words *t) {
    int y = text_y(t->f, cy);

    if (off_band(y, t->f->height)) {
        return;
    }
    int w = text_w(t->f, t->s, t->track) + 2; /* a letter may lean out of its width */

    x -= al == AL_CENTER ? w / 2 : al == AL_RIGHT ? w - 2 : 0;
    paint_rows(x, y, w, t->f->height, words_row, t);
}

static void d_text(int x, int cy, enum align al, const struct aa_font *f, const char *s,
                   uint16_t c) {
    const struct dash_words t = {f, s, 0, c};

    d_words(x, cy, al, &t);
}

static void d_bold(int x, int cy, const struct aa_font *f, const char *s, uint16_t c) {
    const struct dash_words t = {f, s, f == &font_m, c, true};

    d_words(x, cy, AL_LEFT, &t);
}

/* The same in the larger of two fonts that fits in w px, or cut to it. Its
 * width, that a line on another row has too. */
static int d_fit(int x, int cy, int w, enum align al, const struct aa_font *f,
                 const struct aa_font *small, const char *s, uint16_t c) {
    char cut[sizeof(dash.s[0]) + 3];

    strcpy(cut, s);
    if (text_w(f, s, 0) > w) {
        f = small;
        fit(cut, f, w);
    }
    d_text(x, cy, al, f, cut, c);
    return text_w(f, cut, 0);
}

struct dash_ink {
    enum dash_icon id;
    struct rgb a, b; /* its colour, top left to bottom right */
};

static void icon_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_ink *k = ctx;
    const uint8_t *bits = dash_icon_bits + dash_icons[k->id].off + y * ((w + 1) / 2);

    for (int x = 0; x < w; x++) {
        int a = x & 1 ? bits[x / 2] & 0xF : bits[x / 2] >> 4;

        if (a) {
            uint16_t c = c565(rgb_between(k->a, k->b, (x + y) * 128 / w));

            out[x] = be(mix(c, be(out[x]), a + (a >> 3)));
        }
    }
}

/* An icon about (cx, cy). */
static void d_icon(enum dash_icon id, int cx, int cy, struct rgb a, struct rgb b) {
    const struct dash_ink k = {id, a, b};
    int n = dash_icons[id].size;

    paint_rows(cx - n / 2, cy - n / 2, n, n, icon_row, &k);
}

/* The weather's picture: enum host_sky, + SKY_NIGHT. Drawn on 48 x 48, DA_SKY
 * on the glass. */
#define SK(v) ((v) * DA_SKY / 48)

static uint16_t sky_px(int x, int y, uint8_t sky, uint16_t bg) {
    bool night = sky & SKY_NIGHT;
    uint16_t c = bg;

    sky &= 7;
    if (sky == SKY_CLEAR || sky == SKY_PARTLY) {
        int cx = SK((sky == SKY_CLEAR ? 24 : 32) * 16), cy = SK((sky == SKY_CLEAR ? 24 : 16) * 16);
        int r = SK((sky == SKY_CLEAR ? 10 : 9) * 16);

        if (night) {
            r += SK(32);
            c = mix(C_CLOUD, c,
                    disc(x, y, cx, cy, r) * (16 - disc(x, y, cx + r / 2, cy - r / 3, r)) / 16);
        } else {
            static const int8_t ray[8][2] = {{16, 0}, {11, 11}, {0, 16}, {-11, 11},
                                             {-16, 0}, {-11, -11}, {0, -16}, {11, -11}};
            int a = disc(x, y, cx, cy, r);

            for (int i = 0; i < 8 && sky == SKY_CLEAR; i++) {
                a = MAX(a, seg_ink(x, y, cx + SK(ray[i][0] * 15), cy + SK(ray[i][1] * 15),
                                   cx + SK(ray[i][0] * 19), cy + SK(ray[i][1] * 19), SK(40)));
            }
            c = mix(C_YELLOW, c, a);
        }
    }
    if (sky == SKY_CLEAR) {
        return c;
    }
    /* A cloud, higher when something falls from it, a gap round it where it
     * hides the sun. */
    int up = (sky >= SKY_FOG ? 0 : 6) * 16;

    for (int grow = sky == SKY_PARTLY ? 24 : 0; grow >= 0; grow -= 24) {
        int a = MAX(MAX(disc(x, y, SK(14 * 16), SK(24 * 16 + up), SK(8 * 16) + grow),
                        disc(x, y, SK(24 * 16), SK(18 * 16 + up), SK(11 * 16) + grow)),
                    disc(x, y, SK(35 * 16), SK(25 * 16 + up), SK(7 * 16) + grow));

        if (x * 16 >= SK(14 * 16) && x * 16 < SK(35 * 16) && y * 16 + 8 >= SK(20 * 16 + up)) {
            /* the clouds' flat foot, where the outer two end */
            a = MAX(a, CLAMP(SK(32 * 16 + up) - y * 16, 0, 16));
        }
        c = mix(grow ? bg : !sky ? C_INK3 : sky >= SKY_RAIN ? RGB(168, 174, 196) : C_CLOUD, c, a);
    }
    for (int i = -1; i <= 1; i++) {
        int px = (24 + i * 9) * 16;

        if (sky == SKY_RAIN) {
            c = mix(C_RAIN, c, seg_ink(x, y, SK(px + 16), SK(37 * 16), SK(px - 32), SK(44 * 16),
                                       SK(40)));
        } else if (sky == SKY_SNOW) {
            c = mix(C_WHITE, c, disc(x, y, SK(px), SK((i ? 38 : 42) * 16), SK(36)));
        } else if (sky == SKY_FOG && i < 1) {
            c = mix(C_CLOUD, c, seg_ink(x, y, SK(12 * 16), SK((43 + i * 5) * 16), SK(36 * 16),
                                        SK((43 + i * 5) * 16), SK(40)));
        }
    }
    if (sky == SKY_STORM) {
        static const int16_t bolt[4][2] = {{27, 28}, {21, 37}, {28, 37}, {22, 46}};

        for (int i = 0; i < 3; i++) {
            c = mix(C_YELLOW, c, seg_ink(x, y, SK(bolt[i][0] * 16), SK(bolt[i][1] * 16),
                                         SK(bolt[i + 1][0] * 16), SK(bolt[i + 1][1] * 16), SK(48)));
        }
    }
    return c;
}

static void sky_row(int y, int w, uint16_t *out, const void *ctx) {
    for (int x = 0; x < w; x++) {
        out[x] = be(sky_px(x, y, dash.sky, be(out[x])));
    }
}

#define DA_COV_R 9

static void dash_cover_row(int y, int w, uint16_t *out, const void *ctx) {
    uint16_t was[2 * DA_COV_R];

    keep_ends(was, out, w, DA_COV_R);
    cover_row(w, y);
    pack_row(mu.cov_row, y, 0, w, out);
    uncorner(out, was, y, w, w, DA_COV_R);
}

/* --- the parts --------------------------------------------------------------- */

/* On the mountain: with a shadow, for what lies on its light side. */
static int hero_text(int x, int cy, int w, enum align al, const struct aa_font *f,
                     const struct aa_font *small, const char *s, uint16_t c) {
    d_fit(x + 1, cy + 1, w, al, f, small, s, C_BLACK);
    return d_fit(x, cy, w, al, f, small, s, c);
}

/* The big digits and the round colon between them; AM or PM on their foot,
 * or where that would be past `end` over them. True if it was. */
static bool dash_clock(int x, int cy, int end) {
    char h[4];
    const char *m = strchr(dash.s[D_TIME], ':') + 1;
    const struct aa_font *half = UI_LANDSCAPE ? &font_s : &font_m;
    int foot = cy + 20; /* the row under them */

    snprintf(h, sizeof(h), "%.*s", (int)(m - 1 - dash.s[D_TIME]), dash.s[D_TIME]);
    d_text(x, cy, AL_LEFT, &font_xl, h, C_WHITE);
    x += text_w(&font_xl, h, 0);
    d_shape(x + 3, foot - 12, 6, 6, 48, C_WHITE, 16);
    d_shape(x + 3, foot - 30, 6, 6, 48, C_WHITE, 16);
    x += 12;
    d_text(x, cy, AL_LEFT, &font_xl, m, C_WHITE);
    x += text_w(&font_xl, m, 0);

    bool over_ = x + 8 + text_w(half, dash.s[D_HALF], 0) > end;

    if (over_) {
        d_text(x + 2, foot - 34, AL_LEFT, &font_xs, dash.s[D_HALF], C_INK2);
    } else {
        d_text(x + (UI_LANDSCAPE ? 5 : 8), foot - glyph_of(half, 'H')->h / 2, AL_LEFT, half,
               dash.s[D_HALF], C_INK2);
    }
    return over_;
}

static void dash_hero(const struct box *b) {
    static const struct dash_card plain = {116, PLAIN};
    static const int soft[2] = {66, 52};
    bool land = UI_LANDSCAPE, wide = text_w(&font_xl, dash.s[D_TIME], 0) > 3 * 32;
    int end = land ? 256 : 303, x = land ? 20 : 21;
    /* the rows of the date, the temperature, the sky and the place */
    int date = land ? 116 : 109, r1 = land ? 70 : 69, r2 = land ? 97 : 95, r3 = land ? 117 : 112;

    if (land) {
        paint_rows(b->x, b->y, HERO_SIDE_W, HERO_SIDE_H, hero_row, NULL);
    } else {
        d_card(b, &plain);
        paint_rows(b->x + 1, b->y + 1, HERO_UP_W, sizeof(hero_up) / (HERO_UP_W / 2), hero_row,
                   NULL);
    }
    if (!dash_clock(land ? wide ? 12 : 20 : 20, land ? 75 : 72, land ? 158 : 201)) {
        paint_rows(land ? 160 : 201, land ? 52 : 50, 1, soft[land], soft_row, &soft[land]);
    }

    d_text(x, date, AL_LEFT, &font_s, dash.s[D_DATE], C_WHITE);
    x += text_w(&font_s, dash.s[D_DATE], 0) + (land ? 5 : 7);
    if (dash.s[D_RANGE][0]) { /* the day's high and low */
        int w = text_w(&font_xs, dash.s[D_RANGE], 0) + 13;

        d_shape(x, date - 8, w, 16, 128, RGB(84, 84, 93), 16);
        d_shape(x + 1, date - 7, w - 2, 14, 112, RGB(15, 15, 18), 16);
        d_text(x + 7, date, AL_LEFT, &font_xs, dash.s[D_RANGE], C_INK2);
        x += w;
    }

    bool known = dash.s[D_TEMP][0] != '-' || dash.s[D_TEMP][1] != '-';
    int left = end - (known ? text_w(&font_s, DEG "C", 0) + 1 : 0);

    if (known) {
        hero_text(end, r1 - 5, 99, AL_RIGHT, &font_s, &font_s, DEG "C", C_WHITE);
    }
    hero_text(left, r1, 99, AL_RIGHT, &font_n, &font_n, dash.s[D_TEMP], C_WHITE);
    left -= text_w(&font_n, dash.s[D_TEMP], 0) + DA_SKY + 4;
    paint_rows(MIN(left, land ? 167 : 222), r1 - (land ? 19 : 18), DA_SKY, DA_SKY, sky_row, NULL);
    hero_text(end, r2, 99, AL_RIGHT, &font_s, &font_xs, dash.s[D_SKY], C_INK2);
    if (dash.s[D_PLACE][0]) {
        int room = land ? end - x - 18 : 68; /* clear of the summit */
        int w = hero_text(end, r3, room, AL_RIGHT, &font_s, &font_xs, dash.s[D_PLACE], C_INK2);

        d_icon(DI_PIN, end - w - 9, r3, d_grey, d_grey);
    }
}

static void dash_load_card(int k, const char *name, enum dash_icon icon) {
    static const struct dash_card plain[2] = {{62, PLAIN}, {60, PLAIN}};
    const struct box *b = &DA[DA_CPU + k], g = dash_graph(k);
    bool land = UI_LANDSCAPE;
    int i = k ? D_MEM : D_CPU, x = b->x + (land ? 42 : 52), y = b->y + (land ? 14 : 13);
    int w = text_w(&font_xs, dash.s[i + 1], 0), last = dash.curve[k][g.w - 1];
    struct dash_graph_ c = {dash.curve[k], g.h, 0, 0, k ? DT->b : DT->a};
    bool known = dash.s[i][0] != '-';

    d_card(b, &plain[land]);
    if (land) { /* the number may lie over it, */
        c.from = -g.w;
        c.to = x + text_w(&font_n, dash.s[i], 0) + 10 - g.x;
    } else if (k) { /* or the words */
        c.from = x - g.x - 4;
        c.to = x - g.x + w + 4;
    }
    paint_rows(g.x, g.y, g.w, g.h, graph_row, &c);
    if (!land && last != INT16_MAX) { /* now */
        d_shape(g.x + g.w - 4, g.y + last / 16 - 2, 5, 5, 40, c565(c.c), 16);
    }
    d_icon(icon, b->x + (land ? 22 : 26), b->y + (land ? 28 : 24), d_grey, d_grey);
    d_text(x, y, AL_LEFT, &font_s, name, C_INK2);
    d_text(x - 1, y + 17, AL_LEFT, &font_n, dash.s[i], C_WHITE);
    if (known) {
        d_text(x + 1 + text_w(&font_n, dash.s[i], 0), y + 19, AL_LEFT, &font_s, "%", C_WHITE);
    }
    if (land || k) {
        d_text(x, y + (land ? 35 : 36), AL_LEFT, &font_xs, dash.s[i + 1], C_INK2);
    } else {
        d_text(b->x + b->w - 9, y, AL_RIGHT, &font_xs, dash.s[i + 1], C_INK3);
    }
}

/* A tile, More the fifth. */
static struct box dash_tile(int i) {
    const struct box *b = &DA[DA_KEYS];

    if (i == 4) {
        return UI_LANDSCAPE ? (struct box){243, b->y, 57, b->h} : (struct box){262, b->y, 51, b->h};
    }
    return UI_LANDSCAPE ? (struct box){b->x + i * 58, b->y, 53, b->h}
                        : (struct box){b->x + i * 62, b->y, 56, b->h};
}

/* Held, a tile is lighter; Music is lit. */
static void dash_tile_card(const struct box *t, bool lit, bool held) {
    struct dash_card k = {t->h, PLAIN};

    if (lit) {
        for (int i = DA_GLOW; i > 0; i--) { /* a little of it on the black round it */
            const struct dash_shape s = {t->h + 2 * i, (DA_R + i) * 16, i > 3 ? 1 : i > 1 ? 2 : 3,
                                         c565(DT->a), true};

            paint_rows(t->x - i, t->y - i, t->w + 2 * i, t->h + 2 * i, shape_row, &s);
        }
        k.top = rgb_between(d_black, DT->a, 92);
        k.bot = rgb_between(d_black, DT->a, 34);
        k.edge = rgb_between(DT->a, d_white, 30);
    }
    if (held) {
        k.top = rgb_between(k.top, d_white, 70);
        k.bot = rgb_between(k.bot, d_white, 50);
        k.edge = rgb_between(k.edge, d_white, 90);
    }
    d_card(t, &k);
}

static void dash_tiles(void) {
    const struct box m = dash_tile(4);
    bool land = UI_LANDSCAPE, held = dash.held == DH_MORE;
    int cx = m.x + (land ? 24 : 21);

    for (int i = 0; i < 4; i++) {
        const struct box t = dash_tile(i);
        int n = i + 4 * dash.more;
        bool lit = n == DT_MUSIC;

        if (off_box(t.x - DA_GLOW, t.y - DA_GLOW, t.w + 2 * DA_GLOW, t.h + 2 * DA_GLOW)) {
            continue;
        }
        dash_tile_card(&t, lit, dash.held == DH_TILE + i);
        d_icon(dash_tiles_[n].icon, t.x + t.w / 2, t.y + (land ? 22 : 19),
               lit ? rgb_between(DT->a, d_white, 56) : d_grey,
               lit ? rgb_between(DT->a, d_white, 56) : d_grey);
        d_text(t.x + t.w / 2, t.y + t.h - 12, AL_CENTER, &font_xs, dash_tiles_[n].name, C_WHITE);
    }
    if (land) {
        dash_tile_card(&m, false, held);
    } else {
        d_shape(258, m.y + 4, 1, 42, 0, C_LINE, 16);
        if (held) {
            d_shape(m.x, m.y, m.w, m.h, DA_R * 16, C_WHITE, 2);
        }
    }
    d_icon(DI_MORE, cx, m.y + (land ? 22 : 19), d_grey, d_grey);
    d_text(cx, m.y + m.h - 12, AL_CENTER, &font_xs, dash.more ? "Back" : "More", C_WHITE);
    d_icon(DI_CHEVRON, m.x + (land ? 47 : 42), m.y + (land ? 28 : 24), d_grey, d_grey);
}

/* A key of the song's: 0 shuffle, 1 back, 2 play, 3 next, 4 repeat. Of no
 * width where there is none. */
static struct box dash_key(int i) {
    int r = i == 2 ? DS->play_r + 2 : DS->r, x = DS->key[i];

    return x ? (struct box){x - r, DS->keys - r, 2 * r, 2 * r} : (struct box){0};
}

/* Shuffle, or repeat: in the accent while on, faint where the player does
 * not let it be changed. */
static void dash_mode(int i, struct rgb acc) {
    const struct box k = dash_key(i);
    int m = mu.h.modes, repeat = m >> HOST_REPEAT_AT & 3;
    bool can = m & (i ? HOST_REPEAT : HOST_SHUFFLE), on = i ? repeat : m & HOST_SHUFFLE_ON;
    struct rgb c = !can ? d_off : on ? acc : (struct rgb){168, 169, 178};

    if (!k.w) {
        return;
    }
    d_icon(i ? DI_REPEAT : DI_SHUFFLE, k.x + k.w / 2, k.y + k.h / 2, c, c);
    if (can && i && repeat == HOST_REPEAT_ONE) {
        d_text(k.x + k.w / 2 + 12, k.y + k.h / 2 + 8, AL_CENTER, &font_xs, "1", c565(c));
    }
}

/* The title, in two lines where there is no room for it in one and the
 * words have a place to part. The rows it took. */
static int dash_title(void) {
    char one[sizeof(dash.s[0]) + 3];
    const char *s = dash.s[D_TITLE], *cut = NULL;
    int x = DS->x, w = DS->w, y = DS->title;

    if (text_w(&font_m, s, 1) <= w) {
        d_bold(x, y, &font_m, s, C_WHITE);
        return 1;
    }
    for (const char *p = s; UI_LANDSCAPE && *p; p++) {
        snprintf(one, sizeof(one), "%.*s", (int)(p - s), s);
        if (*p == ' ' && p > s && text_w(&font_s, one, 0) <= w) {
            cut = p;
        }
    }
    if (cut && text_w(&font_s, s, 0) > w) {
        snprintf(one, sizeof(one), "%.*s", (int)(cut - s), s);
        d_bold(x, y - 3, &font_s, one, C_WHITE);
        s = cut + 1;
        y += 11;
    }
    strcpy(one, s);
    fit(one, &font_s, w);
    d_bold(x, y, &font_s, one, C_WHITE);
    return 1 + (y != DS->title);
}

/* In the cover's own colour, as the music screen is; the theme's without. */
static void dash_play(void) {
    static const uint8_t icon[2][3] = {{DI_PREV, DI_PLAY, DI_NEXT},
                                       {DI_PREV_S, DI_PLAY_S, DI_NEXT_S}};
    const struct dash_song *d = DS;
    const struct box *b = &DA[DA_PLAY], *l = &d->line;
    bool land = UI_LANDSCAPE, two;
    const struct rgb acc = mu.h.cover ? mu.acc : DT->a;
    struct dash_card c = {b->h, PLAIN};
    int half = land ? d->w : 94; /* the keys are beside the last two lines */
    struct rgb face = {15, 14, 20};

    if (mu.h.cover) {
        c.top = rgb_between(c.top, mu.hue, DA_TINT);
        c.bot = rgb_between(c.bot, mu.hue, DA_TINT / 2);
        c.edge = rgb_between(c.edge, mu.hue, DA_TINT);
    }
    d_card(b, &c);
    paint_rows(d->cov.x, d->cov.y, d->cov.w, d->cov.h, dash_cover_row, NULL);
    d_icon(DI_EQ, d->x + 7, d->cap, acc, acc);
    d_text(d->x + (land ? 18 : 20), d->cap, AL_LEFT, &font_xs,
           mu.h.playing ? "Now playing" : mu.h.title[0] ? "Paused" : "Music", C_INK2);
    if (!land) {
        d_icon(DI_BARS, 297, 240, d_grey, d_off);
    }
    two = dash_title() > 1;
    d_fit(d->x, d->artist + (two ? 7 : 0), half, AL_LEFT, &font_s, &font_xs, dash.s[D_ARTIST],
          C_INK2);
    d_fit(d->x, d->album + (two ? 5 : 0), half, AL_LEFT, &font_xs, &font_xs, dash.s[D_ALBUM],
          C_INK3);

    d_shape(l->x, l->y, l->w, l->h, 24, RGB(56, 56, 63), 16);
    if (dash.s[D_FILL][0] != '-') {
        int at = l->x + CLAMP(dash.fill, 4, l->w - 4);

        d_shape(l->x, l->y, at - l->x, l->h, 24, c565(acc), 16);
        d_shape(at - 4, l->y - 3, 8, 8, 64, C_WHITE, 16);
        d_shape(at - 2, l->y - 1, 4, 4, 32, c565(acc), 16);
        d_text(l->x, d->times, AL_LEFT, &font_xs, dash.s[D_GONE], C_INK2);
        d_text(l->x + l->w, d->times, AL_RIGHT, &font_xs, dash.s[D_LEN], C_INK2);
    }

    dash_mode(0, acc);
    dash_mode(4, acc);
    for (int i = 0; i < 5; i++) {
        const struct box k = dash_key(i);
        int cx = d->key[i], cy = d->keys, r = d->play_r;

        if (!k.w) {
            continue;
        }
        if (i == 2) { /* a ring, and a breath of it round it */
            d_shape(cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4, (r + 2) * 16, c565(acc), 2);
            d_shape(cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2, (r + 1) * 16, c565(acc), 4);
            d_shape(cx - r, cy - r, 2 * r, 2 * r, r * 16, c565(acc), 16);
            d_shape(cx - r + 2, cy - r + 2, 2 * r - 4, 2 * r - 4, (r - 2) * 16, c565(face), 16);
        } else if (i == 1 || i == 3) {
            d_shape(k.x, k.y, k.w, k.h, k.w * 8, RGB(38, 38, 44), 16);
        }
        if (dash.held == DH_SHUFFLE + i) {
            d_shape(k.x, k.y, k.w, k.h, k.w * 8, C_WHITE, 5);
        }
        if (i >= 1 && i <= 3) {
            uint8_t id = i == 2 && mu.h.playing ? land ? DI_PAUSE_S : DI_PAUSE : icon[land][i - 1];

            d_icon(id, cx + (id == DI_PLAY || id == DI_PLAY_S), cy, d_white, d_white);
        }
    }
}

/* One of the strip's four: upright they stand in a row, and on its side two
 * by two, the first two on the left. */
static struct box dash_cell(int i) {
    static const int16_t at[5] = {7, 110, 186, 236, 313};
    const struct box *b = &DA[DA_FOOT];

    if (UI_LANDSCAPE) {
        return (struct box){i < 2 ? b->x : 405, b->y + (i & 1 ? 29 : 0), i < 2 ? 97 : 67,
                            i & 1 ? 28 : 29};
    }
    if (dash.foot) {
        return (struct box){b->x + i * 76, b->y, 76 + 2 * (i == 3), b->h};
    }
    return (struct box){at[i], b->y, at[i + 1] - at[i], b->h};
}

static void dash_foot(void) {
    static const struct dash_card plain[2] = {{42, PLAIN}, {57, PLAIN}};
    static const uint8_t icon[DASH_FEET][4] = {
        {DI_LAPTOP, 0, DI_THERMOMETER, DI_CLOCK},
        {DI_DISK, DI_NETWORK, DI_BOLT, DI_CLOCK},
        {DI_SPEAKER, DI_PALETTE, DI_RAMFREE, DI_STOPWATCH}};
    const struct box *b = &DA[DA_FOOT];
    bool land = UI_LANDSCAPE, first = !dash.foot;

    d_card(b, &plain[land]);
    if (dash.held == DH_FOOT) {
        d_shape(b->x, b->y, b->w, b->h, DA_R * 16, C_WHITE, 1);
    }
    for (int i = 0; i < 4; i++) {
        const struct box q = dash_cell(i);
        uint8_t id = first && i == 1 ? dash.out : icon[dash.foot][i];
        int cy = q.y + (land ? 14 + (i & 1 ? -1 : 1) : 21), up = land ? 6 : 8;
        int in = !land ? (i ? 12 : 15) + (id == DI_CLOCK) : i < 2 ? 13 : 8; /* the icon's middle */
        int x = q.x + (!land && first ? i == 0 ? 30 : i == 1 ? 23 : i == 2 ? 19 : 25
                       : !land        ? 25
                       : i < 2        ? 27
                                      : 17);
        const char *s = dash.s[D_CELL + i];
        int end = q.x + q.w - (i == 3 || (land && i == 2) ? 6 : 2), w = end - x;
        struct rgb tint = id == DI_CLOCK ? d_grey : DT->b;

        if (off_box(q.x, q.y, q.w, q.h)) {
            continue;
        }
        if (first && !i) { /* the computer, and whether it is heard */
            w -= 11;
            /* Windows' own names differ only after this, where no room is left. */
            if (!strncmp(s, "DESKTOP-", 8) && text_w(&font_xs, s, 0) > w) {
                s += 8;
            }
        }
        d_icon(id, q.x + in, cy, tint, tint);
        d_fit(x, cy - up, first && !i ? w + 11 : w, AL_LEFT, &font_xs, &font_xs, dash.s[D_CAP + i],
              C_INK2);
        w = d_fit(x, cy + (land ? 6 : 7), w, AL_LEFT, &font_xs, &font_xs, s,
                  !first || i != 1 ? C_WHITE : dash.linked ? c565(DT->b) : C_INK3);
        if (first && !i) {
            d_shape(x + w + 4, cy + 4, 6, 6, 48, dash.here ? C_GREEN : C_FILL, 16);
        }
        if (dash.foot == 1 && !i && dash.disk <= 100) {
            int full = 18 * dash.disk / 100;

            d_shape(x + w + 5, cy + (land ? 4 : 5), 18, 4, 32, C_LINE, 16);
            d_shape(x + w + 5, cy + (land ? 4 : 5), MAX(full, 4), 4, 32,
                    dash.disk < 90 ? c565(DT->b) : C_YELLOW, 16); /* nearly full */
        }
        if (i && (!land || i == 2)) {
            d_shape(q.x, b->y + 7, 1, b->h - 14, 0, C_LINE, 16);
        } else if (land && i == 3) {
            d_shape(q.x, b->y + 7, 1, b->h - 14, 0, C_LINE, 16);
        }
    }
    for (int i = 0; i < DASH_FEET; i++) { /* there is more to it: which of the three this is */
        d_shape(b->x + b->w / 2 - 8 + i * 6, b->y + b->h - 4, 4, 2, 16,
                i == dash.foot ? c565(DT->a) : C_DOT, 16);
    }
}

/* The name with its three-bar E, and what the touchpad talks over. */
static void dash_head(const struct box *b) {
    static const struct rgb lit = {245, 245, 247};
    bool land = UI_LANDSCAPE;
    const int cy = 19, tr = land ? 3 : 2, e = land ? 9 : 8;
    const struct aa_font *f = land ? &font_s : &font_xs;
    int x = land ? 17 : 13;
    struct dash_words t = {&font_m, "N", tr, C_WHITE, true};

    if (off_band(b->y, b->h)) {
        return;
    }
    d_shape(GRAB_X, 5, 36, 3, 24, C_GRAY3, 16);
    d_words(x, cy, AL_LEFT, &t);
    x += text_w(&font_m, "N", 0) + tr;
    for (int i = 0; i < 3; i++) {
        d_shape(x, cy - 6 + i * 5, e, 2, 0, C_WHITE, 16);
    }
    x += e + tr + 1;
    t.s = "XUS";
    d_words(x, cy, AL_LEFT, &t);
    x += text_w(&font_m, "XUS", tr) + (land ? 11 : 6);
    d_shape(x, cy - 7, 1, 14, 0, C_LINE, 16);
    t = (struct dash_words){&font_xs, "VAIBHAV TECH", land ? 2 : 0, C_INK2};
    d_words(x + (land ? 12 : 6), cy, AL_LEFT, &t);

    x = b->w - (land ? 16 : 8);
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    char s[6];
    int pct = zmk_battery_state_of_charge();

    x -= 25;
    battery_icon(x, cy - 6, pct, C_BLACK);
    snprintf(s, sizeof(s), "%d%%", pct);
    x -= land ? 5 : 4;
    d_text(x, cy, AL_RIGHT, land || pct < 100 ? &font_s : &font_xs, s, C_WHITE);
    x -= text_w(land || pct < 100 ? &font_s : &font_xs, s, 0) + (land ? 9 : 5);
    if (land) {
        d_shape(x, cy - 7, 1, 14, 0, C_LINE, 16);
        x -= 9;
    }
#endif
    d_text(x, cy, AL_RIGHT, f, "BLE", dash.ble ? C_WHITE : C_INK3);
    x -= text_w(f, "BLE", 0) + (land ? 9 : 7);
    d_icon(DI_BLUETOOTH_S, x, cy, dash.ble ? DT->b : d_off, dash.ble ? DT->b : d_off);
    x -= land ? 16 : 11;
    d_text(x, cy, AL_RIGHT, f, "USB", dash.usb ? C_WHITE : C_INK3);
    x -= text_w(f, "USB", 0) + (land ? 10 : 8);
    d_icon(DI_USB_S, x, cy, dash.usb ? lit : d_off, dash.usb ? lit : d_off);
}

/* A dot for each page, this one lit, and a line to either side. */
static void dash_dots(void) {
    int n = ALL_PAGES, y = UI_LANDSCAPE ? 304 : 464, x = UI_W / 2 - n * 6;

    for (int i = 0; i < n; i++) {
        int r = i == n - 1 ? 7 : 5;

        d_shape(x + i * 12 + 6 - r / 2, y - r / 2, r, r, r * 8, r == 7 ? c565(DT->a) : C_DOT, 16);
    }
    d_shape(10, y, x - 18, 1, 0, C_LINE, 16);
    d_shape(x + n * 12 + 8, y, UI_W - 10 - (x + n * 12 + 8), 1, 0, C_LINE, 16);
}

static void dash_page(void) {
    fill(0, 0, UI_W, UI_H, C_BLACK);
    dash_head(&DA[DA_HEAD]);
    /* On its side the mountain's foot is behind the two cards after it. */
    if (!off_box(DA[DA_HERO].x, DA[DA_HERO].y, DA[DA_HERO].w, DA[DA_HERO].h + 24)) {
        dash_hero(&DA[DA_HERO]);
    }
    if (!off_band(DA[DA_CPU].y, DA[DA_CPU].h)) {
        dash_load_card(0, "CPU", DI_CHIP);
        dash_load_card(1, "RAM", DI_RAM);
    }
    if (!off_box(DA[DA_PLAY].x, DA[DA_PLAY].y, DA[DA_PLAY].w, DA[DA_PLAY].h)) {
        dash_play();
    }
    if (!off_box(DA[DA_KEYS].x - DA_GLOW, DA[DA_KEYS].y - DA_GLOW, DA[DA_KEYS].w + 2 * DA_GLOW,
                 DA[DA_KEYS].h + 2 * DA_GLOW)) {
        dash_tiles();
    }
    if (!off_box(DA[DA_FOOT].x, DA[DA_FOOT].y, DA[DA_FOOT].w, DA[DA_FOOT].h)) {
        dash_foot();
    }
    dash_dots();
}

/* --- when -------------------------------------------------------------------- */

static struct box dash_area(int a) {
    if (a == DA_LINE) {
        const struct box *l = &DS->line;

        return (struct box){l->x - 2, l->y - 4, l->w + 5, DS->times + 8 - l->y + 4};
    }
    return a < DA_CARDS ? DA[a] : dash_cell(a - DA_CELL);
}

/* Put together again what is in b, and send only that. */
static void dash_again(struct box b) {
    cover_begin();
    compose_box(b.x, b.y, b.w, b.h, dash_page);
}

static void dash_curves(void) {
    dash_curve(0);
    dash_curve(1);
}

/* The areas that changed. */
static void dash_update(void) {
    dash_load();

    uint32_t news = dash.news;

    dash.news = 0;
    if (news & BIT(DA_PLAY)) {
        news &= ~BIT(DA_LINE); /* it is in it */
    }
    if (news & (BIT(DA_CPU) | BIT(DA_MEM))) {
        dash_curves();
    }
    for (int a = 0; a < DA_COUNT; a++) {
        if (news & BIT(a)) {
            dash_again(dash_area(a));
        }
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
    dash.held = DH_NONE; /* a finger from before this page was drawn */
    dash_load();
    dash_curves();
    dash.news = 0;
    cover_begin();
    compose(0, UI_H, dash_page);
    k_work_reschedule_for_queue(&ui_q, &dash_tick, K_SECONDS(1));
}

/* --- touch ------------------------------------------------------------------- */

static bool in_box(int x, int y, const struct box *b) {
    return inside(x, y, b->x, b->y, b->w, b->h);
}

/* Which of the song's keys: the nearest across, all of the row's height. */
static int dash_key_at(int x) {
    int at = 2;

    for (int i = 0; i < 5; i++) {
        if (DS->key[i] && abs(x - DS->key[i]) < abs(x - DS->key[at])) {
            at = i;
        }
    }
    return DH_SHUFFLE + at;
}

static int dash_hit(int x, int y) {
    const struct box *k = &DA[DA_KEYS], *p = &DA[DA_PLAY];
    int from = UI_LANDSCAPE ? p->x : 216; /* the keys', across */

    if (y >= k->y - 4 && y < k->y + k->h + 4 && x >= k->x && x < k->x + k->w) {
        return x >= dash_tile(4).x - 3
                   ? DH_MORE
                   : DH_TILE + MIN((x - k->x) / (UI_LANDSCAPE ? 58 : 62), 3);
    }
    if (in_box(x, y, p)) {
        int top = DS->keys - DS->play_r - 5, end = top + 2 * DS->play_r + 10;

        /* The keys are drawn smaller than a finger is: all of the row round
         * them is theirs, and a little round that nothing: a near miss of a
         * key turns no page. */
        if (x >= from && y >= top && (UI_LANDSCAPE || y < end)) {
            return dash_key_at(x);
        }
        if (x >= DS->line.x && y >= DS->line.y - 6) {
            return DH_NONE; /* the line and its times: not the song */
        }
        return x >= from - 10 && y >= top - 8 ? DH_NONE : DH_SONG;
    }
    return in_box(x, y, &DA[DA_HERO]) ? DH_THEME : in_box(x, y, &DA[DA_FOOT]) ? DH_FOOT : DH_NONE;
}

/* What is held is drawn so. */
static void dash_hold(int t) {
    int was = dash.held;

    dash.held = t;
    for (int i = 0; i < 2 && was != t; i++) {
        int h = i ? t : was;

        if (h >= DH_TILE && h <= DH_MORE) {
            dash_again(dash_tile(h - DH_TILE));
        } else if (h >= DH_SHUFFLE && h <= DH_REPEAT) {
            dash_again(dash_key(h - DH_SHUFFLE));
        } else if (h == DH_FOOT) {
            dash_again(DA[DA_FOOT]);
        }
    }
}

static void dash_go(int tile) {
    switch (tile) {
    case DT_SET:
        draw_settings();
        return;
    case DT_TYPE:
        draw_type();
        return;
    case DT_PANEL:
        draw_panel();
        return;
    }
    deck_page = tile == DT_APPS    ? 0
                : tile == DT_MUSIC ? MUSIC_PAGE
                : tile == DT_GAMES ? PAD_PAGE
                : tile == DT_TV    ? REMOTE_PAGE
                                   : DIAL_PAGE;
    draw_deck();
}

static void dash_act(int t) {
    switch (t) {
    case DH_SONG:
        dash_go(DT_MUSIC);
        break;
    case DH_MORE: {
        const struct box *b = &DA[DA_KEYS];

        dash.more = !dash.more;
        dash_again((struct box){b->x - DA_GLOW, b->y - DA_GLOW, b->w + DA_GLOW,
                                b->h + 2 * DA_GLOW});
        break;
    }
    case DH_BACK:
    case DH_NEXT:
        music_key(t == DH_BACK ? MUSIC_PREV : MUSIC_NEXT);
        break;
    case DH_SHUFFLE: /* the companion does these: asked only where it can */
        if (mu.h.modes & HOST_SHUFFLE) {
            music_key(MUSIC_SHUFFLE);
        }
        break;
    case DH_REPEAT:
        if (mu.h.modes & HOST_REPEAT) {
            music_key(MUSIC_REPEAT);
        }
        break;
    case DH_PLAY:
        music_key(MUSIC_PLAY);
        if (mu.h.title[0]) { /* at once; the computer's word follows */
            host_info_play(!mu.h.playing);
            dash_update();
        }
        break;
    case DH_THEME:
        dash_theme = (dash_theme + 1) % DASH_THEMES;
#if IS_ENABLED(CONFIG_SETTINGS)
        settings_save_one("nexus_ui/theme", &dash_theme, sizeof(dash_theme));
#endif
        draw_dash();
        break;
    case DH_FOOT:
        dash.foot = (dash.foot + 1) % DASH_FEET;
        dash_load();
        dash.news &= ~(0xFu << DA_CELL);
        dash_again(DA[DA_FOOT]);
        break;
    default:
        dash_go(t - DH_TILE + 4 * dash.more);
        break;
    }
}

/* A finger on the dashboard. True if its lift pressed something; until then
 * it may still turn the page or pull (deck_touch). The page is looked at more
 * than touched, so but for the song's keys, a touch that lights the dimmed
 * screen, or a hand that rested on it, presses nothing. */
static bool dash_touch(enum ui_touch phase, int16_t x, int16_t y) {
    bool key = dash.held >= DH_SHUFFLE && dash.held <= DH_REPEAT;

    if (phase == UI_DOWN) {
        int t = dash_hit(x, y);

        dash.since = k_uptime_get_32();
        dash_hold(dim_touch && (t < DH_SHUFFLE || t > DH_REPEAT) ? DH_NONE : t);
    } else if (phase == UI_MOVE && !still()) {
        dash_hold(DH_NONE);
    } else if (phase == UI_UP && dash.held) {
        int t = dash.held;

        dash_hold(DH_NONE);
        if (key || k_uptime_get_32() - dash.since < DA_REST_MS) {
            dash_act(t);
        }
        return true;
    }
    return false;
}
