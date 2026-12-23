/*
 * What the dongle's computer is doing: the song playing and its cover, the
 * volume, the time and date, its load, the weather, and which shortcut page
 * fits the app in front. The NEXUS companion on the computer tells the
 * dongle, and the dongle (Nexus, src/host/host_touchpad.c) passes it on as
 * presses of a behavior on this touchpad, "tp_host" (host_info.c): ZMK's own
 * message from a dongle to a peripheral, 8 bytes and a position each.
 *
 *     position 0x00 + n: the title's characters 8n to 8n + 7
 *     position 0x10 + n: the artist's
 *     position 0x30 + n: the album's
 *     position 0x40 + n: those of the weather's place, 16 at most
 *     position 0x50 + n: those of the computer's name, 16 at most
 *     position 0x21:     seconds into the song and its length (0: unknown),
 *                        16 bits each; the time of day in seconds, 17 bits
 *                        (all ones: unknown), and the volume in the top byte
 *                        (0-100, 255: unknown).
 *     position 0x22:     the cover's number (0: none) and the controls'
 *                        colour; the colour behind them, and bit 16 when the
 *                        dongle has the small cover to give, bit 17 the large
 *                        one. Colours are RGB565.
 *     position 0x23:     the processor's load and the memory used, 0-100, a
 *                        byte each (255: unknown), and the memory free in
 *                        tenths of a GB (0: unknown); the date in days since
 *                        1970 (0: unknown), 24 bits, and where the dongle's
 *                        keys go: 1 USB, 2 + n Bluetooth profile n, 0 nowhere.
 *     position 0x24:     the temperature, the day's high and its low in
 *                        degrees C, a signed byte each (-128: no weather), and
 *                        the sky (enum host_sky, + SKY_NIGHT).
 *     position 0x25:     minutes since the computer started (0: unknown); its
 *                        network's traffic in tenths of a KB/s, 24 bits (all
 *                        ones: unknown), and how full its disk is, 0-100
 *                        (255: unknown).
 *     position 0x26:     how loud the song is right now, 0-255: low, middle
 *                        and high, in the first three bytes. Not a part of
 *                        the whole: by itself, some twenty times a second
 *                        after HOST_WAVE.
 *     position 0x20:     what came before is whole. First byte: bit 0 a
 *                        companion is talking, bit 1 playing (0: paused).
 *                        Second byte: the page, from 1, or 0 for none. Third:
 *                        the song's modes (HOST_SHUFFLE and on). Then the
 *                        memory there is, in tenths of a GB (0: unknown).
 *
 * The cover comes when the touchpad asks for it (HOST_ASK), as releases: a
 * block each, 8 bytes, 4 x 4 pixels of BC1. First 64 x 64 pixels, to have
 * something to show, then 128 x 128. A position goes up to 255, so blocks 256
 * and on come to behaviors of their own, tp_c1 to tp_c4, 256 each. What gets
 * lost is asked for again.
 *
 * With the input going straight to a computer, by USB or Bluetooth, that
 * computer's companion is listened to instead, in lines: host_lines.h.
 *
 * No Zephyr here: tests/host_info_test.c runs it on a computer.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define HOST_TEXT 40 /* NEXUS_HOST_TEXT, the NUL included */

/* The ask, to the dongle: an input event of type INPUT_EV_MSC and this code,
 * its value the cover's number << 16 | the first block missing. */
#define HOST_ASK 0x4e58
/* And this code: 1, send how loud the song is, 0, stop. */
#define HOST_WAVE 0x4e59

#define HOST_CLOCK_NONE 0x1FFFF
#define HOST_VOLUME_NONE 255
#define HOST_LOAD_NONE 255
#define HOST_TEMP_NONE (-128)
#define HOST_PLACE 16 /* the NUL included */

enum host_sky {
    SKY_NONE,
    SKY_CLEAR,
    SKY_PARTLY,
    SKY_CLOUD,
    SKY_FOG,
    SKY_RAIN,
    SKY_SNOW,
    SKY_STORM
};
#define SKY_NIGHT 8

/* host_info.modes: what the player lets be changed, and how it is. */
#define HOST_SHUFFLE 1
#define HOST_SHUFFLE_ON 2
#define HOST_REPEAT 4
#define HOST_REPEAT_AT 3 /* two bits: off, everything, one song */
#define HOST_REPEAT_ONE 2

struct host_info {
    char title[HOST_TEXT];
    char artist[HOST_TEXT];
    char album[HOST_TEXT];
    char place[HOST_PLACE];
    char name[HOST_PLACE];
    bool link, playing;
    uint8_t page; /* from 1; 0: none */
    uint8_t volume;
    uint16_t pos, len; /* seconds */
    uint32_t clock;
    uint32_t at; /* k_uptime_get_32() when pos and clock were right */
    uint16_t cover, accent, hue;
    bool ready, fine; /* the dongle has the small cover; the large one too */
    uint8_t cpu, mem;  /* percent */
    uint16_t mem_free, mem_all; /* tenths of a GB */
    uint32_t day;      /* since 1970, when clock was right */
    uint8_t out;
    int8_t temp, high, low;
    uint8_t sky;
    uint32_t up;  /* minutes the computer has been on */
    uint32_t net; /* tenths of a KB/s */
    uint8_t disk; /* percent full */
    uint8_t modes; /* the song's: HOST_SHUFFLE and on */
};

#define HOST_NET_NONE 0xFFFFFF

#define HOST_NOTHING                                                                           \
    {                                                                                          \
        .volume = HOST_VOLUME_NONE, .clock = HOST_CLOCK_NONE, .cpu = HOST_LOAD_NONE,           \
        .mem = HOST_LOAD_NONE, .temp = HOST_TEMP_NONE, .net = HOST_NET_NONE,                   \
        .disk = HOST_LOAD_NONE                                                                 \
    }

/* The time of day in seconds at uptime `now`, or HOST_CLOCK_NONE; and the
 * day (0: unknown), which may have turned since the computer said. */
static inline uint32_t host_clock(const struct host_info *h, uint32_t now, uint32_t *day) {
    if (h->clock >= 86400) {
        *day = 0;
        return HOST_CLOCK_NONE;
    }
    uint32_t s = h->clock + (now - h->at) / 1000;

    *day = h->day ? h->day + s / 86400 : 0;
    return s % 86400;
}

/* The song's place and the time brought on to uptime now, which at is then. */
static inline void host_settle(struct host_info *h, uint32_t now) {
    uint32_t s = (now - h->at) / 1000, left = h->len > h->pos ? h->len - h->pos : 0;

    if (h->playing) {
        h->pos += s < left ? s : left;
    }
    h->clock = host_clock(h, now, &h->day);
    h->at = now;
}

/* Nobody is talking any more: all but the time goes. */
static inline void host_forget(struct host_info *h) {
    struct host_info gone = HOST_NOTHING;

    gone.clock = h->clock;
    gone.day = h->day;
    gone.at = h->at;
    *h = gone;
}

/* The time and the weather alone, from another. */
static inline void host_ambient(struct host_info *h, const struct host_info *from) {
    if (from->clock != HOST_CLOCK_NONE) {
        h->clock = from->clock;
        h->day = from->day;
        h->at = from->at;
    }
    h->temp = from->temp;
    h->high = from->high;
    h->low = from->low;
    h->sky = from->sky;
    memcpy(h->place, from->place, sizeof(h->place));
}

struct host_date {
    int year;
    uint8_t month, mday, wday; /* from 0 (January, Sunday), but the 1st is 1 */
};

/* Days since 1970 as a date (Howard Hinnant's civil_from_days). */
static inline struct host_date host_date(uint32_t day) {
    uint32_t z = day + 719468, era = z / 146097, doe = z % 146097;
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), m = (5 * doy + 2) / 153;

    return (struct host_date){.year = yoe + era * 400 + (m >= 10),
                              .month = (m + 2) % 12,
                              .mday = doy - (153 * m + 2) / 5 + 1,
                              .wday = (day + 4) % 7};
}

#define COVER_SMALL_PX 64
#define COVER_PX 128
#define COVER_SMALL (COVER_SMALL_PX * COVER_SMALL_PX / 16)
#define COVER_BLOCKS (COVER_SMALL + COVER_PX * COVER_PX / 16)

struct host_cover {
    uint16_t id; /* whose blocks these are; 0: nobody's */
    uint32_t got[COVER_BLOCKS / 32];
    uint8_t bc1[COVER_BLOCKS][8];
};

/* The first block missing, or COVER_BLOCKS: the cover is whole. */
static inline int host_cover_missing(const struct host_cover *c) {
    for (int i = 0; i < COVER_BLOCKS / 32; i++) {
        if (~c->got[i]) {
            return i * 32 + __builtin_ctz(~c->got[i]);
        }
    }
    return COVER_BLOCKS;
}

/* The larger of its pictures that is whole, as its side in px; 0: neither. */
static inline int host_cover_px(const struct host_cover *c) {
    int n = host_cover_missing(c);

    return n == COVER_BLOCKS ? COVER_PX : n >= COVER_SMALL ? COVER_SMALL_PX : 0;
}

/* One block in. True when it was the last one missing of either picture. */
static inline bool host_cover_take(struct host_cover *c, uint32_t n, uint32_t p1, uint32_t p2) {
    if (!c->id || n >= COVER_BLOCKS || (c->got[n / 32] >> (n % 32) & 1)) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        c->bc1[n][i] = p1 >> (8 * i);
        c->bc1[n][4 + i] = p2 >> (8 * i);
    }

    int had = host_cover_px(c);

    c->got[n / 32] |= 1u << (n % 32);
    return host_cover_px(c) != had;
}

/* Row y of the picture that is px wide, 8 bits a channel. */
static inline void host_cover_row(const struct host_cover *c, int px, int y, uint8_t (*out)[3]) {
    const uint8_t(*from)[8] = c->bc1 + (px == COVER_PX ? COVER_SMALL : 0);

    for (int b = 0; b < px / 4; b++) {
        const uint8_t *q = from[y / 4 * (px / 4) + b];
        uint8_t pal[4][3], pick = q[4 + y % 4];

        for (int e = 0; e < 2; e++) {
            uint32_t v = q[2 * e] | q[2 * e + 1] << 8;

            pal[e][0] = (v >> 11) * 255 / 31;
            pal[e][1] = (v >> 5 & 63) * 255 / 63;
            pal[e][2] = (v & 31) * 255 / 31;
        }
        for (int k = 0; k < 3; k++) {
            pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
            pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
        }
        for (int i = 0; i < 4; i++) {
            memcpy(out[b * 4 + i], pal[pick >> (2 * i) & 3], 3);
        }
    }
}

/* One message into in. True when it was the last: in is whole. */
static inline bool host_info_take(struct host_info *in, uint32_t position, uint32_t p1,
                                  uint32_t p2) {
    uint32_t n = position & 0x0F;

    if (position == 0x20) {
        in->link = p1 & 1;
        in->playing = p1 & 2;
        in->page = p1 >> 8;
        in->modes = p1 >> 16;
        in->mem_all = p2;
        return true;
    }
    if (position == 0x21) {
        in->pos = p1;
        in->len = p1 >> 16;
        in->clock = p2 & 0x1FFFF;
        in->volume = p2 >> 24;
    }
    if (position == 0x22) {
        in->cover = p1;
        in->accent = p1 >> 16;
        in->hue = p2;
        in->ready = p2 >> 16 & 1;
        in->fine = p2 >> 17 & 1;
    }
    if (position == 0x23) {
        in->cpu = p1;
        in->mem = p1 >> 8;
        in->mem_free = p1 >> 16;
        in->day = p2 & 0xFFFFFF;
        in->out = p2 >> 24;
    }
    if (position == 0x24) {
        in->temp = p1;
        in->high = p1 >> 8;
        in->low = p1 >> 16;
        in->sky = p1 >> 24;
    }
    if (position == 0x25) {
        in->up = p1;
        in->net = p2 & 0xFFFFFF;
        in->disk = p2 >> 24;
    }

    char *to = NULL;
    size_t size = HOST_TEXT;

    switch (position & ~0x0Fu) {
    case 0x00:
        to = in->title;
        break;
    case 0x10:
        to = in->artist;
        break;
    case 0x30:
        to = in->album;
        break;
    case 0x40:
        to = in->place;
        size = HOST_PLACE;
        break;
    case 0x50:
        to = in->name;
        size = HOST_PLACE;
        break;
    }
    if (to && n < size / 8) {
        for (int i = 0; i < 4; i++) {
            to[n * 8 + i] = p1 >> (8 * i);
            to[n * 8 + 4 + i] = p2 >> (8 * i);
        }
        to[size - 1] = '\0';
    }
    return false;
}

#ifdef CONFIG_NEXUS_BEHAVIOR_HOST_INFO
/* The last whole message. ui_host_changed() (ui.h) says there is a new one. */
struct host_info host_info_get(void);
/* The dongle is gone, and what it said with it: all but the time. */
void host_info_forget(void);
/* The input goes elsewhere now (usb_direct.c): so does who is listened to. */
void host_info_switch(void);
/* Text from the companion of the computer at `from` (an enum nexus_out),
 * wherever it is cut: host_lines.h. Dropped unless the input goes there. */
void host_info_direct(int from, const char *text, size_t len);
/* The song's cover, or NULL until one of its pictures is whole. */
const struct host_cover *host_info_cover(void);
/* The touchpad has just asked for this: so until the computer says. */
void host_info_play(bool playing);
void host_info_volume(uint8_t volume);
/* How loud the song is, as message 0x26 has it, or 0: nobody says. Wanted
 * only while it is drawn. */
uint32_t host_info_wave(void);
void host_info_wave_on(bool on);
#else
static inline struct host_info host_info_get(void) {
    return (struct host_info)HOST_NOTHING;
}
static inline void host_info_forget(void) {}
static inline void host_info_switch(void) {}
static inline void host_info_direct(int from, const char *text, size_t len) {
    (void)from;
    (void)text;
    (void)len;
}
static inline const struct host_cover *host_info_cover(void) {
    return NULL;
}
static inline void host_info_play(bool playing) {
    (void)playing;
}
static inline void host_info_volume(uint8_t volume) {
    (void)volume;
}
static inline uint32_t host_info_wave(void) {
    return 0;
}
static inline void host_info_wave_on(bool on) {
    (void)on;
}
#endif
