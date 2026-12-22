/* src/host_info.h on a computer:
 *     cc -std=c11 -Wall -Wextra -Werror -Isrc tests/host_info_test.c -o t && ./t */
#include <stdio.h>
#include <stdlib.h>

#include "host_info.h"

#define CHECK(c)                                                                               \
    do {                                                                                       \
        if (!(c)) {                                                                            \
            printf("line %d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                           \
        }                                                                                      \
    } while (0)

/* As the dongle cuts a text up: 8 characters a message, to its NUL. */
static void send(struct host_info *in, uint32_t at, const char *s) {
    char b[HOST_TEXT] = {0};

    for (size_t i = 0; i < sizeof(b) - 1 && s[i]; i++) {
        b[i] = s[i];
    }
    for (uint32_t n = 0; n < HOST_TEXT / 8; n++) {
        uint32_t p[2] = {0, 0};

        for (int i = 0; i < 8; i++) {
            p[i / 4] |= (uint32_t)(uint8_t)b[n * 8 + i] << (8 * (i % 4));
        }
        CHECK(!host_info_take(in, at + n, p[0], p[1]));
        if (!b[n * 8 + 7]) {
            return;
        }
    }
}

int main(void) {
    struct host_info in = {.link = false};

    send(&in, 0x00, "So What");
    send(&in, 0x10, "Miles Davis");
    CHECK(host_info_take(&in, 0x20, 3 | 4 << 8, 0));
    CHECK(!strcmp(in.title, "So What") && !strcmp(in.artist, "Miles Davis"));
    CHECK(in.link && in.playing && in.page == 4);

    /* A shorter one leaves nothing of the longer; paused; no page. */
    send(&in, 0x00, "A title that is longer than the forty it may have");
    CHECK(strlen(in.title) == HOST_TEXT - 1);
    send(&in, 0x00, "Hi");
    send(&in, 0x10, "");
    CHECK(host_info_take(&in, 0x20, 1, 0));
    CHECK(!strcmp(in.title, "Hi") && !in.artist[0] && in.link && !in.playing && !in.page);

    /* Out of range: ignored, and always ended. */
    CHECK(!host_info_take(&in, 0x05, ~0u, ~0u) && !host_info_take(&in, 0x1F, ~0u, ~0u));
    CHECK(!host_info_take(&in, 0x21, ~0u, ~0u) && !host_info_take(&in, 0xFF, ~0u, ~0u));
    CHECK(!strcmp(in.title, "Hi") && !in.artist[0]);
    CHECK(!host_info_take(&in, 0x04, 0x41414141, 0x41414141) && !in.title[HOST_TEXT - 1]);

    /* The song's place, the time and the volume; its cover's number. */
    CHECK(!host_info_take(&in, 0x21, 84 | 232u << 16, 58805 | 55u << 24));
    CHECK(in.pos == 84 && in.len == 232 && in.clock == 58805 && in.volume == 55);
    CHECK(!host_info_take(&in, 0x21, ~0u, ~0u) && in.clock == HOST_CLOCK_NONE);
    CHECK(in.len == 65535 && in.volume == HOST_VOLUME_NONE);
    CHECK(!host_info_take(&in, 0x22, 0x12AB | 0xA37Fu << 16, 0x69D6 | 1 << 16));
    CHECK(in.cover == 0x12AB && in.accent == 0xA37F && in.hue == 0x69D6 && in.ready);

    /* The cover, every block but one, then that one: whole once. */
    static struct host_cover c;

    CHECK(!host_cover_take(&c, 0, 1, 2) && host_cover_missing(&c) == 0); /* nobody's */
    c.id = 1;
    for (uint32_t n = 0; n < COVER_BLOCKS; n++) {
        CHECK(n == 77 || !host_cover_take(&c, n, n, ~n));
    }
    CHECK(!host_cover_take(&c, 256, 0, 0) && !host_cover_take(&c, ~0u, 0, 0));
    CHECK(host_cover_missing(&c) == 77);
    CHECK(host_cover_take(&c, 77, 0xF800 | 0x001Fu << 16, 0xE4 | 0x1Bu << 8));
    CHECK(host_cover_missing(&c) == COVER_BLOCKS && !host_cover_take(&c, 77, 0, 0));

    /* Block 77 is red to blue, left to right in its first row and right to
     * left in its second: row 77 / 16 * 4, columns 77 % 16 * 4 on. */
    uint8_t row[COVER_PX][3];
    static const uint8_t want[4][3] = {{255, 0, 0}, {0, 0, 255}, {170, 0, 85}, {85, 0, 170}};

    host_cover_row(&c, 16, row);
    CHECK(!memcmp(row[52], want, sizeof(want)));
    host_cover_row(&c, 17, row);
    for (int i = 0; i < 4; i++) {
        CHECK(!memcmp(row[52 + i], want[3 - i], 3));
    }

    puts("host_info: all passed");
    return 0;
}
