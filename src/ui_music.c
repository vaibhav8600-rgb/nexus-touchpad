/*
 * The music screen: a page of the shortcut pad's. Included by ui.c, as
 * ui_edit.c is, for its painting and touch helpers.
 *
 * The song's cover with a record behind it, title and artist, how far it is,
 * the media keys, the volume, and down the side the way to the other pages.
 * The colours are the cover's own: the companion picks them, and they come
 * before the picture does (host_info.h).
 *
 * Everything lies on a gradient and much of it glows, so nothing here paints
 * over a plain background: mu_box works out any box of the page a row at a
 * time, the wallpaper first and then each part that crosses the row, back to
 * front. A change repaints only the box it is in.
 */

struct mu_layout {
    struct box side, bar, vol; /* the menu; the song's line; the volume's capsule */
    int16_t cov_x, cov_y, cov; /* the cover, square */
    int16_t rec_x, rec_y, rec_r; /* the record */
    int16_t cx, title_cy, artist_cy, album_cy, text_w;
    int16_t play_y, gap; /* play's centre is (cx, play_y), its neighbours gap away */
    int16_t dots_cy, glow_x, glow_y;
};

#define COV_MAX 164 /* the larger of the two covers */

static const struct mu_layout mu_lay[2] = {
    {{12, 112, 44, 208}, {82, 288, 218, 4}, {76, 396, 230, 44}, 100, 44, 164, 253, 128, 66, 191,
     229, 250, 268, 236, 350, 78, 460, 275, 65},
    {{12, 62, 44, 208}, {256, 130, 200, 4}, {240, 244, 224, 44}, 72, 72, 148, 178, 146, 60, 352,
     66, 88, 106, 230, 195, 72, 308, 170, 90},
};

#define MU (&mu_lay[UI_LANDSCAPE])
#define MU_SIDE_N 4
#define MU_SIDE_H (MU->side.h / MU_SIDE_N)
#define MU_ACCENT 0xB37F /* until a cover says: violet */
#define MU_HUE 0x69D7

enum { MU_OFF, MU_BACK, MU_PLAY, MU_NEXT, MU_VOL, MU_DASH, MU_HOME, MU_HERE, MU_KEYS, MU_SET };

struct mu_text {
    const struct aa_font *f;
    const char *s;
    int x, y;
    uint8_t c; /* its grey */
    struct ink_cur cur;
};

static struct {
    struct host_info h; /* as drawn */
    const struct host_cover *cover;
    uint8_t cov_px; /* how sharp: its picture's side */
    struct rgb acc, hue;
    char title[HOST_TEXT + 3], artist[HOST_TEXT + 3], album[HOST_TEXT + 3];
    char gone[12], len[12], clock[10], date[12], pct[8];
    int fill, vol, bat; /* the line's px, the volume, the battery's percent */
    bool plugged;
    uint8_t held;  /* MU_*: under the finger */
    uint8_t id;
    int x0, v0;    /* where a volume drag began, and from what */
    int64_t mine;  /* until then the volume is the finger's, not the computer's */
    int16_t row_at[2];             /* which of the cover's rows these are */
    uint8_t row[2][COVER_PX][3];
    int16_t cov_y;                 /* and the cover's row, as drawn, in cov_row */
    uint8_t cov_row[COV_MAX][3];
    uint8_t line[UI_PORTRAIT_H][3]; /* the row being put together */
} mu = {.id = GP_NO_ID, .vol = 50};

static uint8_t mu_from; /* the page the song was tapped on: the menu's way back */

static bool music_shown(void) {
    return panel && page == PAGE_DECK && deck_page == MUSIC_PAGE;
}

static struct rgb rgb_of(uint16_t c) {
    return (struct rgb){(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31};
}

/* Whole px from (cx, cy), in 1/16 px. */
static int mu_dist(int x, int y, int cx, int cy) {
    int dx = (x - cx) * 16 + 8, dy = (y - cy) * 16 + 8;

    return isqrt(dx * dx + dy * dy);
}

/* A glow that is `most` at `from` and gone `wide` further out (1/16 px). */
static int mu_fade(int d, int from, int wide, int most) {
    int t = wide - MAX(d - from, 0);

    return t <= 0 ? 0 : most * t / wide * t / wide;
}

#define ACC mu.acc.r, mu.acc.g, mu.acc.b
#define WHITE_ 255, 255, 255

/* --- the parts, back to front: each lays itself over c ---------------------- */

static void mu_shadow(int x, int y, void *p, struct rgb *c) {
    int x0 = MU->cov_x + 18, y0 = MU->cov_y + 24, w = MU->cov - 36;
    int dx = x < x0 ? x0 - x : MAX(x - (x0 + w - 1), 0);
    int dy = y < y0 ? y0 - y : MAX(y - (y0 + w - 1), 0), d2 = dx * dx + dy * dy;

    if (d2 && d2 < 33 * 33) { /* 0: under the cover, not seen */
        over(c, ACC, mu_fade(isqrt(d2 * 256), 15 * 16, 18 * 16, 120));
    }
}

static void mu_record(int x, int y, void *p, struct rgb *c) {
    int r = MU->rec_r * 16, d = mu_dist(x, y, MU->rec_x, MU->rec_y);
    int a = CLAMP(r + 8 - d, 0, 16);

    if (!a) {
        return;
    }
    if (d > r * 3 / 10) {
        int groove = d / 16 % 5 == 0 && d > r * 42 / 100;

        over(c, 12, 12, 20, a * 16);
        if (groove) {
            over(c, 62, 62, 82, a * 11);
        }
    } else if (d > 4 * 16) {
        over(c, 12, 12, 20, 256);
        over(c, ACC, 215);
    } else {
        over(c, 12, 12, 20, 256);
    }
}

/* Before a run of rows: the cover may be another by now. */
static void cover_begin(void) {
    mu.row_at[0] = mu.row_at[1] = mu.cov_y = -1;
}

/* Row py of the cover drawn n x n, into mu.cov_row: the two rows of it around
 * py blended, then stretched. Before a cover comes: its colours and a note. */
static void cover_row(int n, int py) {
    int side = mu.cov_px, step = side * 65536 / n, at = step / 2 - 32768; /* 1/65536 px */
    static uint8_t mix[COVER_PX + 1][3]; /* not on the stack: it is deep enough here */
    uint8_t(*out)[3] = mu.cov_row;

    mu.cov_y = py;
    if (!mu.cover) {
        static const struct shortcut none;
        const struct key_look k = {.s = &none, .bits = deck_icon(ICON_MUSIC), .isz = n * 7 / 16};
        int iy = py - (n - k.isz) / 2;

        for (int px = 0; px < n; px++) {
            int ix = px - (n - k.isz) / 2;
            struct rgb c = mu.acc;
            uint16_t ink;

            over(&c, mu.hue.r / 3, mu.hue.g / 3, mu.hue.b / 3, (px + py) * 128 / n);
            if (ix >= 0 && ix < k.isz && iy >= 0 && iy < k.isz) {
                over(&c, WHITE_, icon_scaled(&k, ix, iy, &ink) * 15);
            }
            out[px][0] = c.r;
            out[px][1] = c.g;
            out[px][2] = c.b;
        }
        return;
    }
    int sy = CLAMP((2 * py + 1) * side * 128 / n - 128, 0, (side - 1) * 256);
    int cy = sy >> 8, fy = sy & 255, r[2] = {cy, MIN(cy + 1, side - 1)};

    for (int i = 0; i < 2; i++) {
        if (mu.row_at[r[i] & 1] != r[i]) {
            host_cover_row(mu.cover, side, r[i], mu.row[r[i] & 1]);
            mu.row_at[r[i] & 1] = r[i];
        }
    }
    const uint8_t *t = mu.row[r[0] & 1][0], *b = mu.row[r[1] & 1][0];

    for (int i = 0; i < side * 3; i++) {
        mix[i / 3][i % 3] = (t[i] * (256 - fy) + b[i] * fy) >> 8;
    }
    memcpy(mix[side], mix[side - 1], 3);
    for (int px = 0; px < n; px++, at += step) {
        int x = CLAMP(at, 0, (side - 1) * 65536), f = x >> 8 & 255;
        const uint8_t *l = mix[x >> 16];

        out[px][0] = l[0] + ((l[3] - l[0]) * f >> 8);
        out[px][1] = l[1] + ((l[4] - l[1]) * f >> 8);
        out[px][2] = l[2] + ((l[5] - l[2]) * f >> 8);
    }
}

#define COV_R 18 /* its corners' radius */

/* Its first and last rows, where the corners are. */
static void mu_cover(int x, int y, void *p, struct rgb *c) {
    int px = x - MU->cov_x, py = y - MU->cov_y;
    int a = rr_cover(px, py, MU->cov, MU->cov, COV_R * 16) * 16;

    if (mu.cov_y != py) {
        cover_row(MU->cov, py);
    }
    const uint8_t *v = mu.cov_row[px];

    over(c, v[0], v[1], v[2], a);
}

static void mu_side(int x, int y, void *p, struct rgb *c) {
    static const struct shortcut none;
    static const uint8_t glyph[MU_SIDE_N] = {G_HOME, 0, G_GRID, 0};
    static const uint8_t icon[MU_SIDE_N] = {0, ICON_MUSIC, 0, ICON_GEAR};
    const struct box *b = &MU->side;
    int px = x - b->x, py = y - b->y, i = MIN(py / MU_SIDE_H, MU_SIDE_N - 1);
    int ix = px - 4, iy = py - i * MU_SIDE_H - 5, iw = b->w - 8, ih = MU_SIDE_H - 10, ink;
    bool here = i == MU_HERE - MU_HOME, held = mu.held == MU_HOME + i;

    over(c, WHITE_, rr_cover(px, py, b->w, b->h, 16 * 16) * 23 / 16);
    if ((here || held) && ix >= 0 && ix < iw && iy >= 0 && iy < ih) {
        int a = rr_cover(ix, iy, iw, ih, 13 * 16) * 16;

        if (here) { /* the accent, deep enough for a white icon */
            over(c, mu.acc.r * 3 / 4, mu.acc.g * 3 / 4, mu.acc.b * 7 / 8, a);
        } else {
            over(c, WHITE_, a / 5);
        }
    }
    if (glyph[i]) {
        const struct gp_round g = {.r = 18, .glyph = glyph[i]};
        int gx = px - (b->w / 2 - 18), gy = iy - (ih / 2 - 18);

        ink = abs(gx - 18) <= GLYPH_R && abs(gy - 18) <= GLYPH_R ? glyph_ink(&g, gx, gy) : 0;
    } else {
        struct key_look k = {.s = &none, .bits = deck_icon(icon[i]), .isz = 26};
        int gx = px - (b->w / 2 - 13), gy = iy - (ih / 2 - 13);
        uint16_t w;

        ink = gx >= 0 && gx < 26 && gy >= 0 && gy < 26 ? icon_scaled(&k, gx, gy, &w) : 0;
    }
    over(c, WHITE_, ink * (here ? 16 : 10));
}

static void mu_words(int x, int y, void *p, struct rgb *c) {
    struct mu_text *t = p;

    over(c, t->c, t->c, MIN(t->c + 20, 255),
         text_ink_row(&t->cur, t->f, t->s, 0, t->x, t->y, x, y) * 17);
}

/* A line filled to `fill` px in the accent, with a knob of radius r there. */
static void mu_line(int x, int y, const struct box *b, int fill, int r, struct rgb *c) {
    int px = x - b->x, py = y - b->y;

    if (px >= 0 && px < b->w && py >= 0 && py < b->h) {
        int a = rr_cover(px, py, b->w, b->h, b->h * 8);

        if (px < fill) {
            over(c, ACC, a * 16);
        } else {
            over(c, WHITE_, a * 41 / 16);
        }
    }
    if (abs(px - fill) > r + 7) {
        return; /* past the knob's glow */
    }
    int d = mu_dist(x, y, b->x + fill, b->y + b->h / 2);

    over(c, ACC, mu_fade(d, r * 16, 7 * 16, 130));
    over(c, (mu.acc.r + 765) / 4, (mu.acc.g + 765) / 4, (mu.acc.b + 765) / 4,
         CLAMP(r * 16 + 8 - d, 0, 16) * 16);
}

static void mu_song(int x, int y, void *p, struct rgb *c) {
    mu_line(x, y, &MU->bar, mu.fill, 3, c); /* small: it can't be dragged */
}

static void mu_play(int x, int y, void *p, struct rgb *c) {
    int u = (x - MU->cx) * 16 + 8, v = abs((y - MU->play_y) * 16 + 8);
    int d = u * u + v * v, k = mu.held == MU_PLAY ? 120 : 56, ink;

    if (d >= 42 * 16 * 42 * 16) {
        return;
    }
    const struct rgb face = {10 + (mu.acc.r - 10) * k / 256, 10 + (mu.acc.g - 10) * k / 256,
                             30 + (mu.acc.b - 30) * k / 256};

    if (d >= 28 * 16 * 28 * 16) {
        d = isqrt(d);
        over(c, ACC, mu_fade(d, 31 * 16, 11 * 16, 170));
        over(c, face.r, face.g, face.b, CLAMP(31 * 16 + 8 - d, 0, 16) * 16);
        over(c, (mu.acc.r * 4 + 255) / 5, (mu.acc.g * 4 + 255) / 5, (mu.acc.b * 4 + 255) / 5,
             CLAMP(28 - abs(d - 31 * 16), 0, 16) * 16);
        return; /* no sign out here */
    }
    *c = face;
    if (mu.h.playing) {
        ink = v < 12 * 16 && abs(u) > 3 * 16 && abs(u) < 10 * 16 ? 16 : 0;
    } else {
        ink = tri_ink(u, v, 14 * 16, 22 * 16, 13 * 16);
    }
    over(c, WHITE_, ink * 16);
}

/* Back and next: a triangle against a bar, one the other's mirror. */
static void mu_skip(int x, int y, void *p, struct rgb *c) {
    int k = p ? 1 : -1, u = ((x - MU->cx - k * MU->gap) * 16 + 8) * k;
    int v = abs((y - MU->play_y) * 16 + 8);

    if (mu.held == (p ? MU_NEXT : MU_BACK)) {
        over(c, WHITE_, CLAMP(22 * 16 + 8 - (int)isqrt(u * u + v * v), 0, 16) * 3);
    }
    int bar = v < 11 * 16 && u > 7 * 16 && u < 11 * 16 ? 16 : 0;

    over(c, WHITE_, MAX(bar, tri_ink(u, v, 8 * 16, 19 * 16, 11 * 16)) * 16);
}

static struct box mu_vol_line(void) {
    const struct box *b = &MU->vol;

    return (struct box){b->x + 50, b->y + b->h / 2 - 3, b->w - 72, 6};
}

static void mu_volume(int x, int y, void *p, struct rgb *c) {
    static const struct gp_round g = {.r = 13, .glyph = G_SPEAKER};
    const struct box *b = &MU->vol, line = mu_vol_line();
    int ix = x - b->x - 14, iy = y - b->y - b->h / 2 + 13;

    over(c, WHITE_, rr_cover(x - b->x, y - b->y, b->w, b->h, b->h * 8) * 26 / 16);
    if (abs(ix - 13) <= GLYPH_R && abs(iy - 13) <= GLYPH_R) {
        over(c, WHITE_, glyph_ink(&g, ix, iy) * 16);
    }
    mu_line(x, y, &line, mu.vol * line.w / 100, mu.held == MU_VOL ? 10 : 8, c);
}

#define MU_DOT 13

static void mu_dots(int x, int y, void *p, struct rgb *c) {
    int n = ALL_PAGES, x0 = UI_W / 2 - n * MU_DOT / 2, i = (x - x0) / MU_DOT;
    int a = disc(x - x0 - i * MU_DOT, y - (MU->dots_cy - 4), MU_DOT * 8, 4 * 16, 56) * 16;

    if (i == MUSIC_PAGE + 1) {
        over(c, WHITE_, a);
    } else {
        over(c, 84, 84, 108, a);
    }
}

/* As battery_icon, over the gradient. */
static void mu_battery(int x, int y, void *p, struct rgb *c) {
    int px = x - BATT_X, py = y - (ST_CY - 6);
    bool in = px >= 1 && px < 22 && py >= 1 && py < 11;
    int a = px >= 23 ? (py >= 4 && py < 8) * 16
                     : rr_cover(px, py, 23, 12, 56) -
                           (in ? rr_cover(px - 1, py - 1, 21, 10, 40) : 0);

    over(c, 150, 150, 165, a * 16);
    if (px >= 2 && px < 2 + MAX(1, mu.bat * 19 / 100) && py >= 2 && py < 10) {
        a = rr_cover(px - 2, py - 2, 19, 8, 24) * 16;
        if (mu.bat <= 20) {
            over(c, 255, 69, 58, a);
        } else if (mu.plugged) {
            over(c, 48, 209, 88, a);
        } else {
            over(c, WHITE_, a);
        }
    }
}

static void mu_grab(int x, int y, void *p, struct rgb *c) {
    over(c, WHITE_, rr_cover(x - GRAB_X, y - GRAB_Y, 36, 4, 32) * 110 / 16);
}

#include "ui_wave.c" /* moves with the song, behind the keys */

/* --- putting them together --------------------------------------------------- */

static struct mu_text mu_txt(const struct aa_font *f, const char *s, int x, int cy, enum align al,
                             uint8_t grey) {
    int w = text_w(f, s, 0);

    return (struct mu_text){f, s, al == AL_LEFT ? x : al == AL_CENTER ? x - w / 2 : x - w,
                            text_y(f, cy), grey, {0}};
}

struct mu_part {
    struct box b;
    void (*px)(int x, int y, void *p, struct rgb *c);
    void *p;
};

/* w pixels from (x, y), dithered as pack() does. */
static void pack_row(const uint8_t (*l)[3], int y, int x, int w, uint16_t *out) {
    for (int i = 0; i < w; i++) {
        const struct rgb c = {l[i][0], l[i][1], l[i][2]};

        out[i] = be(pack(&c, x + i, y));
    }
}

/* Row y from `from` up to `to`: the wallpaper, and the parts laid over it. */
static void mu_run(int y, int from, int to, const struct mu_part *part, int n, uint16_t *out) {
    wall_line(y, from, to - from, mu.line);
    for (int k = 0; k < n; k++) {
        const struct box *q = &part[k].b;

        if (y < q->y || y >= q->y + q->h) {
            continue;
        }
        for (int x = MAX(q->x, from); x < MIN(q->x + q->w, to); x++) {
            uint8_t *l = mu.line[x - from];
            struct rgb c = {l[0], l[1], l[2]};

            part[k].px(x, y, part[k].p, &c);
            l[0] = c.r;
            l[1] = c.g;
            l[2] = c.b;
        }
    }
    pack_row(mu.line, y, from, to - from, out);
}

/* Any box of the page, everything in it. */
static void mu_box(int x0, int y0, int w, int h) {
    const struct mu_layout *m = MU;
    const struct box *s = &m->side, *v = &m->vol, *b = &m->bar;
    int cov = m->cov, right = m->cov_x + cov - COV_R, ty = b->y + 20;
    int mid = m->cov_y + COV_R, mid_end = m->cov_y + cov - COV_R;
    struct mu_text t[] = {
        mu_txt(&font_t, mu.title, m->cx, m->title_cy, AL_CENTER, 255),
        mu_txt(&font_s, mu.artist, m->cx, m->artist_cy, AL_CENTER, 185),
        mu_txt(&font_s, mu.gone, b->x, ty, AL_LEFT, 170),
        mu_txt(&font_s, mu.len, b->x + b->w, ty, AL_RIGHT, 170),
        mu_txt(&font_t, mu.clock, CLK_X, 26, AL_LEFT, 255),
        mu_txt(&font_s, mu.pct, PCT_X + PCT_W, ST_CY, AL_RIGHT, 235),
        mu_txt(&font_s, mu.date, CLK_X, 44, AL_LEFT, 190),
        mu_txt(&font_s, mu.album, m->cx, m->album_cy, AL_CENTER, 135),
    };
    struct mu_part part[] = {
        /* the cover's glow, all round it; the cover's rows between its
         * corners hide everything, so mu_box puts them straight down */
        {{m->cov_x - 15, m->cov_y - 9, cov + 30, 9 + COV_R}, mu_shadow, NULL},
        {{m->cov_x - 15, mid, 15, cov - 2 * COV_R}, mu_shadow, NULL},
        {{m->cov_x + cov, mid, 15, cov - 2 * COV_R}, mu_shadow, NULL},
        {{m->cov_x - 15, mid_end, cov + 30, 21 + COV_R}, mu_shadow, NULL},
        {{right, m->rec_y - m->rec_r, m->rec_x + m->rec_r - right, 2 * m->rec_r}, mu_record, NULL},
        {{m->cov_x, m->cov_y, cov, COV_R}, mu_cover, NULL},
        {{m->cov_x, mid_end, cov, COV_R}, mu_cover, NULL},
        {*s, mu_side, NULL},
        {{t[0].x - 2, t[0].y, m->text_w, font_t.height}, mu_words, &t[0]},
        {{t[1].x - 2, t[1].y, m->text_w, font_s.height}, mu_words, &t[1]},
        {{b->x - 10, b->y - 10, mu.h.len ? b->w + 20 : 0, 24}, mu_song, NULL},
        {{t[2].x - 2, t[2].y, 60, font_s.height}, mu_words, &t[2]},
        {{t[3].x - 2, t[3].y, 60, font_s.height}, mu_words, &t[3]},
        {mw_box(), mw.style == MW_RING ? mu_ring : mu_flow, NULL},
        {{m->cx - m->gap - 23, m->play_y - 23, 46, 46}, mu_skip, NULL},
        {{m->cx - 43, m->play_y - 43, 86, 86}, mu_play, NULL},
        {{m->cx + m->gap - 23, m->play_y - 23, 46, 46}, mu_skip, &mu},
        {*v, mu_volume, NULL},
        {{UI_W / 2 - ALL_PAGES * MU_DOT / 2, m->dots_cy - 4, ALL_PAGES * MU_DOT, 8},
         mu_dots, NULL},
        {{t[4].x - 2, t[4].y, CLK_W, font_t.height}, mu_words, &t[4]},
        {{t[6].x - 2, t[6].y, CLK_W, font_s.height}, mu_words, &t[6]},
        {{t[7].x - 2, t[7].y, m->text_w, font_s.height}, mu_words, &t[7]},
        {{t[5].x - 2, t[5].y, PCT_W + 8, font_s.height}, mu_words, &t[5]},
        {{BATT_X, ST_CY - 6, 25, 12}, mu_battery, NULL},
        {{GRAB_X, GRAB_Y, 36, 4}, mu_grab, NULL},
    };
    int rows = MIN(h, BUF_PX / w), n = 0;

    for (int k = 0; k < ARRAY_SIZE(part); k++) { /* only what is in it */
        const struct box *q = &part[k].b;

        if (q->x < x0 + w && q->x + q->w > x0 && q->y < y0 + h && q->y + q->h > y0) {
            part[n++] = part[k];
        }
    }
    wall_for(mu.h.hue);
    cover_begin();
    for (int r0 = 0; r0 < h; r0 += rows) {
        int nr = MIN(rows, h - r0);

        take_buf();
        for (int ry = 0; ry < nr; ry++) {
            int y = y0 + r0 + ry, x = x0, end = x0 + w;
            uint16_t *out = buf + ry * w;

            /* From left to right: bare wallpaper up to the next part, then
             * the run of parts that touch each other. */
            while (x < end) {
                int from = end, to;

                for (int k = 0; k < n; k++) {
                    const struct box *q = &part[k].b;

                    if (y >= q->y && y < q->y + q->h && q->x + q->w > x) {
                        from = MIN(from, MAX(q->x, x));
                    }
                }
                wall_row(y, x, from - x, out + x - x0);
                to = from;
                for (int k = 0; k < n && to < end; k++) {
                    const struct box *q = &part[k].b;

                    if (y >= q->y && y < q->y + q->h && q->x <= to && q->x + q->w > to) {
                        to = MIN(q->x + q->w, end);
                        k = -1; /* it may reach one passed over */
                    }
                }
                mu_run(y, from, to, part, n, out + from - x0);
                x = to;
            }
            if (y >= mid && y < mid_end) {
                x = MAX(m->cov_x, x0);
                if (x < MIN(m->cov_x + cov, end)) {
                    cover_row(cov, y - m->cov_y);
                    pack_row(&mu.cov_row[x - m->cov_x], y, x, MIN(m->cov_x + cov, end) - x,
                             out + x - x0);
                }
            }
        }
        blit(x0, y0 + r0, w, nr);
    }
}

/* A length of time, "3:52", or "1:03:52". */
static void mu_time(char *s, size_t n, int t) {
    if (t >= 3600) {
        snprintf(s, n, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    } else {
        snprintf(s, n, "%d:%02d", t / 60, t % 60);
    }
}

/* What to draw, from what the computer said and the time since. */
static void mu_load(void) {
    struct host_info h = host_now();
    int since = (k_uptime_get_32() - h.at) / 1000;

    if (!h.cover) {
        h.accent = MU_ACCENT;
        h.hue = MU_HUE;
    }
    h.pos = MIN(h.pos + (h.playing ? since : 0), h.len);
    strcpy(mu.title, h.title[0] ? h.title : "Nothing playing");
    strcpy(mu.artist, h.title[0] ? h.artist : h.link ? "Play something on the computer" : "");
    fit(mu.title, &font_t, MU->text_w - 4);
    strcpy(mu.album, h.title[0] ? h.album : "");
    fit(mu.artist, &font_s, MU->text_w - 4);
    fit(mu.album, &font_s, MU->text_w - 4);
    mu.fill = h.len ? h.pos * MU->bar.w / h.len : 0;
    mu.gone[0] = mu.len[0] = '\0';
    if (h.len) {
        mu_time(mu.gone, sizeof(mu.gone), h.pos);
        mu_time(mu.len, sizeof(mu.len), h.len);
    }
    clock_says(mu.clock, mu.date);
    if (mu.held != MU_VOL && k_uptime_get() >= mu.mine) {
        mu.vol = h.volume <= 100 ? h.volume : 50; /* not known: springs back to the middle */
    }
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    mu.bat = zmk_battery_state_of_charge();
    snprintf(mu.pct, sizeof(mu.pct), "%d%%", MIN(mu.bat, 100));
#endif
    mu.plugged = plugged();
    mu.acc = rgb_of(h.accent);
    mu.hue = rgb_of(h.hue);
    mu.cover = h.cover ? host_info_cover() : NULL;
    mu.cov_px = mu.cover ? host_cover_px(mu.cover) : 0;
    if (!mu.cov_px) {
        mu.cover = NULL; /* another song's began between the two */
    }
    mu.h = h;
}

static void mu_draw_vol(void) {
    mu_box(MU->vol.x, MU->vol.y, MU->vol.w, MU->vol.h);
}

static void mu_draw_keys(void) {
    mu_box(MU->cx - MU->gap - 23, MU->play_y - 43, 2 * MU->gap + 46, 86);
}

/* Draw what is not as it was. */
static void mu_update(void) {
    const struct mu_layout *m = MU;
    const struct host_info was = mu.h;
    const struct host_cover *cover = mu.cover;
    char title[sizeof(mu.title)], artist[sizeof(mu.artist)], album[sizeof(mu.album)];
    char gone[sizeof(mu.gone)], len[sizeof(mu.len)], clock[sizeof(mu.clock)];
    char date[sizeof(mu.date)];
    int px = mu.cov_px, fill_ = mu.fill, vol = mu.vol, bat = mu.bat;
    bool plug = mu.plugged;

    strcpy(title, mu.title);
    strcpy(artist, mu.artist);
    strcpy(album, mu.album);
    strcpy(date, mu.date);
    strcpy(gone, mu.gone);
    strcpy(len, mu.len);
    strcpy(clock, mu.clock);
    mu_load();
    if (was.accent != mu.h.accent || was.hue != mu.h.hue) {
        mu_box(0, 0, UI_W, UI_H); /* every glow is another colour */
        return;
    }
    if (cover != mu.cover || px != mu.cov_px || was.cover != mu.h.cover) {
        mu_box(m->cov_x, m->cov_y, m->cov, m->cov);
    }
    if (strcmp(title, mu.title) || strcmp(artist, mu.artist) || strcmp(album, mu.album)) {
        mu_box(m->cx - m->text_w / 2, m->title_cy - 14, m->text_w,
               m->album_cy - m->title_cy + 24);
    }
    if (fill_ != mu.fill || strcmp(gone, mu.gone) || strcmp(len, mu.len)) {
        mu_box(m->bar.x - 10, m->bar.y - 10, m->bar.w + 20, 42);
    }
    if (was.playing != mu.h.playing) {
        mu_draw_keys();
    }
    if (vol != mu.vol) {
        mu_draw_vol();
    }
    if (strcmp(clock, mu.clock) || strcmp(date, mu.date)) {
        mu_box(CLK_X - 2, CLK_Y, CLK_W, STRIP_TOP - CLK_Y);
    }
    if (bat != mu.bat || plug != mu.plugged) {
        mu_box(PCT_X - 8, ST_CY - 9, UI_W - PCT_X, 18);
    }
}

/* Once a second the song is a second further. */
static void mu_tick_fn(struct k_work *work) {
    if (!music_shown()) {
        return; /* draw_music starts it again */
    }
    if (bl_state != BL_OFF) {
        mu_update();
        if (mu.h.playing) {
            mw_go();
        }
    }
    k_work_reschedule_for_queue(&ui_q, k_work_delayable_from_work(work), K_SECONDS(1));
}

static K_WORK_DELAYABLE_DEFINE(mu_tick, mu_tick_fn);

static void draw_music(void) {
    uint32_t t = k_uptime_get_32();

    page = PAGE_DECK;
    music_release(); /* a finger from before this page was drawn */
    mu_load();
    if (t - mw.at > 1000) {
        memset(mw.lev, 0, sizeof(mw.lev)); /* how loud it was then */
    }
    mw_shape();
    mu_box(0, 0, UI_W, UI_H);
    flush();
    page_drawn(t);
    mw_go();
    k_work_reschedule_for_queue(&ui_q, &mu_tick, K_SECONDS(1));
}

/* --- touch ------------------------------------------------------------------- */

static int mu_hit(int x, int y) {
    const struct box *s = &MU->side, *v = &MU->vol;

    for (int k = -1; k <= 1; k++) {
        if (in_circle(x, y, MU->cx + k * MU->gap, MU->play_y, k ? 32 : 38)) {
            return MU_PLAY + k;
        }
    }
    if (inside(x, y, s->x - 8, s->y, s->w + 12, s->h)) {
        return MU_HOME + MIN((y - s->y) / MU_SIDE_H, MU_SIDE_N - 1);
    }
    if (mu.clock[0] && inside(x, y, 0, 14, CLK_X + CLK_W, 40)) {
        return MU_DASH;
    }
    return inside(x, y, v->x, v->y - 4, v->w, v->h + 8) ? MU_VOL : MU_OFF;
}

static bool mu_on_cover(int x, int y) {
    return music_shown() && inside(x, y, MU->cov_x, MU->cov_y, MU->cov, MU->cov);
}

/* What is held is drawn so. */
static void mu_hold(int t) {
    int was = mu.held;

    mu.held = t;
    if (!music_shown() || was == t) {
        return;
    }
    if (was == MU_VOL || t == MU_VOL) {
        mu_draw_vol();
    }
    if ((was >= MU_BACK && was <= MU_NEXT) || (t >= MU_BACK && t <= MU_NEXT)) {
        mu_draw_keys();
    }
    if (was >= MU_HOME || t >= MU_HOME) {
        mu_box(MU->side.x, MU->side.y, MU->side.w, MU->side.h);
    }
}

/* Let go of everything: the page is being left. */
static void music_release(void) {
    mu.held = MU_OFF;
    mu.id = GP_NO_ID;
}

/* The volume follows the finger from where it was, so a touch alone never
 * jumps it. Windows moves 2 a press. */
static void mu_drag(int x) {
    int to = CLAMP(mu.v0 + (x - mu.x0) * 100 / mu_vol_line().w, 0, 100);
    int presses = (to - mu.vol + (to == 100) - (to == 0)) / 2; /* the ends are reached, if odd */

    if (presses) {
        int was = mu.vol, now = CLAMP(was + presses * 2, 0, 100), w = mu_vol_line().w;
        int x0 = MIN(was, now) * w / 100 - 18, x1 = MAX(was, now) * w / 100 + 19;

        music_volume(presses);
        mu.vol = now; /* and only where the knob was and is */
        mu_box(mu_vol_line().x + x0, MU->vol.y, x1 - x0, MU->vol.h);
    }
}

static void mu_act(int t) {
    switch (t) {
    case MU_BACK:
    case MU_NEXT:
        music_key(t == MU_BACK ? MUSIC_PREV : MUSIC_NEXT);
        break;
    case MU_PLAY:
        music_key(MUSIC_PLAY);
        if (mu.h.title[0]) {
            /* At once; the computer's word follows within a second or two. */
            host_info_play(!mu.h.playing);
            mu_update();
            mw_go();
        }
        break;
    case MU_DASH:
        deck_page = DASH_PAGE;
        draw_deck();
        break;
    case MU_HOME:
        deck = false;
        panel_close();
        break;
    case MU_KEYS:
        deck_page = MIN(mu_from, deck_page_count - 1);
        draw_deck();
        break;
    case MU_SET:
        draw_settings();
        break;
    }
}

/* A finger on the music screen. True if it is on a control; false leaves it
 * to the page (turning, the pull). */
static bool music_touch(uint8_t id, enum ui_touch phase, int16_t x, int16_t y) {
    if (phase == UI_DOWN) {
        int t = mu_hit(x, y);

        if (mu.id != GP_NO_ID || t == MU_OFF) {
            return t != MU_OFF; /* a second finger on a control: nothing */
        }
        mu.id = id;
        mu.x0 = x;
        mu.v0 = mu.vol;
        mu_hold(t);
        return true;
    }
    if (id != mu.id) {
        return false;
    }
    if (phase == UI_MOVE) {
        if (mu.held == MU_VOL) {
            mu_drag(x);
        } else if (mu_hit(x, y) != mu.held) {
            mu_hold(MU_OFF); /* slid off: not a press */
        }
        return true;
    }
    int t = mu.held;

    if (t == MU_VOL) {
        mu.mine = k_uptime_get() + 2500; /* the last presses, and the computer's answer */
        host_info_volume(mu.h.volume <= 100 ? mu.vol : mu.h.volume);
    }
    mu.id = GP_NO_ID;
    mu_hold(MU_OFF);
    mu_act(t);
    return true;
}
