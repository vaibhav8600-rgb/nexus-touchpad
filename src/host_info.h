/*
 * What the dongle's computer is doing: the song playing and its cover, the
 * volume, the time, and which shortcut page fits the app in front. The NEXUS
 * companion on the computer tells the
 * dongle, and the dongle (Nexus, src/host/host_touchpad.c) passes it on as
 * presses of a behavior on this touchpad, "tp_host" (host_info.c): ZMK's own
 * message from a dongle to a peripheral, 8 bytes and a position each.
 *
 *     position 0x00 + n: the title's characters 8n to 8n + 7
 *     position 0x10 + n: the artist's
 *     position 0x21:     seconds into the song and its length (0: unknown),
 *                        16 bits each; the time of day in seconds, 17 bits
 *                        (all ones: unknown), and the volume in the top byte
 *                        (0-100, 255: unknown).
 *     position 0x22:     the cover's number (0: none) and the controls'
 *                        colour; the colour behind them, and bit 16 when the
 *                        dongle has the cover to give. Colours are RGB565.
 *     position 0x20:     what came before is whole. First byte: bit 0 a
 *                        companion is talking, bit 1 playing (0: paused).
 *                        Second byte: the page, from 1, or 0 for none.
 *
 * The cover comes when the touchpad asks for it (HOST_ASK), as releases of
 * the behavior: position is the block, 0 to 255, its 8 bytes 4 x 4 pixels of
 * BC1, 64 x 64 in all. What gets lost is asked for again.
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

#define HOST_CLOCK_NONE 0x1FFFF
#define HOST_VOLUME_NONE 255

struct host_info {
    char title[HOST_TEXT];
    char artist[HOST_TEXT];
    bool link, playing;
    uint8_t page; /* from 1; 0: none */
    uint8_t volume;
    uint16_t pos, len; /* seconds */
    uint32_t clock;
    uint32_t at; /* k_uptime_get_32() when pos and clock were right */
    uint16_t cover, accent, hue;
    bool ready;
};

#define HOST_NOTHING ((struct host_info){.volume = HOST_VOLUME_NONE, .clock = HOST_CLOCK_NONE})

#define COVER_PX 64
#define COVER_BLOCKS (COVER_PX * COVER_PX / 16)

struct host_cover {
    uint16_t id; /* whose blocks these are; 0: nobody's */
    uint32_t got[COVER_BLOCKS / 32];
    uint8_t bc1[COVER_BLOCKS][8];
};

/* The first block missing, or COVER_BLOCKS: the cover is whole. */
static inline int host_cover_missing(const struct host_cover *c) {
    for (int n = 0; n < COVER_BLOCKS; n++) {
        if (!(c->got[n / 32] >> (n % 32) & 1)) {
            return n;
        }
    }
    return COVER_BLOCKS;
}

/* One block in. True when it was the last one missing. */
static inline bool host_cover_take(struct host_cover *c, uint32_t n, uint32_t p1, uint32_t p2) {
    if (!c->id || n >= COVER_BLOCKS || (c->got[n / 32] >> (n % 32) & 1)) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        c->bc1[n][i] = p1 >> (8 * i);
        c->bc1[n][4 + i] = p2 >> (8 * i);
    }
    c->got[n / 32] |= 1u << (n % 32);
    return host_cover_missing(c) == COVER_BLOCKS;
}

/* Row y of the cover, 8 bits a channel. */
static inline void host_cover_row(const struct host_cover *c, int y, uint8_t out[COVER_PX][3]) {
    for (int b = 0; b < COVER_PX / 4; b++) {
        const uint8_t *q = c->bc1[y / 4 * (COVER_PX / 4) + b];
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
    }
    if (position < 0x20 && n < HOST_TEXT / 8) {
        char *to = (position & 0x10 ? in->artist : in->title) + n * 8;

        for (int i = 0; i < 4; i++) {
            to[i] = p1 >> (8 * i);
            to[4 + i] = p2 >> (8 * i);
        }
        in->title[HOST_TEXT - 1] = in->artist[HOST_TEXT - 1] = '\0';
    }
    return false;
}

#ifdef CONFIG_NEXUS_BEHAVIOR_HOST_INFO
/* The last whole message. ui_host_changed() (ui.h) says there is a new one. */
struct host_info host_info_get(void);
/* The dongle is gone, and what it said with it. */
void host_info_forget(void);
/* The song's cover, or NULL until it is whole. */
const struct host_cover *host_info_cover(void);
/* The touchpad has just asked for this: so until the computer says. */
void host_info_play(bool playing);
void host_info_volume(uint8_t volume);
#else
static inline struct host_info host_info_get(void) {
    return HOST_NOTHING;
}
static inline void host_info_forget(void) {}
static inline const struct host_cover *host_info_cover(void) {
    return NULL;
}
static inline void host_info_play(bool playing) {
    (void)playing;
}
static inline void host_info_volume(uint8_t volume) {
    (void)volume;
}
#endif
