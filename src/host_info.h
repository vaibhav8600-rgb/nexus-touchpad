/*
 * What the dongle's computer is doing: the song playing, and which shortcut
 * page fits the app in front. The NEXUS companion on the computer tells the
 * dongle, and the dongle (Nexus, src/host/host_touchpad.c) passes it on as
 * presses of a behavior on this touchpad, "tp_host" (host_info.c): ZMK's own
 * message from a dongle to a peripheral, 8 bytes and a position each.
 *
 *     position 0x00 + n: the title's characters 8n to 8n + 7
 *     position 0x10 + n: the artist's
 *     position 0x20:     what came before is whole. First byte: bit 0 a
 *                        companion is talking, bit 1 playing (0: paused).
 *                        Second byte: the page, from 1, or 0 for none.
 *
 * No Zephyr here: tests/host_info_test.c runs it on a computer.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define HOST_TEXT 40 /* NEXUS_HOST_TEXT, the NUL included */

struct host_info {
    char title[HOST_TEXT];
    char artist[HOST_TEXT];
    bool link, playing;
    uint8_t page; /* from 1; 0: none */
};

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
#else
static inline struct host_info host_info_get(void) {
    return (struct host_info){.link = false};
}
static inline void host_info_forget(void) {}
#endif
