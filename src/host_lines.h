/*
 * What the computer says straight to the touchpad, without the dongle: the
 * companion's lines of text, as the dongle gets them (docs/host-link.md in
 * the NEXUS repo), a letter and what it says. They come over Bluetooth
 * (ble_direct.c) or USB (usb_direct.c) to host_info_direct().
 *
 * RTOS-free: tests/host_info_test.c runs it. Everything here may be torn,
 * cut or made up: a line that is not whole is not read.
 */
#pragma once

#include "host_info.h"

/* The longest is a part of the cover, 70. */
#define HOST_LINE 96

struct host_line {
    char s[HOST_LINE];
    uint8_t n;
    bool bad; /* too long, or its start was missed: nothing until the next */
};

/* One byte in. True when s is a whole line. A NUL is USB's padding. */
static inline bool host_line_byte(struct host_line *l, char c) {
    if (c == '\n') {
        bool whole = !l->bad && l->n;

        l->s[l->n] = '\0';
        l->n = 0;
        l->bad = false;
        return whole;
    }
    if (c == '\r' || c == '\0') {
        return false;
    }
    if (l->n == HOST_LINE - 1) {
        l->bad = true;
    } else {
        l->s[l->n++] = c;
    }
    return false;
}

/* Decimal up to max, moving *s past it and one space. */
static inline bool host_num(const char **s, uint32_t max, uint32_t *to) {
    const char *p = *s;
    uint32_t v = 0;

    for (; *p >= '0' && *p <= '9' && v <= max; p++) {
        v = v * 10 + (uint32_t)(*p - '0');
    }
    if (p == *s || v > max || (*p != ' ' && *p)) {
        return false;
    }
    *s = *p ? p + 1 : p;
    *to = v;
    return true;
}

/* A number alone, or none. */
static inline uint32_t host_alone(const char *s, uint32_t max, uint32_t none) {
    uint32_t v;

    return host_num(&s, max, &v) && !*s ? v : none;
}

/* n capital hex digits, or -1. */
static inline int32_t host_hex(const char *s, int n) {
    int32_t v = 0;

    for (; n > 0; n--, s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;

        if (d < 0) {
            return -1;
        }
        v = v << 4 | d;
    }
    return v;
}

/* Printable ASCII, cut to size. True if it is another text. */
static inline bool host_text(char *to, size_t size, const char *s) {
    char now[HOST_TEXT] = {0};

    for (size_t n = 0; *s && n < size - 1; s++) {
        if (*s >= ' ' && *s <= '~') {
            now[n++] = *s;
        }
    }
    if (!memcmp(to, now, size)) {
        return false;
    }
    memcpy(to, now, size);
    return true;
}

/* "<now> <high> <low> <sky> <place>", degrees C, or nothing: no weather. */
static inline bool host_weather(struct host_info *h, const char *s) {
    int8_t t[3] = {HOST_TEMP_NONE, 0, 0};
    uint32_t v = 0;

    for (int i = 0; *s && i < 3; i++) {
        bool below = *s == '-';

        s += below;
        if (!host_num(&s, 99, &v)) {
            return false;
        }
        t[i] = (int8_t)(below ? -(int)v : (int)v);
        v = 16; /* past any sky: the line must go on */
    }
    if (v && (!host_num(&s, 15, &v) || !v)) {
        return false;
    }
    bool news = host_text(h->place, HOST_PLACE, s) || h->temp != t[0] || h->high != t[1] ||
                h->low != t[2] || h->sky != v;

    h->temp = t[0];
    h->high = t[1];
    h->low = t[2];
    h->sky = (uint8_t)v;
    return news;
}

/*
 * A part of the cover, a J line's value: "<part, 2 hex><48 bytes, base64>
 * <the sum of those characters, 2 hex>", six blocks. True when one of the
 * pictures is whole now.
 */
static inline bool host_line_cover(struct host_cover *c, const char *s) {
    enum { TEXT = 64 };
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint8_t raw[TEXT / 4 * 3], sum = 0;
    int32_t part = host_hex(s, 2);
    bool news = false;

    if (part < 0 || strlen(s) != TEXT + 4) {
        return false;
    }
    for (int i = 0; i < TEXT + 2; i++) {
        sum += (uint8_t)s[i];
    }
    if (host_hex(s + TEXT + 2, 2) != sum) {
        return false;
    }
    for (int i = 0; i < TEXT / 4; i++) {
        uint32_t v = 0;

        for (int k = 0; k < 4; k++) {
            const char *at = strchr(b64, s[2 + i * 4 + k]);

            if (!at) {
                return false;
            }
            v = v << 6 | (uint32_t)(at - b64);
        }
        raw[i * 3] = v >> 16;
        raw[i * 3 + 1] = v >> 8;
        raw[i * 3 + 2] = v;
    }
    for (int i = 0; i < 6; i++) {
        uint32_t p[2] = {0, 0};

        for (int k = 0; k < 8; k++) {
            p[k / 4] |= (uint32_t)raw[i * 8 + k] << (8 * (k % 4));
        }
        news |= host_cover_take(c, (uint32_t)part * 6 + i, p[0], p[1]);
    }
    return news;
}

/* "Z <low, middle, high, 2 hex digits each>" as message 0x26 has them, or -1. */
static inline int32_t host_line_wave(const char *s) {
    int32_t v = strlen(s) == 8 && s[1] == ' ' ? host_hex(s + 2, 6) : -1;

    return v < 0 ? v : v >> 16 | (v & 0xFF00) | (v & 0xFF) << 16;
}

enum host_heard {
    HEARD_NOTHING, /* no line of ours */
    HEARD,
    HEARD_NEWS, /* something to draw */
};

/* Any line but J into h, at uptime now. */
static inline enum host_heard host_line(struct host_info *h, struct host_cover *c,
                                        const char *line, uint32_t now) {
    const char *s = line[0] && line[1] == ' ' ? line + 2 : line + (line[0] != '\0');
    bool news = !h->link;
    uint32_t v, len, vol;
    int32_t id, accent, hue;

    switch (line[0]) {
    case 'T': /* the time of day, seconds */
        v = host_alone(s, 86399, HOST_CLOCK_NONE);
        if (v != HOST_CLOCK_NONE) {
            host_settle(h, now);
            news |= h->clock == HOST_CLOCK_NONE;
            h->clock = v;
        }
        break;
    case 'D': /* days since 1970: right after T */
        v = host_alone(s, 200000, 0);
        if (v) {
            host_settle(h, now);
            news |= h->day != v;
            h->day = v;
        }
        break;
    case 'C': /* once a second: drawn with U, every third */
        h->cpu = host_alone(s, 100, HOST_LOAD_NONE);
        break;
    case 'M':
        h->mem = host_alone(s, 100, HOST_LOAD_NONE);
        break;
    case 'G':
        h->mem_free = host_alone(s, UINT16_MAX, 0);
        break;
    case 'R': /* the memory there is, and the song's modes */
        if (host_num(&s, UINT16_MAX, &v) && host_num(&s, 31, &len) && !*s) {
            news |= h->mem_all != v || h->modes != len;
            h->mem_all = v;
            h->modes = len;
        }
        break;
    case 'U': /* minutes up, the disk, the network */
        if (!host_num(&s, 99999999, &h->up) || !host_num(&s, 255, &v) ||
            !host_num(&s, HOST_NET_NONE, &h->net) || *s) {
            h->up = 0;
            h->net = HOST_NET_NONE;
            v = HOST_LOAD_NONE;
        }
        h->disk = v > 100 ? HOST_LOAD_NONE : v;
        news = true;
        break;
    case 'N': /* the song: drawn at its last line, P */
        host_text(h->title, HOST_TEXT, s);
        break;
    case 'A':
        host_text(h->artist, HOST_TEXT, s);
        break;
    case 'Q':
        host_text(h->album, HOST_TEXT, s);
        break;
    case 'P':
        host_settle(h, now);
        h->playing = *s != '0';
        news = true;
        break;
    case 'O': /* where the song is, its length, the volume */
        if (host_num(&s, UINT16_MAX, &v) && host_num(&s, UINT16_MAX, &len) &&
            host_num(&s, 255, &vol) && !*s) {
            host_settle(h, now);
            h->pos = v;
            h->len = len;
            h->volume = vol > 100 ? HOST_VOLUME_NONE : vol;
            news = true;
        }
        break;
    case 'I': /* the cover's number and colours, hex */
        id = strlen(s) == 14 && s[4] == ' ' && s[9] == ' ' ? host_hex(s, 4) : -1;
        accent = id < 0 ? -1 : host_hex(s + 5, 4);
        hue = accent < 0 ? -1 : host_hex(s + 10, 4);
        if (hue < 0) {
            break;
        }
        if (c->id != id) {
            c->id = 0; /* the UI stops showing the old one by its number */
            memset(c->got, 0, sizeof(c->got));
        }
        news |= h->cover != id || h->accent != accent || h->hue != hue;
        h->cover = id;
        h->accent = accent;
        h->hue = hue;
        c->id = id;
        break;
    case 'Y':
        news |= host_weather(h, s);
        break;
    case 'H':
        news |= host_text(h->name, HOST_PLACE, s);
        break;
    case 'W': /* the shortcut page for the app in front */
        if (*s >= '0' && *s <= '9' && !s[1]) {
            news |= h->page != *s - '0';
            h->page = *s - '0';
        }
        break;
    case 'X': /* the companion says goodbye */
        host_forget(h);
        return HEARD_NEWS;
    default:
        return HEARD_NOTHING;
    }
    h->link = true;
    return news ? HEARD_NEWS : HEARD;
}
