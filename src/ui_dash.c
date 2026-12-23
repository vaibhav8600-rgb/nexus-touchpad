/*
 * The dashboard: the shortcut pad's last page. Included by ui.c after
 * ui_music.c, for their painting helpers.
 *
 * The time over a landscape with the weather, the computer's load as it has
 * been for two minutes, which computer it is and how the touchpad reaches
 * it, ways to the other pages, the song, and a strip of smaller numbers.
 * Everything on it was measured or said by somebody: what nobody said is a
 * dash. The time, the load, the weather and the song come from the computer
 * through the dongle (host_info.h); the rest is the touchpad's own.
 *
 * Two themes, violet and teal, each with its landscape (dash_aa.h): a tap on
 * the landscape goes to the other.
 *
 * One function draws the page, whatever lies on what (dash_page). Every line
 * is kept as last drawn, and once a second only the areas where one reads
 * differently are put together and sent again (compose_box).
 */
#include "dash_aa.h"

#if IS_ENABLED(CONFIG_TEMP_NRF5)
#include <zephyr/drivers/sensor.h>
#endif

/* What is drawn again on its own: the cards, then parts of them. */
enum {
    DA_HERO, DA_CPU, DA_MEM, DA_DEV, DA_LINK, DA_KEYS, DA_PLAY, DA_FOOT, DA_CARDS,
    DA_LINE = DA_CARDS, /* how far the song is */
    DA_CELL,            /* four of the strip's */
    DA_COUNT = DA_CELL + 4
};

static const struct box da_box[2][DA_CARDS] = {
    {{10, 38, 300, 84}, {10, 127, 147, 56}, {163, 127, 147, 56}, {10, 373, 147, 34},
     {163, 373, 147, 34}, {10, 292, 300, 76}, {10, 188, 300, 99}, {10, 412, 300, 34}},
    {{12, 38, 252, 92}, {12, 136, 123, 60}, {141, 136, 123, 60}, {12, 202, 123, 40},
     {141, 202, 123, 40}, {270, 38, 198, 86}, {270, 130, 198, 112}, {12, 248, 456, 46}},
};

#define DA (da_box[UI_LANDSCAPE])
#define DA_R 10   /* a card's corners */
#define DA_SKY 48 /* the weather's picture */
#define DA_N 40   /* readings a graph shows, */
#define DA_EACH_MS 3000 /* one of these apart */
#define DA_GRAPH 20     /* its height */
#define DA_REST_MS 800  /* a finger down this long rests: no tap */
#define DA_TINT 80      /* of 256: how much of the cover's colour the song's card has */

#define C_YELLOW RGB(255, 204, 0)
#define C_CLOUD RGB(228, 232, 244)
#define C_RAIN RGB(100, 180, 255)

struct dash_look {
    uint16_t bg;                /* the page */
    struct rgb top, bot;        /* a card, from top to bottom */
    struct rgb edge, edge2;     /* and the line round it */
    struct rgb a, b;            /* the two accents */
    uint16_t grey;
};

static const struct dash_look dash_looks[2] = {
    {RGB(4, 6, 18), {30, 34, 66}, {14, 17, 38}, {84, 98, 168}, {38, 42, 74}, {62, 170, 255},
     {158, 104, 255}, RGB(160, 164, 192)},
    {RGB(2, 10, 14), {20, 42, 52}, {9, 22, 30}, {56, 128, 138}, {24, 52, 60}, {48, 190, 220},
     {66, 226, 164}, RGB(150, 176, 182)},
};

#define DT (&dash_looks[dash_theme])

enum {
    D_TIME, D_HALF, D_DATE, D_TEMP, D_SKY, D_PLACE, D_RANGE, D_PIC, /* the hero card */
    D_CPU, D_CPU_SAYS, D_MEM, D_MEM_SAYS,
    D_DEV_CAP, D_DEV, D_LINK_CAP, D_LINK, D_LINK_TO,
    D_TITLE, D_ARTIST, D_ALBUM, D_COVER,
    D_FILL, D_GONE, D_LEN,
    D_CELL, /* four */
    D_COUNT = D_CELL + 4
};

static const uint8_t da_of[D_COUNT] = {
    [D_CPU] = DA_CPU,       [D_CPU_SAYS] = DA_CPU, [D_MEM] = DA_MEM,      [D_MEM_SAYS] = DA_MEM,
    [D_DEV_CAP] = DA_DEV,   [D_DEV] = DA_DEV,      [D_LINK_CAP] = DA_LINK, [D_LINK] = DA_LINK,
    [D_LINK_TO] = DA_LINK,  [D_TITLE] = DA_PLAY,   [D_ARTIST] = DA_PLAY,  [D_ALBUM] = DA_PLAY,
    [D_COVER] = DA_PLAY,    [D_FILL] = DA_LINE,    [D_GONE] = DA_LINE,    [D_LEN] = DA_LINE,
    [D_CELL] = DA_CELL,     [D_CELL + 1] = DA_CELL + 1,
    [D_CELL + 2] = DA_CELL + 2, [D_CELL + 3] = DA_CELL + 3,
}; /* the others: DA_HERO */

/* What a finger can be on. */
enum {
    DH_NONE, DH_APPS, DH_MUSIC, DH_GAMES, DH_SET, /* the tiles, in order */
    DH_ALL, DH_BACK, DH_PLAY, DH_NEXT, DH_SONG, DH_THEME, DH_FOOT
};

static struct {
    char s[D_COUNT][HOST_TEXT + 4];
    uint32_t news;  /* bit n: area n is not as it is on the glass */
    uint8_t sky, out, disk;
    bool here;      /* the computer is there */
    bool more;      /* the strip is about the touchpad itself */
    uint8_t held;   /* DH_* under the finger */
    uint32_t since; /* when it came down */
    int fill;       /* the song's line, px */
    uint8_t was[2][DA_N]; /* the CPU's load and the memory's, oldest first; 255: none */
    uint32_t was_at;
    int16_t curve[2][148];  /* their graphs: a column's height, 1/16 px down the card */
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
 * every ten seconds. */
static int pad_temp(void) {
    static int t = -100;
#if IS_ENABLED(CONFIG_TEMP_NRF5)
    static const struct device *const dev = DEVICE_DT_GET_ONE(nordic_nrf_temp);
    static int64_t next;
    struct sensor_value v;

    if (k_uptime_get() >= next && device_is_ready(dev)) {
        next = k_uptime_get() + 10000;
        t = !sensor_sample_fetch(dev) && !sensor_channel_get(dev, SENSOR_CHAN_DIE_TEMP, &v)
                ? v.val1
                : -100;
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

/* A graph's curve across its card: smooth, and never past a reading. As a
 * sparkline's, its scale fits what it shows, 20 points at least: the number
 * over it says how much. */
static void dash_curve(int k, const struct box *b) {
    const uint8_t *was = dash.was[k];
    int lo = 100, hi = 0;

    for (int i = 0; i < DA_N; i++) {
        if (was[i] <= 100) {
            lo = MIN(lo, was[i]);
            hi = MAX(hi, was[i]);
        }
    }
    lo = MAX(lo - 6, 0);
    hi = MAX(hi, lo + 20);
    for (int x = 0; x < b->w; x++) {
        int at = x * (DA_N - 2) * 64 / b->w, i = at >> 6, t = at & 63; /* 1/64 of a step */
        const uint8_t *v = was + i;

        if (v[0] > 100 || v[1] > 100 || v[2] > 100 || dash.s[k ? D_MEM : D_CPU][0] == '-') {
            dash.curve[k][x] = INT16_MAX;
            continue;
        }
        int y = v[0] * (64 - t) * (64 - t) + v[1] * (4096 + 128 * t - 2 * t * t) + v[2] * t * t;

        dash.curve[k][x] = (b->h - 3) * 16 -
                           (y / 32 - lo * 256) * (DA_GRAPH * 16) / ((hi - lo) * 256);
    }
}

/* The music card: how it lies upright and on its side. The keys are under
 * the song's line, and that runs between its two times. */
static const struct dash_song {
    uint8_t cov, cov_y;                /* the cover, 9 px in */
    uint8_t cap, title, artist, album; /* the lines' middles, down the card */
    uint8_t line, keys, key_r, apart;  /* the same; a key's radius, and to the next */
} dash_songs[2] = {{80, 9, 11, 25, 39, 51, 66, 83, 13, 54},
                   {56, 8, 14, 29, 44, 58, 76, 94, 14, 50}};

#define DS (&dash_songs[UI_LANDSCAPE])

/* The row the line and its times are in: beside the cover, or under it. */
static struct box dash_line_row(void) {
    const struct box *b = &DA[DA_PLAY];
    int in = UI_LANDSCAPE ? 10 : DS->cov + 19;

    return (struct box){b->x + in, b->y + DS->line - 8, b->w - in - 10, 17};
}

static struct box dash_line(void) {
    const struct box row = dash_line_row();
    int t = mu.len[0] ? text_w(&font_xs, mu.len, 0) + 7 : 0;

    return (struct box){row.x + t, row.y + 6, row.w - 2 * t, 4};
}

/* The strip: about the computer, or the touchpad itself. */
static void dash_cells(const struct host_info *h) {
    int up = k_uptime_get() / 60000, heap = free_heap(), t = pad_temp();

    if (!dash.more) {
        up = h->up;
        dash.disk = h->disk;
        if (h->disk <= 100) {
            dash_set(D_CELL + 1, "%d%%", h->disk);
        } else {
            dash_set(D_CELL + 1, "--");
        }
        if (t > -100) {
            dash_set(D_CELL + 2, "%d C", t);
        } else {
            dash_set(D_CELL + 2, "--");
        }
        if (h->net == HOST_NET_NONE) {
            dash_set(D_CELL + 3, "--");
        } else if (h->net < 10240) {
            dash_set(D_CELL + 3, h->net < 1000 ? "%d.%d KB/s" : "%d KB/s", h->net / 10,
                     h->net % 10);
        } else {
            dash_set(D_CELL + 3, "%d.%d MB/s", h->net / 10240, h->net % 10240 * 10 / 10240);
        }
    } else {
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
        dash_set(D_CELL + 1, "%d%%%s", zmk_battery_state_of_charge(), plugged() ? " +" : "");
#else
        dash_set(D_CELL + 1, "--");
#endif
        if (heap >= 0) {
            dash_set(D_CELL + 2, "%d.%d KB", heap / 1024, heap % 1024 * 10 / 1024);
        } else {
            dash_set(D_CELL + 2, "--");
        }
        if (page_ms) {
            dash_set(D_CELL + 3, "%d ms", page_ms);
        } else {
            dash_set(D_CELL + 3, "--");
        }
    }
    if (up >= 1440) {
        dash_set(D_CELL, "%dd %dh", up / 1440, up / 60 % 24);
    } else if (up || dash.more) {
        dash_set(D_CELL, "%dh %dm", up / 60, up % 60);
    } else {
        dash_set(D_CELL, "--");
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
    char name[16], sub[16];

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
        dash_set(D_TEMP, all.temp > -10 ? "%d`C" : "%d`", all.temp); /* no wider */
        dash_set(D_RANGE, "H %d  L %d", all.high, all.low);
    } else {
        dash_set(D_TEMP, "--");
        dash_set(D_RANGE, "");
    }
    dash_set(D_SKY, "%s", skies[all.sky & 7]);
    dash_set(D_PLACE, "%s", all.place);

    mu_load(); /* the song, and the cover to draw */

    const struct host_info h = mu.h;
    const struct box line = dash_line();

    if (h.cpu <= 100) {
        dash_set(D_CPU, "%d%%", h.cpu);
        dash_set(D_CPU_SAYS, h.cpu < 30 ? "Quiet" : h.cpu < 75 ? "Working" : "Busy");
    } else {
        dash_set(D_CPU, "--");
        dash_set(D_CPU_SAYS, "No data");
    }
    if (h.mem <= 100) {
        dash_set(D_MEM, "%d%%", h.mem);
    } else {
        dash_set(D_MEM, "--");
    }
    if (h.mem_free >= 100) {
        dash_set(D_MEM_SAYS, "%dGB free", h.mem_free / 10);
    } else if (h.mem_free) {
        dash_set(D_MEM_SAYS, "%d.%dGB free", h.mem_free / 10, h.mem_free % 10);
    } else {
        dash_set(D_MEM_SAYS, h.mem <= 100 ? "In use" : "No data");
    }

    bool up = out_says(name, sub);

    up = up && strcmp(sub, "Not connected");
    dash.here = h.link;
    dash.out = name[0] == 'U' ? DI_USB : name[0] == 'B' ? DI_BLUETOOTH : DI_DONGLE;
    dash_set(D_DEV_CAP, h.link ? "Connected to" : "PC not heard");
    dash_set(D_DEV, "%s", h.link && h.name[0] ? h.name : h.link ? "Computer" : "--");
    dash_set(D_LINK_CAP, "%s", up ? "Connection" : sub);
    dash_set(D_LINK, "%s", name);
    if (h.link && h.out >= 2) {
        dash_set(D_LINK_TO, "BT %d", h.out - 1);
    } else {
        dash_set(D_LINK_TO, h.link && h.out ? "USB" : "");
    }

    dash_set(D_TITLE, "%s", h.title[0] ? h.title : "Nothing playing");
    dash_set(D_ARTIST, "%s", h.title[0] ? h.artist : "");
    dash_set(D_ALBUM, "%s", h.title[0] ? h.album : "");
    dash_set(D_COVER, "%x %x %x %d %d", h.cover, h.accent, h.hue, mu.cov_px, h.playing);
    dash.fill = h.len ? h.pos * line.w / h.len : 0;
    dash_set(D_FILL, "%d", h.len ? dash.fill : -1);
    dash_set(D_GONE, "%s", mu.gone);
    dash_set(D_LEN, "%s", mu.len);

    dash_cells(&h);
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
    const int16_t *curve; /* a graph along the bottom, or NULL */
    const uint8_t *pic;   /* a landscape instead of the gradient, or NULL */
    struct rgb tint;      /* the graph's; a lit card's */
    uint8_t lit;          /* of 256: how much of tint there is in it */
};

static void card_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_card *k = ctx;
    const struct dash_look *t = DT;
    int down = y * 256 / k->h;
    struct rgb c = rgb_between(t->top, t->bot, down), e = rgb_between(t->edge, t->edge2, down);
    uint16_t was[2 * DA_R], q[4];

    keep_ends(was, out, w, DA_R);
    if (k->lit) {
        over(&c, k->tint.r, k->tint.g, k->tint.b, k->lit);
        e = k->tint;
    }
    if (k->pic) {
        const uint8_t *p = k->pic + (HERO_H - k->h + y) * HERO_W + HERO_W - w;

        for (int x = 0; x < w; x++) {
            out[x] = hero_pal[dash_theme][p[x]];
        }
    } else {
        for (int i = 0; i < 4; i++) {
            q[i] = be(pack(&c, i, y));
        }
        for (int x = 0; x < w; x++) {
            out[x] = q[x & 3];
        }
    }
    for (int x = 0; k->curve && y >= k->h - DA_GRAPH - 8 && x < w; x++) {
        int at = k->curve[x], d = y * 16 + 8 - at;
        int from = k->curve[MAX(x - 1, 0)], to = k->curve[MIN(x + 1, w - 1)];
        /* Where the readings begin there is nothing to lean from. */
        int lean = from == INT16_MAX || to == INT16_MAX ? 0 : abs(to - from) / 2;

        if (at == INT16_MAX || d <= -20 - lean) {
            continue;
        }
        struct rgb p = c;

        if (d > 0) {
            over(&p, k->tint.r, k->tint.g, k->tint.b,
                 150 - 110 * d / MAX(k->h * 16 - at, d));
        }
        if (d < 20 + lean) {
            d = abs(d) * 16 / isqrt(256 + lean * lean); /* across the line, not down it */
            over(&p, k->tint.r, k->tint.g, k->tint.b, CLAMP(20 - d, 0, 16) * 16);
        }
        out[x] = be(pack(&p, x, y));
    }

    uint16_t ec = c565(e);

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

struct dash_shape {
    int h, r16, a; /* a of 16 */
    uint16_t c;
};

static void shape_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_shape *s = ctx;

    for (int x = 0; x < w; x++) {
        out[x] = be(mix(s->c, be(out[x]), rr_cover(x, y, w, s->h, s->r16) * s->a / 16));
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
};

static void words_row(int y, int w, uint16_t *out, const void *ctx) {
    const struct dash_words *t = ctx;
    int pen = 0;

    for (const char *s = t->s; *s; s++) {
        const struct aa_glyph *g = glyph_of(t->f, *s);
        const uint8_t *bits = t->f->bits + g->off + (y - g->y) * ((g->w + 1) / 2);

        for (int gx = 0; y >= g->y && y < g->y + g->h && gx < g->w; gx++) {
            int a = gx & 1 ? bits[gx / 2] & 0xF : bits[gx / 2] >> 4, x = pen + g->x + gx;

            if (a && x >= 0 && x < w) {
                out[x] = be(mix(t->c, be(out[x]), a + (a >> 3)));
            }
        }
        pen += g->adv + t->track;
    }
}

/* A line of text by its capitals' centre: from x, about it, or up to it. */
static void d_text(int x, int cy, enum align al, const struct aa_font *f, const char *s,
                   uint16_t c) {
    int y = text_y(f, cy);

    if (off_band(y, f->height)) {
        return;
    }
    int w = text_w(f, s, 0) + 2; /* a letter may lean out of its width */
    const struct dash_words t = {f, s, 0, c};

    x -= al == AL_CENTER ? w / 2 : al == AL_RIGHT ? w - 2 : 0;
    paint_rows(x, y, w, f->height, words_row, &t);
}

/* The same in the larger of two fonts that fits in w px, or cut to it. */
static void d_fit(int x, int cy, int w, const struct aa_font *f, const struct aa_font *small,
                  const char *s, uint16_t c) {
    char cut[sizeof(dash.s[0]) + 3];

    if (off_band(cy - 14, 28)) {
        return;
    }
    strcpy(cut, s);
    if (text_w(f, s, 0) > w) {
        f = small;
        fit(cut, f, w);
    }
    d_text(x, cy, AL_LEFT, f, cut, c);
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

static void d_card(const struct box *b, const struct dash_card *k) {
    paint_rows(b->x, b->y, b->w, b->h, card_row, k);
}

/* The weather's picture: enum host_sky, + SKY_NIGHT. */
static uint16_t sky_px(int x, int y, uint8_t sky, uint16_t bg) {
    bool night = sky & SKY_NIGHT;
    uint16_t c = bg;

    sky &= 7;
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
    /* A cloud, higher when something falls from it, a gap round it where it
     * hides the sun. */
    int up = (sky >= SKY_FOG ? 0 : 6) * 16;

    for (int grow = sky == SKY_PARTLY ? 24 : 0; grow >= 0; grow -= 24) {
        int a = MAX(MAX(disc(x, y, 14 * 16, 24 * 16 + up, 8 * 16 + grow),
                        disc(x, y, 24 * 16, 18 * 16 + up, 11 * 16 + grow)),
                    disc(x, y, 35 * 16, 25 * 16 + up, 7 * 16 + grow));

        a = MAX(a, x >= 14 && x < 35 && y * 16 >= 20 * 16 + up && y * 16 < 32 * 16 + up ? 16 : 0);
        c = mix(grow ? bg : !sky ? DT->grey : sky >= SKY_RAIN ? RGB(168, 174, 196) : C_CLOUD, c,
                a);
    }
    for (int i = -1; i <= 1; i++) {
        int px = (24 + i * 9) * 16;

        if (sky == SKY_RAIN) {
            c = mix(C_RAIN, c, seg_ink(x, y, px + 16, 37 * 16, px - 32, 44 * 16, 40));
        } else if (sky == SKY_SNOW) {
            c = mix(C_WHITE, c, disc(x, y, px, (i ? 38 : 42) * 16, 36));
        } else if (sky == SKY_FOG && i < 1) {
            c = mix(C_CLOUD, c,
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

static void sky_row(int y, int w, uint16_t *out, const void *ctx) {
    for (int x = 0; x < w; x++) {
        out[x] = be(sky_px(x, y, dash.sky, be(out[x])));
    }
}

#define DA_COV_R 6

static void dash_cover_row(int y, int w, uint16_t *out, const void *ctx) {
    uint16_t was[2 * DA_COV_R];

    keep_ends(was, out, w, DA_COV_R);
    cover_row(w, y);
    pack_row(mu.cov_row, y, 0, w, out);
    uncorner(out, was, y, w, w, DA_COV_R);
}

/* --- the cards --------------------------------------------------------------- */

static const struct rgb d_white = {255, 255, 255};

/* On the landscape: with a shadow, for what lies on its light parts. */
static void hero_text(int x, int cy, enum align al, const struct aa_font *f, const char *s,
                      uint16_t c) {
    d_text(x + 1, cy + 1, al, f, s, RGB(12, 12, 36));
    d_text(x, cy, al, f, s, c);
}

static void dash_hero(const struct box *b) {
    const struct dash_card k = {.h = b->h, .pic = hero_px[dash_theme]};
    int y = b->y, x = b->x + 14, end = b->x + b->w - 12, tw = text_w(&font_xl, dash.s[D_TIME], 0);
    uint16_t pale = c565(rgb_between(d_white, DT->b, 60));
    int pw = text_w(&font_xs, dash.s[D_PLACE], 0);

    d_card(b, &k);
    hero_text(x, y + 30, AL_LEFT, &font_xl, dash.s[D_TIME], C_WHITE);
    hero_text(x + tw + 4, y + 42, AL_LEFT, &font_xs, dash.s[D_HALF],
              c565(rgb_between(d_white, DT->b, 150)));
    hero_text(x, y + 60, AL_LEFT, &font_s, dash.s[D_DATE], pale);

    paint_rows(end - text_w(&font_n, dash.s[D_TEMP], 0) - 48, y + 2, DA_SKY, DA_SKY, sky_row, NULL);
    hero_text(end, y + 24, AL_RIGHT, &font_n, dash.s[D_TEMP], C_WHITE);
    hero_text(end, y + 46, AL_RIGHT, &font_xs, dash.s[D_SKY], C_WHITE);
    hero_text(end, y + 60, AL_RIGHT, &font_xs, dash.s[D_PLACE], pale);
    if (pw) {
        d_icon(DI_PIN, end - pw - 9, y + 60, d_white, DT->b);
    }
    hero_text(end, y + 74, AL_RIGHT, &font_xs, dash.s[D_RANGE], C_WHITE);
}

static void dash_load_card(int k, const char *name, enum dash_icon icon) {
    const struct box *b = &DA[DA_CPU + k];
    struct rgb tint = k ? DT->b : DT->a;
    const struct dash_card c = {.h = b->h, .curve = dash.curve[k], .tint = tint};
    int i = k ? D_MEM : D_CPU;

    d_card(b, &c);
    d_icon(icon, b->x + 19, b->y + 20, rgb_between(tint, d_white, 90), tint);
    d_text(b->x + 36, b->y + 11, AL_LEFT, &font_xs, name, DT->grey);
    d_text(b->x + b->w - 6, b->y + 11, AL_RIGHT, &font_xs, dash.s[i + 1], DT->grey);
    d_text(b->x + 36, b->y + 28, AL_LEFT, &font_n, dash.s[i], C_WHITE);
}

/* A card with an icon and a word under a caption. */
static void dash_small(const struct box *b, enum dash_icon icon, int cap) {
    const struct dash_card c = {.h = b->h};
    int cy = b->y + b->h / 2;
    bool dev = cap == D_DEV_CAP;
    int w = b->w - 36 - (dev ? 18 : 10 + text_w(&font_xs, dash.s[D_LINK_TO], 0));
    const char *name = dash.s[cap + 1];

    /* Windows' own names differ only after this, where no room is left. */
    if (dev && !strncmp(name, "DESKTOP-", 8) && text_w(&font_xs, name, 0) > w) {
        name += 8;
    }
    d_card(b, &c);
    d_icon(icon, b->x + 19, cy, rgb_between(DT->a, d_white, 60), DT->a);
    d_text(b->x + 36, cy - 8, AL_LEFT, &font_xs, dash.s[cap], DT->grey);
    d_fit(b->x + 36, cy + 7, w, &font_s, &font_xs, name, C_WHITE);
    if (dev) {
        d_shape(b->x + b->w - 15, cy + 4, 7, 7, 56, dash.here ? C_GREEN : C_FILL, 16);
    } else {
        d_text(b->x + b->w - 9, cy + 7, AL_RIGHT, &font_xs, dash.s[D_LINK_TO], c565(DT->a));
    }
}

static struct box dash_tile(int i) {
    const struct box *b = &DA[DA_KEYS];
    int w = (b->w - 6 - 3 * 2) / 4;

    return (struct box){b->x + 3 + i * (w + 2), b->y + 26, w, b->h - 31};
}

static void dash_tiles(void) {
    static const char *const name[] = {"Apps", "Music", "Games", "Settings"};
    static const uint8_t icon[] = {DI_APPS, DI_NOTE, DI_CONTROLLER, DI_GEAR};
    const struct box *b = &DA[DA_KEYS];
    const struct dash_card c = {.h = b->h};

    d_card(b, &c);
    d_icon(DI_BOLT, b->x + 14, b->y + 14, rgb_between(DT->a, d_white, 90), DT->a);
    d_text(b->x + 25, b->y + 14, AL_LEFT, &font_s, "Shortcuts", C_WHITE);
    d_text(b->x + b->w - 9, b->y + 14, AL_RIGHT, &font_xs, "See all >",
           dash.held == DH_ALL ? C_WHITE : c565(DT->a));
    for (int i = 0; i < 4; i++) {
        const struct box t = dash_tile(i);
        bool held = dash.held == DH_APPS + i, lit = i == DH_MUSIC - DH_APPS;
        const struct dash_card k = {.h = t.h, .tint = held ? d_white : DT->b,
                                    .lit = held ? 90 : lit ? 70 : 0};

        if (off_box(t.x, t.y, t.w, t.h)) {
            continue;
        }
        d_card(&t, &k);
        d_icon(icon[i], t.x + t.w / 2, t.y + t.h / 2 - 8, d_white,
               lit ? DT->b : rgb_between(d_white, DT->top, 90));
        d_text(t.x + t.w / 2, t.y + t.h - 10, AL_CENTER, &font_xs, name[i], C_WHITE);
    }
}

/* A media key: 0 back, 1 play, 2 next. */
static struct box dash_key(int i) {
    const struct box row = dash_line_row();
    int r = DS->key_r + 1;

    return (struct box){row.x + row.w / 2 + (i - 1) * DS->apart - r,
                        DA[DA_PLAY].y + DS->keys - r, 2 * r, 2 * r};
}

/* In the cover's own colour, as the music screen is; the theme's without. */
static void dash_play(void) {
    static const uint8_t icon[] = {DI_PREV, DI_PLAY, DI_NEXT};
    const struct box *b = &DA[DA_PLAY], row = dash_line_row(), line = dash_line();
    const struct rgb acc = mu.h.cover ? mu.acc : DT->a;
    const struct dash_card c = {.h = b->h, .tint = mu.hue, .lit = mu.h.cover ? DA_TINT : 0};
    uint16_t pale = mu.h.cover ? c565(rgb_between(acc, d_white, 160)) : DT->grey;
    int x = b->x + DS->cov + 19, w = b->x + b->w - 10 - x, ly = line.y + 2;

    d_card(b, &c);
    paint_rows(b->x + 9, b->y + DS->cov_y, DS->cov, DS->cov, dash_cover_row, NULL);
    d_text(x, b->y + DS->cap, AL_LEFT, &font_xs,
           mu.h.playing ? "Now playing" : mu.h.title[0] ? "Paused" : "Music", pale);
    d_fit(x, b->y + DS->title, w, UI_LANDSCAPE ? &font_s : &font_m, &font_s, dash.s[D_TITLE],
          C_WHITE);
    d_fit(x, b->y + DS->artist, w, &font_s, &font_xs, dash.s[D_ARTIST], c565(acc));
    d_fit(x, b->y + DS->album, w, &font_xs, &font_xs, dash.s[D_ALBUM], pale);

    d_shape(line.x, line.y, line.w, 4, 32, C_WHITE, 3);
    if (dash.s[D_FILL][0] != '-') {
        d_shape(line.x, line.y, MAX(dash.fill, 4), 4, 32, c565(acc), 16);
        d_shape(line.x + CLAMP(dash.fill - 4, 0, line.w - 8), line.y - 2, 8, 8, 64, C_WHITE, 16);
        d_text(row.x, ly, AL_LEFT, &font_xs, dash.s[D_GONE], pale);
        d_text(row.x + row.w, ly, AL_RIGHT, &font_xs, dash.s[D_LEN], pale);
    }

    for (int i = 0; i < 3; i++) {
        const struct box k = dash_key(i);
        int d = k.w - 2;

        if (i == 1) {
            d_shape(k.x + 1, k.y + 1, d, d, d * 8, c565(acc), 16);
            d_shape(k.x + 3, k.y + 3, d - 4, d - 4, (d - 4) * 8,
                    c565(rgb_between(DT->top, mu.hue, c.lit)), 16);
        }
        if (dash.held == DH_BACK + i) {
            d_shape(k.x, k.y, k.w, k.h, k.w * 8, C_WHITE, 5);
        }
        d_icon(i == 1 && mu.h.playing ? DI_PAUSE : icon[i], k.x + k.w / 2 + (i == 1),
               k.y + k.h / 2, d_white, d_white);
    }
}

static struct box dash_cell(int i) {
    const struct box *b = &DA[DA_FOOT];
    int w = (b->w - (UI_LANDSCAPE ? 64 : 12)) / 4;

    return (struct box){b->x + 2 + i * w, b->y, w, b->h};
}

static void dash_foot(void) {
    static const char *const name[2][4] = {{"PC on for", "Storage", "Pad temp", "Network"},
                                           {"On for", "Battery", "Free RAM", "Last page"}};
    static const uint8_t icon[2][4] = {{DI_CLOCK, DI_DISK, DI_THERMOMETER, DI_NETWORK},
                                       {DI_CLOCK, DI_BOLT, DI_RAMFREE, DI_STOPWATCH}};
    const struct box *b = &DA[DA_FOOT];
    const struct dash_card c = {.h = b->h, .tint = d_white, .lit = 0};
    int cy = b->y + b->h / 2;

    d_card(b, &c);
    for (int i = 0; i < 4; i++) {
        const struct box q = dash_cell(i);
        int x = q.x + (UI_LANDSCAPE ? 32 : 21);

        if (off_box(q.x, q.y, q.w, q.h)) {
            continue;
        }
        d_icon(icon[dash.more][i], q.x + (UI_LANDSCAPE ? 17 : 12), cy,
               rgb_between(DT->a, d_white, 60), i & 1 ? DT->b : DT->a);
        d_text(x, cy - 8, AL_LEFT, &font_xs, name[dash.more][i], DT->grey);
        d_text(x, cy + 7, AL_LEFT, UI_LANDSCAPE ? &font_s : &font_xs, dash.s[D_CELL + i], C_WHITE);
        if (UI_LANDSCAPE && i == 1 && !dash.more && dash.disk <= 100) {
            d_shape(x + 32, cy + 5, 32, 4, 32, C_WHITE, 3);
            d_shape(x + 32, cy + 5, MAX(32 * dash.disk / 100, 4), 4, 32,
                    dash.disk < 90 ? c565(DT->a) : C_YELLOW, 16); /* nearly full */
        }
        if (i) {
            d_shape(q.x, b->y + 9, 1, b->h - 18, 0, C_WHITE, 2);
        }
    }
    d_text(b->x + b->w - 9, cy, AL_RIGHT, &font_xs,
           !UI_LANDSCAPE ? ">" : dash.more ? "PC info >" : "More >",
           dash.held == DH_FOOT ? C_WHITE : c565(DT->a));
}

static void dash_head(void) {
    int w = text_w(&font_m, "NEXUS", 2);
    const struct dash_words tech = {&font_xs, "VAIBHAV TECH", UI_LANDSCAPE ? 2 : 0, DT->grey};

    if (off_band(0, 34)) {
        return;
    }
    rrect(GRAB_X, GRAB_Y, 36, 4, 32, C_GRAY, DT->bg);
    wordmark(DT->bg);
    fill(16 + w + 9, ST_CY - 8, 1, 16, C_GRAY3);
    paint_rows(16 + w + 18, text_y(&font_xs, ST_CY), text_w(&font_xs, tech.s, tech.track) + 2,
               font_xs.height, words_row, &tech);
    draw_status(DT->bg);
}

static void dash_page(void) {
    fill(0, 0, UI_W, UI_H, DT->bg);
    dash_head();
    for (int i = 0; i < DA_CARDS; i++) {
        const struct box *b = &DA[i];

        if (off_box(b->x, b->y, b->w, b->h)) {
            continue;
        }
        switch (i) {
        case DA_HERO:
            dash_hero(b);
            break;
        case DA_CPU:
            dash_load_card(0, "CPU", DI_CHIP);
            break;
        case DA_MEM:
            dash_load_card(1, "RAM", DI_RAM);
            break;
        case DA_DEV:
            dash_small(b, DI_LAPTOP, D_DEV_CAP);
            break;
        case DA_LINK:
            dash_small(b, dash.out, D_LINK_CAP);
            break;
        case DA_KEYS:
            dash_tiles();
            break;
        case DA_PLAY:
            dash_play();
            break;
        case DA_FOOT:
            dash_foot();
            break;
        }
    }
    draw_dots(c565(rgb_between(DT->b, d_white, 60)), DT->bg);
}

/* --- when -------------------------------------------------------------------- */

static struct box dash_area(int a) {
    if (a == DA_LINE) {
        const struct box l = dash_line_row();

        return (struct box){l.x - 1, l.y, l.w + 3, l.h};
    }
    return a < DA_CARDS ? DA[a] : dash_cell(a - DA_CELL);
}

/* Put together again what is in b, and send only that. */
static void dash_again(struct box b) {
    cover_begin();
    compose_box(b.x, b.y, b.w, b.h, dash_page);
}

static void dash_curves(void) {
    dash_curve(0, &DA[DA_CPU]);
    dash_curve(1, &DA[DA_MEM]);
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

/* The battery or the connection changed. */
static void dash_status(void) {
    draw_status(DT->bg);
    dash_update();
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

static int dash_hit(int x, int y) {
    const struct box *k = &DA[DA_KEYS], *p = &DA[DA_PLAY];

    if (in_box(x, y, k)) {
        return y < k->y + 24 ? (x > k->x + k->w / 2 ? DH_ALL : DH_NONE)
                             : DH_APPS + CLAMP((x - k->x) * 4 / k->w, 0, 3);
    }
    if (in_box(x, y, p)) {
        const struct box l = dash_line_row();

        /* All of the row under the line is keys, and the line and a little
         * over it nothing: a near miss of a key turns no page. */
        if (x < l.x - 4 || y < l.y - 6) {
            return DH_SONG;
        }
        return y < l.y + 10
                   ? DH_NONE
                   : DH_BACK + CLAMP((x - l.x - l.w / 2 + DS->apart * 3 / 2) / DS->apart, 0, 2);
    }
    return in_box(x, y, &DA[DA_HERO]) ? DH_THEME : in_box(x, y, &DA[DA_FOOT]) ? DH_FOOT : DH_NONE;
}

/* What is held is drawn so. */
static void dash_hold(int t) {
    int was = dash.held;

    dash.held = t;
    for (int i = 0; i < 2 && was != t; i++) {
        int h = i ? t : was;

        if (h >= DH_APPS && h <= DH_SET) {
            dash_again(dash_tile(h - DH_APPS));
        } else if (h >= DH_BACK && h <= DH_NEXT) {
            dash_again(dash_key(h - DH_BACK));
        } else if (h == DH_ALL) {
            dash_again((struct box){DA[DA_KEYS].x + DA[DA_KEYS].w - 70, DA[DA_KEYS].y + 4, 68, 20});
        } else if (h == DH_FOOT) {
            const struct box *b = &DA[DA_FOOT];

            dash_again((struct box){b->x + b->w - 62, b->y, 62, b->h});
        }
    }
}

static void dash_act(int t) {
    switch (t) {
    case DH_APPS:
    case DH_ALL:
        deck_page = 0;
        draw_deck();
        break;
    case DH_MUSIC:
    case DH_SONG:
        deck_page = MUSIC_PAGE;
        draw_deck();
        break;
    case DH_GAMES:
        deck_page = PAD_PAGE;
        draw_deck();
        break;
    case DH_SET:
        draw_settings();
        break;
    case DH_BACK:
    case DH_NEXT:
        music_key(t == DH_BACK ? MUSIC_PREV : MUSIC_NEXT);
        break;
    case DH_PLAY:
        music_key(MUSIC_PLAY);
        if (mu.h.title[0]) { /* at once; the computer's word follows */
            host_info_play(!mu.h.playing);
            dash_update();
        }
        break;
    case DH_THEME:
        dash_theme ^= 1;
#if IS_ENABLED(CONFIG_SETTINGS)
        settings_save_one("nexus_ui/theme", &dash_theme, sizeof(dash_theme));
#endif
        draw_dash();
        break;
    case DH_FOOT:
        dash.more = !dash.more;
        dash_load();
        dash.news &= ~(0xFu << DA_CELL);
        dash_again(DA[DA_FOOT]);
        break;
    }
}

/* A finger on the dashboard. True if its lift pressed something; until then
 * it may still turn the page or pull (deck_touch). The page is looked at more
 * than touched, so but for the song's keys, a touch that lights the dimmed
 * screen, or a hand that rested on it, presses nothing. */
static bool dash_touch(enum ui_touch phase, int16_t x, int16_t y) {
    bool key = dash.held >= DH_BACK && dash.held <= DH_NEXT;

    if (phase == UI_DOWN) {
        int t = dash_hit(x, y);

        dash.since = k_uptime_get_32();
        dash_hold(dim_touch && (t < DH_BACK || t > DH_NEXT) ? DH_NONE : t);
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
