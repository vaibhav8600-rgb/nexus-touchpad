/*
 * The button editor, on the glass: hold a shortcut button and change what it
 * does, its icon, colour and label, then Done. Included by ui.c (after the
 * shortcut pad) for its painting, text and touch helpers; it is one screen of
 * the panel, PAGE_EDIT. tools/render_screens.py draws the same.
 *
 *   Edit button   Cancel / Done, a live preview and what it does, Remove,
 *                 tabs: Action (built-in, key combo, app or link), Icon,
 *                 Colour, Label (a keyboard)
 *   Key combo     Ctrl / Shift / Alt / Win, then a key from five sets
 *   App or link   a keyboard for the name typed into Windows' Run box
 *
 * Everything changes a working copy (ed.s); only Done puts it on the page.
 */

enum ed_screen { ED_OFF, ED_EDIT, ED_COMBO, ED_RUN };
enum ed_tab { TAB_ACTION, TAB_ICON, TAB_COLOUR, TAB_LABEL, TAB_COUNT };

static struct {
    uint8_t screen;     /* enum ed_screen */
    uint8_t tab;        /* enum ed_tab */
    uint8_t from, slot; /* the page and the button */
    uint8_t icon_page, combo_set, kb_layer;
    uint8_t paint_title; /* the Colour tab colours the title, not the button */
    bool shift;         /* the next letter in capitals */
    bool bad;           /* Done found it unfinished: the summary says why, in red */
    struct shortcut s;  /* the button as it is being edited */
} ed;

static const char *const tab_names[TAB_COUNT] = {"Action", "Icon", "Colour", "Label"};

/* The colours on offer: deck.h's K_*. */
static const uint16_t ed_colours[] = {K_BLUE,  K_INDIGO, K_PURPLE, K_PINK, K_RED,  K_ORANGE,
                                      K_YELLOW, K_GREEN, K_MINT,   K_TEAL, K_BROWN, K_GRAY};

/* --- keys, by name -------------------------------------------------------- */

#define KB(id) ((0x07 << 16) | (id)) /* a keyboard key's HID usage */
#define CN(id) ((0x0C << 16) | (id)) /* a consumer (media) key's */

struct named_key {
    const char *name;
    uint32_t usage;
};

static const struct named_key set_letters[] = {
    {"A", KB(0x04)}, {"B", KB(0x05)}, {"C", KB(0x06)}, {"D", KB(0x07)}, {"E", KB(0x08)},
    {"F", KB(0x09)}, {"G", KB(0x0A)}, {"H", KB(0x0B)}, {"I", KB(0x0C)}, {"J", KB(0x0D)},
    {"K", KB(0x0E)}, {"L", KB(0x0F)}, {"M", KB(0x10)}, {"N", KB(0x11)}, {"O", KB(0x12)},
    {"P", KB(0x13)}, {"Q", KB(0x14)}, {"R", KB(0x15)}, {"S", KB(0x16)}, {"T", KB(0x17)},
    {"U", KB(0x18)}, {"V", KB(0x19)}, {"W", KB(0x1A)}, {"X", KB(0x1B)}, {"Y", KB(0x1C)},
    {"Z", KB(0x1D)},
};
static const struct named_key set_numbers[] = {
    {"1", KB(0x1E)}, {"2", KB(0x1F)}, {"3", KB(0x20)}, {"4", KB(0x21)}, {"5", KB(0x22)},
    {"6", KB(0x23)}, {"7", KB(0x24)}, {"8", KB(0x25)}, {"9", KB(0x26)}, {"0", KB(0x27)},
    {"-", KB(0x2D)}, {"=", KB(0x2E)}, {"[", KB(0x2F)}, {"]", KB(0x30)}, {"\\", KB(0x31)},
    {";", KB(0x33)}, {"'", KB(0x34)}, {"`", KB(0x35)}, {",", KB(0x36)}, {".", KB(0x37)},
    {"/", KB(0x38)},
};
static const struct named_key set_fkeys[] = {
    {"F1", KB(0x3A)},  {"F2", KB(0x3B)},  {"F3", KB(0x3C)},  {"F4", KB(0x3D)},
    {"F5", KB(0x3E)},  {"F6", KB(0x3F)},  {"F7", KB(0x40)},  {"F8", KB(0x41)},
    {"F9", KB(0x42)},  {"F10", KB(0x43)}, {"F11", KB(0x44)}, {"F12", KB(0x45)},
    {"F13", KB(0x68)}, {"F14", KB(0x69)}, {"F15", KB(0x6A)}, {"F16", KB(0x6B)},
    {"F17", KB(0x6C)}, {"F18", KB(0x6D)}, {"F19", KB(0x6E)}, {"F20", KB(0x6F)},
    {"F21", KB(0x70)}, {"F22", KB(0x71)}, {"F23", KB(0x72)}, {"F24", KB(0x73)},
};
static const struct named_key set_media[] = {
    {"Play", CN(0xCD)},   {"Next", CN(0xB5)},   {"Prev", CN(0xB6)},  {"Stop", CN(0xB7)},
    {"Vol +", CN(0xE9)},  {"Vol -", CN(0xEA)},  {"Mute", CN(0xE2)},  {"Brt +", CN(0x6F)},
    {"Brt -", CN(0x70)},  {"Calc", CN(0x192)},  {"Mail", CN(0x18A)}, {"Home", CN(0x223)},
    {"Search", CN(0x221)},
};
static const struct named_key set_nav[] = {
    {"Up", KB(0x52)},   {"Down", KB(0x51)},  {"Left", KB(0x50)}, {"Right", KB(0x4F)},
    {"Home", KB(0x4A)}, {"End", KB(0x4D)},   {"PgUp", KB(0x4B)}, {"PgDn", KB(0x4E)},
    {"Ins", KB(0x49)},  {"Del", KB(0x4C)},   {"Esc", KB(0x29)},  {"Tab", KB(0x2B)},
    {"Enter", KB(0x28)}, {"Bksp", KB(0x2A)}, {"Space", KB(0x2C)}, {"PrtSc", KB(0x46)},
    {"Menu", KB(0x65)}, {"Pause", KB(0x48)},
};

static const struct {
    const char *name;
    const struct named_key *keys;
    uint8_t n;
} key_sets[] = {
    {"ABC", set_letters, ARRAY_SIZE(set_letters)},
    {"123", set_numbers, ARRAY_SIZE(set_numbers)},
    {"F", set_fkeys, ARRAY_SIZE(set_fkeys)},
    {"Media", set_media, ARRAY_SIZE(set_media)},
    {"Nav", set_nav, ARRAY_SIZE(set_nav)},
};
#define KEY_SETS ARRAY_SIZE(key_sets)

static const char *const mod_names[4] = {"Ctrl", "Shift", "Alt", "Win"};

/* A key's name ("Vol +", "F5"), or NULL if no set has it. */
static const char *usage_name(uint32_t usage) {
    for (int s = 0; s < KEY_SETS; s++) {
        for (int i = 0; i < key_sets[s].n; i++) {
            if (key_sets[s].keys[i].usage == usage) {
                return key_sets[s].keys[i].name;
            }
        }
    }
    return NULL;
}

/* "Ctrl+Shift+B" into buf; "No key yet" for none. */
static void combo_name(uint32_t key, char *buf, int size) {
    uint8_t mods = key >> 24;
    const char *name = usage_name(key & 0xFFFFFF);
    int n = 0;

    buf[0] = '\0';
    if (!(key & 0xFFFF)) {
        snprintf(buf, size, "No key yet");
        return;
    }
    for (int m = 0; m < 4; m++) {
        if (mods & (BIT(m) | BIT(m + 4))) { /* left or right: one name */
            n += snprintf(buf + n, MAX(size - n, 0), "%s+", mod_names[m]);
        }
    }
    if (name) {
        snprintf(buf + n, MAX(size - n, 0), "%s", name);
    } else {
        snprintf(buf + n, MAX(size - n, 0), "key %x", (unsigned)(key & 0xFFFF));
    }
}

/* What the button does, as the preview says it. */
static void ed_summary(char *buf, int size) {
    if (ed.s.run[0]) {
        snprintf(buf, size, "Opens %s", ed.s.run);
    } else {
        char combo[40];

        combo_name(ed.s.key, combo, sizeof(combo));
        snprintf(buf, size, ed.s.key & 0xFFFF ? "Sends %s" : "%s", combo);
    }
}

/* --- icons on offer: the built-in ones, then yours ------------------------ */

#define ICON_CELL 44
#define ICON_GAP 4
#define ICON_COLS 6
#define ICON_ROWS 3 /* under the size switch */
#define ICONS_PER_PAGE (ICON_COLS * ICON_ROWS)

/* The n-th icon on offer, or -1 past the last. */
static int icon_at(int n) {
    if (n < ICON_COUNT) {
        return n;
    }
    n -= ICON_COUNT;
    for (int k = 0; k < DECK_USER_ICONS; k++) {
        if (deck_user_icon(k) && n-- == 0) {
            return DECK_USER_ICON + k;
        }
    }
    return -1;
}

static int icon_pages(void) {
    int n = ICON_COUNT;

    while (icon_at(n) >= 0) {
        n++;
    }
    return (n + ICONS_PER_PAGE - 1) / ICONS_PER_PAGE;
}

/* --- drawing helpers ------------------------------------------------------ */

/* A button as the pad draws it, anywhere, size px square. */
static void draw_tile(int x, int y, int size, const struct shortcut *s, bool pressed) {
    struct key_look k = {
        s, deck_icon(s->icon), deck_icon_rgb(s->icon),
        pressed ? mix(C_BLACK, s->color, 6) : s->color,
        (size - text_w(&font_s, s->label, 0)) / 2, text_y(&font_s, size * 70 / 88)};

    k.size = size;
    k.icon_y = size * 14 / 88;
    key_look_place(&k);
    paint(x, y, size, size, key_px, &k);
}

/* A key on a keyboard or picker: a rounded face, its name centred. */
static void cap(int x, int y, int w, int h, const char *s, bool on, bool dim) {
    uint16_t face = on ? C_BLUE : C_FILL;
    const struct aa_font *f = strlen(s) <= 2 ? &font_m : &font_s;
    int tw = text_w(f, s, 0);

    rrect(x, y, w, h, 6 * 16, face, C_BLACK);
    text(x + (w - tw) / 2, text_y(f, y + h / 2), tw, AL_LEFT, f, s, 0, dim ? C_GRAY3 : C_WHITE,
         face);
}

/* Line art: segments (px, in a w x h box) drawn white over bg. */
struct strokes {
    const int8_t (*seg)[4];
    int n, w16;
    uint16_t bg;
};

static uint16_t strokes_px(int px, int py, const void *p) {
    const struct strokes *s = p;
    int a = 0;

    for (int i = 0; i < s->n; i++) {
        a = MAX(a, seg_ink(px, py, s->seg[i][0] * 16, s->seg[i][1] * 16, s->seg[i][2] * 16,
                           s->seg[i][3] * 16, s->w16));
    }
    return mix(C_WHITE, s->bg, a);
}

static const int8_t tick_art[][4] = {{4, 9, 8, 13}, {8, 13, 14, 5}};
static const int8_t shift_art[][4] = {{9, 2, 2, 9},  {9, 2, 16, 9}, {5, 9, 5, 16}, {13, 9, 13, 16},
                                      {5, 16, 13, 16}, {2, 9, 5, 9}, {13, 9, 16, 9}};
static const int8_t bksp_art[][4] = {{7, 3, 2, 9},  {2, 9, 7, 15},  {7, 3, 19, 3}, {7, 15, 19, 15},
                                     {19, 3, 19, 15}, {10, 6, 15, 12}, {15, 6, 10, 12}};

/* A key with a symbol on it. on: shift held. */
static void sym_cap(int x, int y, int w, int h, const int8_t (*art)[4], int n, int aw, bool on) {
    uint16_t face = on ? C_BLUE : C_FILL;
    struct strokes s = {art, n, 36, face};

    rrect(x, y, w, h, 6 * 16, face, C_BLACK);
    paint(x + (w - aw) / 2, y + (h - 19) / 2, aw, 19, strokes_px, &s);
}

/* The title bar: left in blue, the title centred, right in blue (or none). */
static void ed_header(const char *title, const char *left, const char *right) {
    int tw = text_w(&font_m, title, 0);

    text(12, text_y(&font_m, 22), 90, AL_LEFT, &font_m, left, 0, C_BLUE, C_BLACK);
    text((UI_W - tw) / 2, text_y(&font_m, 22), tw, AL_LEFT, &font_m, title, 0, C_WHITE, C_BLACK);
    if (right) {
        text(UI_W - 102, text_y(&font_m, 22), 90, AL_RIGHT, &font_m, right, 0, C_BLUE, C_BLACK);
    }
}

/* A segmented control at b, n names, sel chosen. */
static void segmented(const struct box *b, const char *const *names, int n, int sel) {
    int sw = b->w / n;

    rrect(b->x, b->y, b->w, b->h, 8 * 16, C_FILL, C_BLACK);
    rrect(b->x + sel * sw + 2, b->y + 2, sw - 4, b->h - 4, 7 * 16, C_GRAY3, C_FILL);
    for (int i = 0; i < n; i++) {
        int tw = text_w(&font_s, names[i], 0);

        text(b->x + i * sw + (sw - tw) / 2, text_y(&font_s, b->y + b->h / 2), tw, AL_LEFT,
             &font_s, names[i], 0, C_WHITE, i == sel ? C_GRAY3 : C_FILL);
    }
}

/* --- the keyboard ----------------------------------------------------------- */

enum kb_kind { KB_CHAR, KB_SHIFT, KB_BKSP, KB_LAYER, KB_SPACE };

struct kb_key {
    struct box b;
    char c;
    uint8_t kind;
};

#define KB_H 38
#define KB_GAP 5
#define KB_KEYS 36
#define KB_TALL (4 * KB_H + 3 * KB_GAP) /* its height */

static const char *const kb_rows[2][3] = {
    {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
    {"1234567890", "-/:;()&@\"", ".,?!'_=\\"},
};

/* The keyboard's keys, at (x, y), w wide: their boxes and what they are. */
static int kb_keys(int x, int y, int w, struct kb_key *out) {
    int kw = MIN((w - 9 * 4) / 10, 40), n = 0;

    for (int r = 0; r < 3; r++) {
        const char *row = kb_rows[ed.kb_layer][r];
        int len = strlen(row);
        int rx = x + (w - (len * kw + (len - 1) * 4)) / 2;

        if (r == 2) {
            out[n++] = (struct kb_key){{x, y, 42, KB_H}, 0, KB_SHIFT};
            out[n++] = (struct kb_key){{x + w - 42, y, 42, KB_H}, 0, KB_BKSP};
        }
        for (int i = 0; i < len; i++) {
            out[n++] = (struct kb_key){{rx + i * (kw + 4), y, kw, KB_H}, row[i], KB_CHAR};
        }
        y += KB_H + KB_GAP;
    }
    out[n++] = (struct kb_key){{x, y, 66, KB_H}, 0, KB_LAYER};
    out[n++] = (struct kb_key){{x + 70, y, w - 70, KB_H}, ' ', KB_SPACE};
    return n;
}

/* The text being typed: the label, or the app or link. */
static char *kb_text(int *limit) {
    if (ed.screen == ED_RUN) {
        *limit = sizeof(ed.s.run) - 1;
        return ed.s.run;
    }
    *limit = sizeof(ed.s.label) - 1;
    return ed.s.label;
}

/* c as the keyboard would type it now (shift: capitals). */
static char kb_char(char c) {
    return ed.shift && c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* What the field may hold: any printable for a label, DECK_RUN_CHARS for a
 * name the touchpad types. */
static bool kb_allowed(char c) {
    return ed.screen != ED_RUN || (c && strchr(DECK_RUN_CHARS, c));
}

static void draw_kb_key(const struct kb_key *k) {
    const struct box *b = &k->b;
    char s[2] = {kb_char(k->c), '\0'};

    switch (k->kind) {
    case KB_SHIFT:
        if (ed.kb_layer == 0) {
            sym_cap(b->x, b->y, b->w, b->h, shift_art, ARRAY_SIZE(shift_art), 19, ed.shift);
        } else {
            cap(b->x, b->y, b->w, b->h, "", false, true); /* nothing to shift */
        }
        break;
    case KB_BKSP:
        sym_cap(b->x, b->y, b->w, b->h, bksp_art, ARRAY_SIZE(bksp_art), 22, false);
        break;
    case KB_LAYER:
        cap(b->x, b->y, b->w, b->h, ed.kb_layer ? "ABC" : "123", false, false);
        break;
    case KB_SPACE:
        cap(b->x, b->y, b->w, b->h, "space", false, !kb_allowed(' '));
        break;
    default:
        cap(b->x, b->y, b->w, b->h, s, false, !kb_allowed(kb_char(k->c)));
    }
}

static void draw_keyboard(int x, int y, int w) {
    struct kb_key keys[KB_KEYS];
    int n = kb_keys(x, y, w, keys);

    /* Cleared first: the layers' rows don't line up (7 letters, 8 signs). */
    fill(x, y, w, KB_TALL, C_BLACK);
    for (int i = 0; i < n; i++) {
        draw_kb_key(&keys[i]);
    }
}

/* The field: what is typed, a caret, and how much room is left. */
static void draw_field(int x, int y, int w) {
    int limit;
    char *s = kb_text(&limit);
    char shown[DECK_RUN + 2], count[8];
    int cw;

    snprintf(shown, sizeof(shown), "%s|", s);
    snprintf(count, sizeof(count), "%d/%d", (int)strlen(s), limit);
    cw = text_w(&font_s, count, 0);
    rrect(x, y, w, 40, 10 * 16, C_TILE, C_BLACK);
    /* A long name shows its end, where the caret is. */
    const char *from = shown;

    while (text_w(&font_m, from, 0) > w - 36 - cw && from[1]) {
        from++;
    }
    text(x + 12, text_y(&font_m, y + 20), w - 30 - cw, AL_LEFT, &font_m, from, 0, C_WHITE, C_TILE);
    text(x + w - 12 - cw, text_y(&font_s, y + 20), cw, AL_LEFT, &font_s, count, 0, C_GRAY, C_TILE);
}

/* --- Edit button ------------------------------------------------------------ */

static void draw_preview(void) {
    char sum[DECK_RUN + 8];
    int cw = L->ed_col_w;

    draw_tile(L->ed_pv_x, L->ed_pv_y, ED_PV, &ed.s, false);
    if (ed.bad) {
        snprintf(sum, sizeof(sum), "%s", !ed.s.label[0] ? "Needs a label" : "Needs an action");
    } else {
        ed_summary(sum, sizeof(sum));
    }
    text(0, text_y(&font_s, L->ed_sum_cy), cw, AL_CENTER, &font_s, sum, 0,
         ed.bad ? C_RED : C_GRAY, C_BLACK);
}

#define ACT_ROW_H 64

static void draw_action_tab(const struct box *b) {
    static const char *const titles[] = {"Built-in shortcut", "Key combo", "App or link"};
    char sub[3][DECK_RUN + 8];
    int now = ed.s.run[0] ? 2 : ed.s.key & 0xFFFF ? 1 : -1;

    snprintf(sub[0], sizeof(sub[0]), "Copy, media, apps and more");
    if (now == 1) {
        combo_name(ed.s.key, sub[1], sizeof(sub[1]));
    } else {
        snprintf(sub[1], sizeof(sub[1]), "Pick keys");
    }
    snprintf(sub[2], sizeof(sub[2]), "%s", now == 2 ? ed.s.run : "Typed into Run (Win+R)");
    rrect(b->x, b->y, b->w, 3 * ACT_ROW_H, 12 * 16, C_TILE, C_BLACK);
    for (int i = 0; i < 3; i++) {
        int y = b->y + i * ACT_ROW_H;

        if (i) {
            fill(b->x + 44, y, b->w - 44, 1, C_FILL);
        }
        if (i == now) { /* a tick: what it does now */
            struct strokes s = {tick_art, ARRAY_SIZE(tick_art), 40, C_BLUE};

            rrect(b->x + 14, y + ACT_ROW_H / 2 - 9, 18, 18, 9 * 16, C_BLUE, C_TILE);
            paint(b->x + 14, y + ACT_ROW_H / 2 - 9, 18, 18, strokes_px, &s);
        }
        text(b->x + 44, text_y(&font_m, y + 24), b->w - 80, AL_LEFT, &font_m, titles[i], 0, C_WHITE,
             C_TILE);
        text(b->x + 44, text_y(&font_s, y + 45), b->w - 80, AL_LEFT, &font_s, sub[i], 0, C_GRAY,
             C_TILE);
        text(b->x + b->w - 24, text_y(&font_m, y + ACT_ROW_H / 2), 12, AL_LEFT, &font_m, ">", 0,
             C_GRAY3, C_TILE);
    }
}

/* The switch at the top of the Icon and Colour tabs. */
#define TAB_SWITCH_H 30
#define TAB_SWITCH_GAP 12

static const char *const size_names[DECK_ICON_SIZES] = {"Normal", "Small", "Large"};
/* Left to right as they read: Small, Normal, Large (enum order is Normal 0). */
static const uint8_t size_order[DECK_ICON_SIZES] = {DECK_ICON_SMALL, DECK_ICON_NORMAL,
                                                    DECK_ICON_LARGE};
static const char *const paint_names[2] = {"Button", "Title"};

static struct box tab_switch(void) {
    const struct box *b = &L->ed_body;

    return (struct box){b->x, b->y, b->w, TAB_SWITCH_H};
}

static void draw_size_switch(void) {
    const char *names[DECK_ICON_SIZES];
    int sel = 0;
    struct box sw = tab_switch();

    for (int i = 0; i < DECK_ICON_SIZES; i++) {
        names[i] = size_names[size_order[i]];
        if (size_order[i] == ed.s.icon_size) {
            sel = i;
        }
    }
    segmented(&sw, names, DECK_ICON_SIZES, sel);
}

static void icon_cell(int i, struct box *c) {
    const struct box *b = &L->ed_body;
    int x0 = b->x + (b->w - (ICON_COLS * ICON_CELL + (ICON_COLS - 1) * ICON_GAP)) / 2;
    int y0 = b->y + TAB_SWITCH_H + TAB_SWITCH_GAP;

    *c = (struct box){x0 + i % ICON_COLS * (ICON_CELL + ICON_GAP),
                      y0 + i / ICON_COLS * (ICON_CELL + ICON_GAP), ICON_CELL, ICON_CELL};
}

struct icon_look {
    const uint8_t *bits;
    const uint16_t *rgb; /* or NULL: white */
    uint16_t bg;
};

static uint16_t icon_px(int px, int py, const void *p) {
    const struct icon_look *k = p;
    int ix = px + 2, iy = py + 2, a = 0; /* 36 of its 40: the icons keep a margin */

    if (ix < ICON_SIZE && iy < ICON_SIZE) {
        uint8_t b = k->bits[iy * (ICON_SIZE / 2) + ix / 2];

        a = ix & 1 ? b & 0xF : b >> 4;
    }
    return mix(k->rgb && a ? k->rgb[iy * ICON_SIZE + ix] : C_WHITE, k->bg, a + (a >> 3));
}

static void draw_icon_cell(int i) {
    struct box c;
    int id = icon_at(ed.icon_page * ICONS_PER_PAGE + i);
    bool on = id == ed.s.icon;
    struct icon_look k = {deck_icon(id), deck_icon_rgb(id), on ? C_BLUE : C_TILE};

    icon_cell(i, &c);
    if (id < 0) {
        fill(c.x, c.y, c.w, c.h, C_BLACK);
        return;
    }
    rrect(c.x, c.y, c.w, c.h, 10 * 16, k.bg, C_BLACK);
    paint(c.x + 4, c.y + 4, 36, 36, icon_px, &k);
}

static void draw_icon_tab(const struct box *b) {
    int pages = icon_pages(), x0 = b->x + b->w / 2 - (pages - 1) * 7 - 4;

    draw_size_switch();
    for (int i = 0; i < ICONS_PER_PAGE; i++) {
        draw_icon_cell(i);
    }
    for (int i = 0; i < pages; i++) {
        rrect(x0 + i * 14, b->y + b->h - 14, 8, 8, 64, i == ed.icon_page ? C_WHITE : C_GRAY3,
              C_BLACK);
    }
}

#define SWATCH_COLS 7
#define SWATCH_BOX 40 /* a swatch's square: the disc (34) and its ring */
#define SWATCH_ROW 50
#define TITLE_BLACK RGB(8, 8, 8) /* black, as a title colour (0 is "white") */

/* What the Colour tab offers: the button's twelve, or for a title white
 * (stored as 0, the default) and black first. */
static int swatches(void) {
    return ARRAY_SIZE(ed_colours) + (ed.paint_title ? 2 : 0);
}

static uint16_t swatch_colour(int i) {
    if (ed.paint_title && i < 2) {
        return i == 0 ? 0 : TITLE_BLACK;
    }
    return ed_colours[i - (ed.paint_title ? 2 : 0)];
}

static bool swatch_on(int i) {
    return swatch_colour(i) == (ed.paint_title ? ed.s.label_color : ed.s.color);
}

static void swatch_at(int i, int *cx, int *cy) {
    const struct box *b = &L->ed_body;
    int cell = b->w / SWATCH_COLS;

    *cx = b->x + i % SWATCH_COLS * cell + cell / 2;
    *cy = b->y + TAB_SWITCH_H + TAB_SWITCH_GAP + SWATCH_BOX / 2 + i / SWATCH_COLS * SWATCH_ROW;
}

struct swatch {
    uint16_t c;
    bool on;
};

static uint16_t swatch_px(int px, int py, const void *p) {
    const struct swatch *s = p;
    int c16 = SWATCH_BOX * 8;
    int ring = s->on ? MIN(disc(px, py, c16, c16, 20 * 16), 16 - disc(px, py, c16, c16, 18 * 16))
                     : 0;
    /* White and black discs get a hairline, so they show on black. */
    int edge = s->c == C_WHITE || s->c == TITLE_BLACK
                   ? MIN(disc(px, py, c16, c16, 16 * 16), 16 - disc(px, py, c16, c16, 15 * 16))
                   : 0;

    if (ring > 0) {
        return mix(C_WHITE, C_BLACK, ring);
    }
    if (edge > 0) {
        return mix(C_GRAY3, s->c, edge);
    }
    return mix(s->c, C_BLACK, disc(px, py, c16, c16, 16 * 16));
}

static void draw_swatch(int i) {
    int cx, cy;
    uint16_t c = swatch_colour(i);
    struct swatch s = {c ? c : C_WHITE, swatch_on(i)};

    swatch_at(i, &cx, &cy);
    paint(cx - SWATCH_BOX / 2, cy - SWATCH_BOX / 2, SWATCH_BOX, SWATCH_BOX, swatch_px, &s);
}

static void draw_colour_tab(const struct box *b) {
    struct box sw = tab_switch();

    segmented(&sw, paint_names, 2, ed.paint_title);
    fill(b->x, sw.y + sw.h, b->w, b->h - sw.h, C_BLACK);
    for (int i = 0; i < swatches(); i++) {
        draw_swatch(i);
    }
}

static void draw_label_tab(const struct box *b) {
    draw_field(b->x, b->y, b->w);
    draw_keyboard(b->x, b->y + 52, b->w);
}

static void draw_tab_body(void) {
    const struct box *b = &L->ed_body;

    fill(b->x, b->y, b->w, b->h, C_BLACK);
    switch (ed.tab) {
    case TAB_ACTION:
        draw_action_tab(b);
        break;
    case TAB_ICON:
        draw_icon_tab(b);
        break;
    case TAB_COLOUR:
        draw_colour_tab(b);
        break;
    default:
        draw_label_tab(b);
    }
}

static bool ed_existing(void) {
    return ed.slot < deck_pages[ed.from].n;
}

static void draw_edit_screen(void) {
    fill(0, 0, UI_W, UI_H, C_BLACK);
    ed_header("Edit button", "Cancel", "Done");
    draw_preview();
    if (ed_existing()) {
        text(0, text_y(&font_m, L->ed_rm_cy), L->ed_col_w, AL_CENTER, &font_m, "Remove", 0, C_RED,
             C_BLACK);
    }
    segmented(&L->ed_tabs, tab_names, TAB_COUNT, ed.tab);
    draw_tab_body();
}

/* --- Key combo --------------------------------------------------------------- */

static void mod_cap(int m, struct box *b) {
    int w = (L->ed_mods.w - 3 * 6) / 4;

    *b = (struct box){L->ed_mods.x + m * (w + 6), L->ed_mods.y, w, L->ed_mods.h};
}

static void combo_cap(int i, struct box *b) {
    const struct box *g = &L->ed_grid;
    int cols = L->ed_grid_cols, kh = L->ed_grid_kh;
    int kw = (g->w - (cols - 1) * 6) / cols;

    *b = (struct box){g->x + i % cols * (kw + 6), g->y + i / cols * (kh + 6), kw, kh};
}

static void draw_mod(int m) {
    struct box b;

    mod_cap(m, &b);
    cap(b.x, b.y, b.w, b.h, mod_names[m], (ed.s.key >> 24) & BIT(m), false);
}

static void draw_combo_key(int i) {
    struct box b;
    const struct named_key *k = &key_sets[ed.combo_set].keys[i];

    combo_cap(i, &b);
    cap(b.x, b.y, b.w, b.h, k->name, (ed.s.key & 0xFFFFFF) == k->usage, false);
}

static void draw_combo_line(void) {
    char s[40];

    if (L->ed_combo_cy) {
        combo_name(ed.s.key, s, sizeof(s));
        text(0, text_y(&font_m, L->ed_combo_cy), UI_W, AL_CENTER, &font_m, s, 0, C_WHITE,
             C_BLACK);
    }
}

static void draw_combo_grid(void) {
    const struct box *g = &L->ed_grid;
    const char *names[KEY_SETS];

    for (int s = 0; s < KEY_SETS; s++) {
        names[s] = key_sets[s].name;
    }
    segmented(&L->ed_sets, names, KEY_SETS, ed.combo_set);
    fill(g->x, g->y, g->w, g->h, C_BLACK);
    for (int i = 0; i < key_sets[ed.combo_set].n; i++) {
        draw_combo_key(i);
    }
}

static void draw_combo_screen(void) {
    fill(0, 0, UI_W, UI_H, C_BLACK);
    ed_header("Key combo", "< Back", NULL);
    for (int m = 0; m < 4; m++) {
        draw_mod(m);
    }
    draw_combo_grid();
    draw_combo_line();
}

/* --- App or link ------------------------------------------------------------- */

#define RUN_KB_Y (UI_H - KB_TALL - 12)

static void draw_run_screen(void) {
    const char *hint = UI_W > 400 ? "Typed into Windows' Run box (Win+R): an app, a link, "
                                    "or an app's link"
                                  : "Typed into Windows' Run box (Win+R)";

    fill(0, 0, UI_W, UI_H, C_BLACK);
    ed_header("App or link", "< Back", NULL);
    draw_field(16, 56, UI_W - 32);
    text(0, text_y(&font_s, 112), UI_W, AL_CENTER, &font_s, hint, 0, C_GRAY, C_BLACK);
    draw_keyboard(16, RUN_KB_Y, UI_W - 32);
}

/* --- in and out ----------------------------------------------------------------- */

static void draw_edit(void) {
    uint32_t t = k_uptime_get_32();

    if (ed.screen == ED_COMBO) {
        draw_combo_screen();
    } else if (ed.screen == ED_RUN) {
        draw_run_screen();
    } else {
        draw_edit_screen();
    }
    page = PAGE_EDIT;
    flush();
    LOG_INF("editor drawn in %u ms", k_uptime_get_32() - t);
}

/* Hold on a button: edit it. */
static void edit_open(int from, int slot) {
    memset(&ed, 0, sizeof(ed));
    ed.screen = ED_EDIT;
    ed.from = from;
    ed.slot = slot;
    ed.s = deck_pages[from].keys[slot];
    for (int n = 0; icon_at(n) >= 0; n++) { /* start on the page with its icon */
        if (icon_at(n) == ed.s.icon) {
            ed.icon_page = n / ICONS_PER_PAGE;
        }
    }
    draw_edit();
}

/* Back to the pad's page: kept (Done), or as it was. */
static void edit_close(bool keep) {
    struct deck_page *pg = &deck_pages[ed.from];

    if (keep) {
        pg->keys[ed.slot] = ed.s;
        pg->n = MAX(pg->n, ed.slot + 1);
        deck_save(ed.from);
    }
    deck_page = ed.from;
    ed.screen = ED_OFF;
    draw_deck();
}

static void edit_remove(void) {
    struct deck_page *pg = &deck_pages[ed.from];
    int i = ed.slot;

    if (i < pg->n) {
        memmove(&pg->keys[i], &pg->keys[i + 1], (pg->n - i - 1) * sizeof(pg->keys[0]));
        pg->n--;
        deck_save(ed.from);
    }
    deck_page = ed.from;
    ed.screen = ED_OFF;
    draw_deck();
}

/* The catalog (the pad's own picker) for the editor: what is picked fills
 * the working copy, label, icon and colour too (pick_for_editor, in ui.c). */
static void edit_catalog(void) {
    pick_for_editor = true;
    pick_from = ed.from;
    pick_slot = ed.slot;
    deck_page = ed.from;
    deck_from_default(&pick_cat, &deck_defaults[ed.from]);
    ed.screen = ED_OFF; /* the pad's page draws, in picking */
    draw_deck();
}

/* From pick_done / pick_end: back from the catalog. */
static void edit_catalog_done(const struct shortcut *s) {
    pick_for_editor = false;
    pick_slot = -1;
    deck_page = pick_from;
    ed.screen = ED_EDIT;
    if (s) {
        ed.s = *s;
        ed.bad = false;
    }
    draw_edit();
}

/* --- touches ----------------------------------------------------------------------- */

/* A key of the keyboard at (kx, ky) w wide, touched at (x, y): typed. */
static bool kb_tap(int kx, int ky, int kw, int x, int y, int field_x, int field_y, int field_w) {
    struct kb_key keys[KB_KEYS];
    int n = kb_keys(kx, ky, kw, keys), limit;
    char *s = kb_text(&limit);
    int len = strlen(s);

    for (int i = 0; i < n; i++) {
        const struct kb_key *k = &keys[i];

        if (!inside(x, y, k->b.x - 2, k->b.y - 2, k->b.w + 4, k->b.h + 4)) {
            continue;
        }
        switch (k->kind) {
        case KB_SHIFT:
            if (ed.kb_layer == 0) {
                ed.shift = !ed.shift;
                draw_keyboard(kx, ky, kw);
            }
            return true;
        case KB_LAYER:
            ed.kb_layer = !ed.kb_layer;
            ed.shift = false;
            draw_keyboard(kx, ky, kw);
            return true;
        case KB_BKSP:
            if (len) {
                s[len - 1] = '\0';
            }
            break;
        default: {
            char c = kb_char(k->c);

            if (!kb_allowed(c) || len >= limit) {
                return true;
            }
            s[len] = c;
            s[len + 1] = '\0';
            if (ed.shift) { /* one capital, as a phone's */
                ed.shift = false;
                draw_keyboard(kx, ky, kw);
            }
        }
        }
        draw_field(field_x, field_y, field_w);
        if (ed.screen == ED_EDIT) {
            ed.bad = false;
            draw_preview();
        }
        return true;
    }
    return false;
}

static void edit_screen_tap(int x, int y) {
    const struct box *t = &L->ed_tabs, *b = &L->ed_body;

    if (y < 44) {
        if (x < 100) {
            edit_close(false);
        } else if (x >= UI_W - 100) { /* Done: only if it can be sent */
            struct deck_page one = {"x", 1, {ed.s}};

            if (deck_page_check(&one)) {
                ed.bad = true;
                draw_preview();
            } else {
                edit_close(true);
            }
        }
        return;
    }
    if (ed_existing() && x < L->ed_col_w && y >= L->ed_rm_cy - 18 && y < L->ed_rm_cy + 18 &&
        !inside(x, y, b->x, b->y, b->w, b->h)) {
        edit_remove();
        return;
    }
    if (inside(x, y, t->x, t->y - 6, t->w, t->h + 12)) {
        int tab = CLAMP((x - t->x) * TAB_COUNT / t->w, 0, TAB_COUNT - 1);

        if (tab != ed.tab) {
            ed.tab = tab;
            ed.kb_layer = 0;
            ed.shift = false;
            segmented(t, tab_names, TAB_COUNT, ed.tab);
            draw_tab_body();
        }
        return;
    }
    if (!inside(x, y, b->x, b->y, b->w, b->h)) {
        return;
    }
    switch (ed.tab) {
    case TAB_ACTION: {
        int row = (y - b->y) / ACT_ROW_H;

        if (row == 0) {
            edit_catalog();
        } else if (row == 1) {
            ed.s.run[0] = '\0'; /* a key combo, then */
            ed.screen = ED_COMBO;
            draw_edit();
        } else if (row == 2) {
            ed.screen = ED_RUN;
            ed.kb_layer = 0;
            ed.shift = false;
            draw_edit();
        }
        break;
    }
    case TAB_ICON: {
        struct box sw = tab_switch();

        if (inside(x, y, sw.x, sw.y - 6, sw.w, sw.h + 10)) {
            int z = size_order[CLAMP((x - sw.x) * DECK_ICON_SIZES / sw.w, 0, DECK_ICON_SIZES - 1)];

            if (z != ed.s.icon_size) {
                ed.s.icon_size = z;
                draw_size_switch();
                draw_preview();
            }
            break;
        }
        for (int i = 0; i < ICONS_PER_PAGE; i++) {
            struct box c;
            int id = icon_at(ed.icon_page * ICONS_PER_PAGE + i);

            icon_cell(i, &c);
            if (id >= 0 && inside(x, y, c.x - 2, c.y - 2, c.w + 4, c.h + 4)) {
                int was = ed.s.icon;

                ed.s.icon = id;
                for (int j = 0; j < ICONS_PER_PAGE; j++) { /* the old and the new */
                    int jd = icon_at(ed.icon_page * ICONS_PER_PAGE + j);

                    if (jd == was || jd == id) {
                        draw_icon_cell(j);
                    }
                }
                draw_preview();
                break;
            }
        }
        break;
    }
    case TAB_COLOUR: {
        struct box sw = tab_switch();

        if (inside(x, y, sw.x, sw.y - 6, sw.w, sw.h + 10)) {
            int t = CLAMP((x - sw.x) * 2 / sw.w, 0, 1);

            if (t != ed.paint_title) {
                ed.paint_title = t;
                draw_colour_tab(b);
            }
            break;
        }
        for (int i = 0; i < swatches(); i++) {
            int cx, cy;

            swatch_at(i, &cx, &cy);
            if (abs(x - cx) <= SWATCH_BOX / 2 + 1 && abs(y - cy) <= SWATCH_BOX / 2 + 4) {
                uint16_t *to = ed.paint_title ? &ed.s.label_color : &ed.s.color;
                uint16_t was = *to;

                *to = swatch_colour(i);
                for (int j = 0; j < swatches(); j++) {
                    if (swatch_colour(j) == was || j == i) {
                        draw_swatch(j);
                    }
                }
                draw_preview();
                break;
            }
        }
        break;
    }
    default:
        kb_tap(b->x, b->y + 52, b->w, x, y, b->x, b->y, b->w);
    }
}

static void combo_tap(int x, int y) {
    if (y < 44 && x < 100) {
        ed.screen = ED_EDIT;
        draw_edit();
        return;
    }
    for (int m = 0; m < 4; m++) {
        struct box b;

        mod_cap(m, &b);
        if (inside(x, y, b.x, b.y - 4, b.w, b.h + 8)) {
            ed.s.key ^= (uint32_t)BIT(m) << 24;
            draw_mod(m);
            draw_combo_line();
            return;
        }
    }
    if (inside(x, y, L->ed_sets.x, L->ed_sets.y - 6, L->ed_sets.w, L->ed_sets.h + 12)) {
        int s = CLAMP((x - L->ed_sets.x) * (int)KEY_SETS / L->ed_sets.w, 0, (int)KEY_SETS - 1);

        if (s != ed.combo_set) {
            ed.combo_set = s;
            draw_combo_grid();
        }
        return;
    }
    for (int i = 0; i < key_sets[ed.combo_set].n; i++) {
        struct box b;

        combo_cap(i, &b);
        if (inside(x, y, b.x - 3, b.y - 3, b.w + 6, b.h + 6)) {
            uint32_t was = ed.s.key & 0xFFFFFF;

            ed.s.key = (ed.s.key & 0xFF000000) | key_sets[ed.combo_set].keys[i].usage;
            ed.s.run[0] = '\0';
            ed.bad = false;
            for (int j = 0; j < key_sets[ed.combo_set].n; j++) {
                if (key_sets[ed.combo_set].keys[j].usage == was || j == i) {
                    draw_combo_key(j);
                }
            }
            draw_combo_line();
            return;
        }
    }
}

static void run_tap(int x, int y) {
    if (y < 44 && x < 100) {
        ed.screen = ED_EDIT;
        ed.bad = false;
        draw_edit();
        return;
    }
    kb_tap(16, RUN_KB_Y, UI_W - 32, x, y, 16, 56, UI_W - 32);
}

/* A finger on the editor: taps act as it lifts, where it landed; a swipe up
 * leaves (Cancel); sideways on the icons turns their page. */
static void edit_touch(enum ui_touch phase, int16_t x, int16_t y) {
    if (phase == UI_DOWN) {
        pt.target = T_PAGE;
        return;
    }
    if (phase == UI_MOVE) {
        if (pt.target == T_DONE) {
            return;
        }
        if (pt.y0 - y >= DK_SWIPE && pt.y0 - y > abs(x - pt.x0)) {
            pt.target = T_DONE;
            if (ed.screen == ED_EDIT) {
                edit_close(false);
            } else {
                ed.screen = ED_EDIT; /* up from a sub-screen: back to the button */
                draw_edit();
            }
        } else if (ed.screen == ED_EDIT && ed.tab == TAB_ICON && abs(x - pt.x0) >= DK_SWIPE &&
                   inside(pt.x0, pt.y0, L->ed_body.x, L->ed_body.y, L->ed_body.w, L->ed_body.h)) {
            int next = ed.icon_page + (x < pt.x0 ? 1 : -1);

            pt.target = T_DONE;
            if (next >= 0 && next < icon_pages()) {
                ed.icon_page = next;
                draw_icon_tab(&L->ed_body);
            }
        }
        return;
    }
    if (pt.target == T_DONE || !still()) {
        return;
    }
    switch (ed.screen) {
    case ED_COMBO:
        combo_tap(pt.x0, pt.y0);
        break;
    case ED_RUN:
        run_tap(pt.x0, pt.y0);
        break;
    default:
        edit_screen_tap(pt.x0, pt.y0);
    }
}
