/*
 * The shortcut pad's buttons as text, for the web editor (deck.c carries the
 * lines over USB), and the checks a button has to pass before it is kept.
 * No Zephyr here: tests/deck_test.c runs it on the build machine.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "deck.h"

_Static_assert(ICON_COUNT <= DECK_USER_ICON, "built-in icons run into the user's");

#define HID_PAGE_KEYBOARD 0x07
#define HID_PAGE_CONSUMER 0x0C

static void copy(char *to, const char *from, size_t size) {
    strncpy(to, from ? from : "", size - 1);
    to[size - 1] = '\0';
}

void deck_from_default(struct deck_page *pg, const struct deck_default *d) {
    memset(pg, 0, sizeof(*pg));
    copy(pg->name, d->name, sizeof(pg->name));
    pg->n = d->n;
    memcpy(pg->keys, d->keys, d->n * sizeof(pg->keys[0]));
}

static bool printable(const char *s, size_t size) {
    size_t len = strnlen(s, size);

    if (len == size) {
        return false; /* no NUL */
    }
    for (size_t i = 0; i < len; i++) {
        if (s[i] < 0x20 || s[i] > 0x7E) {
            return false;
        }
    }
    return true;
}

static const char *key_check(const struct shortcut *s) {
    uint32_t page = (s->key >> 16) & 0xFF, id = s->key & 0xFFFF;

    if (!s->label[0] || !printable(s->label, sizeof(s->label))) {
        return "label";
    }
    if (!DECK_ICON_OK(s->icon)) {
        return "icon";
    }
    if (s->icon_size >= DECK_ICON_SIZES) {
        return "icon size";
    }
    if (strnlen(s->run, sizeof(s->run)) == sizeof(s->run)) {
        return "run name too long";
    }
    if (s->run[0]) {
        return strspn(s->run, DECK_RUN_CHARS) == strlen(s->run) ? NULL : "run name";
    }
    if (!id || (page != HID_PAGE_KEYBOARD && page != HID_PAGE_CONSUMER)) {
        return "key";
    }
    return NULL;
}

const char *deck_page_check(const struct deck_page *pg) {
    if (pg->n > DECK_KEYS) {
        return "too many buttons";
    }
    if (!pg->name[0] || !printable(pg->name, sizeof(pg->name))) {
        return "page name";
    }
    for (int i = 0; i < pg->n; i++) {
        const char *why = key_check(&pg->keys[i]);

        if (why) {
            return why;
        }
    }
    return NULL;
}

/* The next space-separated number in *at (base 10 or 16), moved past. */
static bool number(char **at, int base, unsigned long max, unsigned long *v) {
    char *end;

    while (**at == ' ') {
        (*at)++;
    }
    if (!**at || **at == '-') {
        return false;
    }
    *v = strtoul(*at, &end, base);
    if (end == *at || (*end != ' ' && *end) || *v > max) {
        return false;
    }
    *at = end;
    return true;
}

/* The rest of the line after one space, if it fits size with its NUL. */
static bool rest(char **at, char *to, size_t size, char stop) {
    char *end;
    size_t len;

    if (**at != ' ') {
        return false;
    }
    (*at)++;
    end = stop ? strchr(*at, stop) : NULL;
    len = end ? (size_t)(end - *at) : strlen(*at);
    if (len >= size) {
        return false;
    }
    memcpy(to, *at, len);
    to[len] = '\0';
    *at += len;
    return true;
}

const char *deck_parse(char *line, struct deck_page *pages) {
    unsigned long p, i, icon, size, color, title, key;
    char *at = line + 1;

    line[strcspn(line, "\r\n")] = '\0';
    if (line[0] == 'P') {
        struct deck_page *pg;

        if (!number(&at, 10, DECK_PAGES - 1, &p) || !number(&at, 10, DECK_KEYS, &i)) {
            return "bad page line";
        }
        pg = &pages[p];
        if (!rest(&at, pg->name, sizeof(pg->name), 0)) {
            return "page name";
        }
        pg->n = i;
        return NULL;
    }
    if (line[0] == 'K') {
        struct shortcut s = {0};

        if (!number(&at, 10, DECK_PAGES - 1, &p) || !number(&at, 10, DECK_KEYS - 1, &i) ||
            !number(&at, 10, 0xFF, &icon) || !number(&at, 10, DECK_ICON_SIZES - 1, &size) ||
            !number(&at, 16, 0xFFFF, &color) || !number(&at, 16, 0xFFFF, &title) ||
            !number(&at, 16, 0xFFFFFFFF, &key)) {
            return "bad key line";
        }
        s.icon = icon;
        s.icon_size = size;
        s.color = color;
        s.label_color = title;
        s.key = key;
        if (!rest(&at, s.label, sizeof(s.label), '\t')) {
            return "label";
        }
        if (*at == '\t' && strlen(at + 1) >= sizeof(s.run)) {
            return "run name too long";
        }
        if (*at == '\t') {
            copy(s.run, at + 1, sizeof(s.run));
        }
        if (s.run[0]) {
            s.key = 0;
        }
        const char *why = key_check(&s);

        if (why) {
            return why;
        }
        pages[p].keys[i] = s;
        return NULL;
    }
    return "unknown line";
}

const char *deck_parse_icon_row(char *line, int *slot, int *row, uint8_t *bits) {
    unsigned long s, r;
    char *at = line + 1;

    line[strcspn(line, "\r\n")] = '\0';
    if (line[0] != 'U' || !number(&at, 10, DECK_USER_ICONS - 1, &s) ||
        !number(&at, 10, ICON_SIZE - 1, &r) || *at != ' ') {
        return "bad icon line";
    }
    at++;
    if (strlen(at) != ICON_SIZE || strspn(at, "0123456789abcdefABCDEF") != ICON_SIZE) {
        return "icon row: 40 hex digits";
    }
    for (int i = 0; i < ICON_SIZE / 2; i++) {
        char pair[3] = {at[2 * i], at[2 * i + 1], '\0'};

        bits[i] = strtoul(pair, NULL, 16);
    }
    *slot = s;
    *row = r;
    return NULL;
}

const char *deck_parse_icon_rgb(char *line, int *slot, int *row, int *half, uint16_t *px) {
    unsigned long s, r, h;
    char *at = line + 1;

    line[strcspn(line, "\r\n")] = '\0';
    if (line[0] != 'C' || !number(&at, 10, DECK_USER_ICONS - 1, &s) ||
        !number(&at, 10, ICON_SIZE - 1, &r) || !number(&at, 10, 1, &h) || *at != ' ') {
        return "bad colour line";
    }
    at++;
    /* 4 hex digits for each of half a row's pixels (a constant: gcc's sign
     * check takes a const int for signed). */
    if (strlen(at) != 4 * (ICON_SIZE / 2) ||
        strspn(at, "0123456789abcdefABCDEF") != 4 * (ICON_SIZE / 2)) {
        return "colour row: 80 hex digits";
    }
    for (int i = 0; i < ICON_SIZE / 2; i++) {
        char quad[5] = {at[4 * i], at[4 * i + 1], at[4 * i + 2], at[4 * i + 3], '\0'};

        px[i] = strtoul(quad, NULL, 16);
    }
    *slot = s;
    *row = r;
    *half = h;
    return NULL;
}

int deck_format_key(char *buf, size_t size, int p, int i, const struct shortcut *s) {
    return snprintf(buf, size, "K %d %d %u %u %04x %04x %08lx %s\t%s", p, i, s->icon, s->icon_size,
                    s->color, s->label_color, (unsigned long)s->key, s->label, s->run);
}
