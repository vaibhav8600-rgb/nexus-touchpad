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
    struct host_info in = HOST_NOTHING;
    uint32_t day;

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

    /* The album, the load, the date, the weather and where. */
    send(&in, 0x30, "Kind of Blue");
    send(&in, 0x40, "A town of some");
    CHECK(!strcmp(in.album, "Kind of Blue") && !strcmp(in.place, "A town of some"));
    CHECK(!host_info_take(&in, 0x41, ~0u, ~0u) && strlen(in.place) == HOST_PLACE - 1);
    CHECK(!host_info_take(&in, 0x42, 0x42424242, 0) && !host_info_take(&in, 0x35, 1, 1));
    CHECK(!strcmp(in.album, "Kind of Blue") && in.cover == 0x12AB);
    CHECK(!host_info_take(&in, 0x23, 37 | 255 << 8 | 66 << 16, 20709 | 3u << 24));
    CHECK(in.cpu == 37 && in.mem == HOST_LOAD_NONE && in.mem_free == 66);
    CHECK(in.day == 20709 && in.out == 3);
    CHECK(!host_info_take(&in, 0x24, 0xFB | 9 << 8 | 0xF4 << 16 | (uint32_t)10 << 24, 0));
    CHECK(in.temp == -5 && in.high == 9 && in.low == -12 && in.sky == (SKY_NIGHT | SKY_PARTLY));

    /* The time goes on by itself, and takes the date with it. */
    in.clock = 86390;
    in.at = ~0u - 4999; /* the uptime wraps on the way */
    CHECK(host_clock(&in, 4000, &day) == 86399 && day == 20709);
    CHECK(host_clock(&in, 5000, &day) == 0 && day == 20710);
    in.day = 0;
    CHECK(host_clock(&in, 5000, &day) == 0 && day == 0);
    in.clock = HOST_CLOCK_NONE;
    CHECK(host_clock(&in, 5000, &day) == HOST_CLOCK_NONE);

    /* 13 September 2026 was a Sunday; and round the ends of February. */
    struct host_date d = host_date(20709);

    CHECK(d.year == 2026 && d.month == 8 && d.mday == 13 && d.wday == 0);
    d = host_date(19782);
    CHECK(d.year == 2024 && d.month == 1 && d.mday == 29 && d.wday == 4);
    d = host_date(20453);
    CHECK(d.year == 2025 && d.month == 11 && d.mday == 31 && d.wday == 3);
    d = host_date(20454);
    CHECK(d.year == 2026 && d.month == 0 && d.mday == 1 && d.wday == 4);

    /* The computer's name, and how it is. */
    CHECK(!host_info_take(&in, 0x50, 0x544B5344, 0x312D504F) && !strcmp(in.name, "DSKTOP-1"));
    CHECK(!host_info_take(&in, 0x25, 744, 2 | 48u << 24));
    CHECK(in.up == 744 && in.net == 2 && in.disk == 48);
    host_info_take(&in, 0x25, 0, 0xFFFFFFFF);
    CHECK(!in.up && in.net == HOST_NET_NONE && in.disk == HOST_LOAD_NONE);

    /* The cover, every block but one of the small picture, then that one:
     * both pictures are whole at once. Then the usual way, one by one. */
    static struct host_cover c;

    CHECK(!host_cover_take(&c, 0, 1, 2) && host_cover_missing(&c) == 0); /* nobody's */
    c.id = 1;
    for (uint32_t n = 0; n < COVER_BLOCKS; n++) {
        CHECK(n == 77 || !host_cover_take(&c, n, n, ~n));
    }
    CHECK(!host_cover_take(&c, COVER_BLOCKS, 0, 0) && !host_cover_take(&c, ~0u, 0, 0));
    CHECK(host_cover_missing(&c) == 77 && !host_cover_px(&c));
    CHECK(host_cover_take(&c, 77, 0xF800 | 0x001Fu << 16, 0xE4 | 0x1Bu << 8));
    CHECK(host_cover_missing(&c) == COVER_BLOCKS && !host_cover_take(&c, 77, 0, 0));
    CHECK(host_cover_px(&c) == COVER_PX);

    /* Block 77 is red to blue, left to right in its first row and right to
     * left in its second: row 77 / 16 * 4, columns 77 % 16 * 4 on. */
    uint8_t row[COVER_PX][3];
    static const uint8_t want[4][3] = {{255, 0, 0}, {0, 0, 255}, {170, 0, 85}, {85, 0, 170}};

    host_cover_row(&c, COVER_SMALL_PX, 16, row);
    CHECK(!memcmp(row[52], want, sizeof(want)));
    host_cover_row(&c, COVER_SMALL_PX, 17, row);
    for (int i = 0; i < 4; i++) {
        CHECK(!memcmp(row[52 + i], want[3 - i], 3));
    }

    memset(&c, 0, sizeof(c));
    c.id = 1;
    for (uint32_t n = 0; n < COVER_BLOCKS; n++) {
        CHECK(host_cover_missing(&c) == (int)n);
        CHECK(host_cover_px(&c) == (n < COVER_SMALL ? 0 : COVER_SMALL_PX));
        CHECK(host_cover_take(&c, n, 0xF800 | 0x001Fu << 16, n == 300 ? 0xE4 : 0) ==
              (n == COVER_SMALL - 1 || n == COVER_BLOCKS - 1));
    }
    /* Block 300 is the large picture's 44th: row 4, columns 48 on. */
    host_cover_row(&c, COVER_PX, 4, row);
    CHECK(!memcmp(row[48], want, sizeof(want)) && !memcmp(row[47], want[0], 3));
    host_cover_row(&c, COVER_PX, 5, row);
    CHECK(!memcmp(row[49], want[0], 3));

    puts("host_info: all passed");
    return 0;
}
