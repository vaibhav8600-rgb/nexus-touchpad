/*
 * The music screen's wave, in time with the song: three curves that flow
 * behind the media keys, or a ring of ticks round play. A tap on the cover
 * goes to the other, then to neither. Included by ui_music.c.
 *
 * Its heights are how loud the song is, low, middle and high, as the
 * companion hears it (host_info_wave). Nothing is made up: without them, or
 * paused, it lies calm.
 *
 * What a frame looks like is worked out once (mw_shape), and stays until the
 * next: a part of the page painted again in between fits what is there.
 */

enum { MW_FLOW, MW_RING, MW_OFF, MW_STYLES };

#define MW_FRAME_MS 50
#define MW_LOOP_MS 4000 /* every curve is back where it was */
#define MW_CURVES 3
#define MW_W 226        /* the wider of the two layouts' */
#define MW_REACH 10     /* px: a curve's glow */
#define MW_TICKS 48
#define MW_R 37         /* the ring's inner radius */
#define MW_TICK 12      /* its longest tick */
#define MW_IN 16        /* px from play's middle: no curve is nearer */
#define MW_CUTS 5       /* strips a side is drawn in: each as high as it needs */

static struct {
    uint8_t style;           /* kept across restarts */
    uint32_t at;             /* when the last frame was */
    int t;                   /* ms into the loop */
    int lev[MW_CURVES];      /* 0-4080: low, middle, high */
    union {
        struct {
            int16_t y[MW_CURVES];   /* from play's middle, 1/16 px */
            uint8_t lean[MW_CURVES]; /* how much nearer a steep one is, / 256 */
            uint8_t ink;
            int8_t top, end;        /* px: nothing over or under */
        } col[MW_W];
        uint8_t len[MW_TICKS]; /* 1/16 px */
    };
    uint8_t fall[MW_REACH * 16]; /* a curve's light, by the distance, 1/16 px */
} mw;

static void mu_box(int x0, int y0, int w, int h);

/* All it can reach, in either style. */
static struct box mw_box(void) {
    int w = MU->gap + 35, h = MW_R + MW_TICK + 1;

    return (struct box){MU->cx - w, MU->play_y - h, mw.style == MW_OFF ? 0 : 2 * w, 2 * h};
}

/* Turns, frequency and phase in 1/1024. The curves go their own ways. */
static void mw_flow(void) {
    static const struct {
        int16_t waves, turns, phase;
    } curve[MW_CURVES] = {{1536, 2, 0}, {2355, -3, 310}, {3277, 4, 652}};
    int w = mw_box().w;

    for (int x = 0; x < w; x++) {
        int u = (2 * x + 1) * 512 / w; /* 0-1023 along it */
        int env = MIN(dial_sin(u / 2) * 5 / 4, 4096);
        int lo = INT16_MAX, hi = INT16_MIN;

        /* Bright all along, but at its ends and over the top of play. */
        mw.col[x].ink =
            isqrt(isqrt(env << 18)) * CLAMP(abs(2 * x + 1 - w) / 2 - MW_IN, 0, 8) * 32 / 182;
        env = env * (3277 + env / 5) / 4096;
        for (int i = 0; i < MW_CURVES; i++) {
            int swell = dial_sin(u * 11 / 10 + mw.t * 2048 / MW_LOOP_MS + i * 341);
            int amp = (32 + mw.lev[i] * 28 / 255) * env / 4096 * (3523 + swell * 14 / 100) / 4096;
            int y = amp * dial_sin(u * curve[i].waves / 1024 + curve[i].phase -
                                   curve[i].turns * mw.t * 1024 / MW_LOOP_MS) / 4096;

            mw.col[x].y[i] = y;
            lo = MIN(lo, y);
            hi = MAX(hi, y);
        }
        mw.col[x].top = (lo >> 4) - MW_REACH;
        mw.col[x].end = (hi >> 4) + MW_REACH + 1;
    }
    for (int x = 0; x < w; x++) {
        for (int i = 0; i < MW_CURVES; i++) {
            int d = mw.col[MIN(x + 1, w - 1)].y[i] - mw.col[MAX(x - 1, 0)].y[i];

            mw.col[x].lean[i] = 255 * 32 / isqrt(32 * 32 + d * d);
        }
    }
}

/* Low at the top, high at the bottom, the same on both sides. */
static void mw_ring(void) {
    for (int k = 0; k < MW_TICKS; k++) {
        int s = MIN(k, MW_TICKS - k), i = s / 12 < 2 ? s / 12 : 1, f = s - i * 12;
        int lev = (mw.lev[i] * (12 - f) + mw.lev[i + 1] * f) / 12;
        int sway = dial_sin(mw.t * 4096 / MW_LOOP_MS + k * k * 133);

        mw.len[k] = MIN(32 + lev * 13 / 255 * (2458 + sway * 4 / 10) / 4096, MW_TICK * 16);
    }
}

static void mw_shape(void) {
    if (!mw.fall[0]) {
        for (int d = 0; d < ARRAY_SIZE(mw.fall); d++) {
            int t = 256 - d * d / 100; /* a soft glow round a line 2 px thick */

            mw.fall[d] = CLAMP((26 - d) * 16, 0, 184) + 71 * t / 256 * t / 256 * t / 256;
        }
    }
    if (mw.style == MW_FLOW) {
        mw_flow();
    } else if (mw.style == MW_RING) {
        mw_ring();
    }
}

static void mu_flow(int x, int y, void *p, struct rgb *c) {
    int k = x - MU->cx + MU->gap + 35, py = y - MU->play_y, dx = abs(x - MU->cx);

    if (py < mw.col[k].top || py >= mw.col[k].end || dx * dx + py * py < 28 * 28) {
        return; /* or under play */
    }
    int ink = mw.col[k].ink, away = dx - MU->gap;

    away = away * away + py * py;
    if (away < 24 * 24) { /* fainter behind back and next */
        ink = ink * (256 - MIN((24 * 24 - away) * 154 / 351, 154)) / 256;
    }
    for (int i = 0; i < MW_CURVES; i++) {
        int d = abs(py * 16 + 8 - mw.col[k].y[i]) * mw.col[k].lean[i] / 256;

        if (d >= ARRAY_SIZE(mw.fall)) {
            continue;
        }
        d = mw.fall[d] * ink / 256;
        if (i == 0) {
            over(c, 150, 110, 255, d * 9 / 16);
        } else if (i == 1) {
            over(c, ACC, d * 3 / 4);
        } else {
            over(c, (mu.acc.r * 2 + 765) / 5, (mu.acc.g * 2 + 765) / 5, (mu.acc.b * 2 + 765) / 5,
                 d * 13 / 16);
        }
    }
}

static void mu_ring(int x, int y, void *p, struct rgb *c) {
    int dx = x - MU->cx, dy = y - MU->play_y, d = dx * dx + dy * dy;

    if (d < (MW_R - 2) * (MW_R - 2) || d > (MW_R + MW_TICK + 2) * (MW_R + MW_TICK + 2)) {
        return;
    }
    d = mu_dist(x, y, MU->cx, MU->play_y);

    int a = dial_angle(dx * 2 + 1, dy * 2 + 1) * MW_TICKS, k = (a + 512) / 1024;
    int in = MIN(d - (MW_R - 1) * 16, MW_R * 16 + mw.len[k % MW_TICKS] - d);

    if (in > 0) {
        int e = arc16(abs(a - k * 1024), d, MW_TICKS); /* to the tick's line */

        over(c, ACC, MIN(in, 16) * CLAMP(26 - e, 0, 16) * 9 / 10);
    }
}

/* How high the curves reach in w columns from x on. */
static void mw_reach(int x, int w, int *top, int *end) {
    for (int i = x; i < x + w; i++) {
        *top = MIN(*top, mw.col[i].top);
        *end = MAX(*end, mw.col[i].end);
    }
}

/* The next frame: in strips, over what was there and what is now. The middle
 * of play, where nothing moves, is left alone. */
static void mw_draw(void) {
    int cx = MU->cx, cy = MU->play_y, w = MU->gap + 35;

    if (mw.style == MW_RING) {
        mw_shape();
        for (int x = -MW_R - MW_TICK - 1; x < MW_R + MW_TICK + 1; x += 10) {
            int near = x < 0 ? -x - 10 : x, far = near + 10;
            int in = MW_R - 2, out = MW_R + MW_TICK + 1;

            in = far < in ? isqrt(in * in - far * far) : 0;
            out = isqrt(out * out - near * near) + 1;
            mu_box(cx + x, cy - out, 10, in ? out - in : 2 * out);
            if (in) {
                mu_box(cx + x, cy + in, 10, out - in);
            }
        }
    } else if (mw.style == MW_FLOW) {
        int at[2 * MW_CUTS], top[2 * MW_CUTS], end[2 * MW_CUTS], cut = (w - MW_IN) / MW_CUTS + 1;

        for (int i = 0; i < 2 * MW_CUTS; i++) {
            at[i] = i < MW_CUTS ? MIN(i * cut, w - MW_IN - cut) : w + MW_IN + (i - MW_CUTS) * cut;
            at[i] = MIN(at[i], 2 * w - cut);
            top[i] = end[i] = 0;
            mw_reach(at[i], cut, &top[i], &end[i]);
        }
        mw_shape();
        for (int i = 0; i < 2 * MW_CUTS; i++) {
            mw_reach(at[i], cut, &top[i], &end[i]);
            mu_box(cx - w + at[i], cy + top[i], cut, end[i] - top[i]);
        }
    }
}

/* A frame. It takes no more than half of this thread's time: what a touch
 * asks for is drawn here too. */
static void mw_fn(struct k_work *work) {
    bool run = music_shown() && bl_state != BL_OFF && mw.style != MW_OFF;
    bool on = run && mu.h.playing;
    uint32_t now = k_uptime_get_32(), v = on ? host_info_wave() : 0;

    host_info_wave_on(on);
    if (!run) {
        return;
    }
    for (int i = 0; i < MW_CURVES; i++) { /* up at once, down gently */
        int to = (v >> 8 * i & 255) * 16, d = to - mw.lev[i];

        mw.lev[i] = d < 0 && d > -16 ? to : mw.lev[i] + (d > 0 ? d * 3 / 4 : d * 2 / 7);
        on |= mw.lev[i] != 0;
    }
    mw.t = (mw.t + MIN(now - mw.at, 200)) % MW_LOOP_MS;
    mw.at = now;
    if (mu.held != MU_VOL) { /* the finger's drag comes first */
        mw_draw();
    }
    if (on) {
        int took = k_uptime_get_32() - now;

        k_work_reschedule_for_queue(&ui_q, k_work_delayable_from_work(work),
                                    K_MSEC(MAX(MW_FRAME_MS - took, took)));
    }
}

static K_WORK_DELAYABLE_DEFINE(mw_work, mw_fn);

/* The song plays, or did: it moves until it lies calm. */
static void mw_go(void) {
    k_work_schedule_for_queue(&ui_q, &mw_work, K_NO_WAIT);
}

static void mw_load(uint8_t style) {
    mw.style = style % MW_STYLES;
}

/* The next style: the cover was tapped. */
static void mw_next(void) {
    struct box b = mw_box(), now;

    mw.style = (mw.style + 1) % MW_STYLES;
    now = mw_box();
    mw_shape();
    b = b.w ? b : now;
    mu_box(b.x, b.y, b.w, b.h);
    mw_go();
#if IS_ENABLED(CONFIG_SETTINGS)
    settings_save_one("nexus_ui/wave", &mw.style, sizeof(mw.style));
#endif
}
