/*
 * The shortcut editor's text form (src/deck_text.c): lines in, buttons out,
 * and the round trip. CI runs it:
 *
 *     gcc -Wall -Wextra -Werror -Isrc -o deck_test tests/deck_test.c src/deck_text.c
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "deck.h"

static struct deck_page pages[DECK_PAGES];

static const char *parse(const char *text) {
    char line[128];

    snprintf(line, sizeof(line), "%s", text);
    return deck_parse(line, pages);
}

int main(void) {
    struct shortcut *k = &pages[1].keys[2];
    char out[128];

    /* A key with modifiers, and the round trip through deck_format_key. */
    assert(!parse("K 1 2 3 0 0a5f 0000 01070006 Copy it\t\r\n"));
    assert(!strcmp(k->label, "Copy it") && k->icon == 3 && k->color == 0x0a5f);
    assert(k->key == 0x01070006 && !k->run[0]);
    deck_format_key(out, sizeof(out), 1, 2, k);
    assert(!strcmp(out, "K 1 2 3 0 0a5f 0000 01070006 Copy it\t"));
    assert(!parse(out) && k->key == 0x01070006);

    /* A run name wins over the key; a media key; no tab at all. */
    assert(!parse("K 0 0 0 0 ffff 0000 0 Spotify\tspotify:"));
    assert(!strcmp(pages[0].keys[0].run, "spotify:") && pages[0].keys[0].key == 0);
    assert(!parse("K 0 1 0 0 ffff 0000 000c00cd Play"));
    assert(!strcmp(pages[0].keys[1].label, "Play"));

    /* A page line. */
    assert(!parse("P 3 12 My page"));
    assert(pages[3].n == 12 && !strcmp(pages[3].name, "My page"));

    /* Refused, and the button left as it was. */
    assert(parse("K 4 0 0 0 ffff 0000 000c00cd Page 4"));          /* no such page */
    assert(parse("K 0 12 0 0 ffff 0000 000c00cd Key 12"));         /* no such key */
    assert(parse("K 0 0 99 0 ffff 0000 000c00cd Icon"));           /* no such icon */
    assert(parse("K 0 0 0 0 ffff 0000 00000004 No page"));         /* not a keyboard key */
    assert(parse("K 0 0 0 0 ffff 0000 00070000 No id"));
    assert(parse("K 0 0 0 0 ffff 0000 000c00cd Twelve chars"));    /* label too long */
    assert(parse("K 0 0 0 0 ffff 0000 000c00cd \tno label"));
    assert(parse("K 0 0 0 0 ffff 0000 0 Run\tnotepad;rm"));        /* can't type ; */
    assert(parse("K 0 0 0 0 ffff 0000 0 Run\t"
                 "0123456789012345678901234567890123456789012345678")); /* 49 */
    assert(parse("K 0 0 0 0 ffff 0000 0 Nothing\t"));              /* no key, no run */
    assert(parse("K 0 0 0 0 -1 0000 000c00cd Neg"));
    assert(parse("K 0 0 0 0 1ffff 0000 000c00cd Big"));
    assert(parse("K 0 0"));
    assert(parse("P 0 13 Too many"));
    assert(parse("P 0 4"));
    assert(parse("X"));
    assert(!strcmp(pages[0].keys[0].run, "spotify:"));

    /* A page check: what settings and an upload go through. */
    pages[0].n = 2;
    snprintf(pages[0].name, sizeof(pages[0].name), "Mine");
    assert(!deck_page_check(&pages[0]));
    pages[0].n = 3; /* the third button is empty */
    assert(deck_page_check(&pages[0]));
    memset(pages[0].name, 'x', sizeof(pages[0].name)); /* no NUL */
    pages[0].n = 2;
    assert(deck_page_check(&pages[0]));

    /* A user icon's number is a button's icon; a gap number is not. */
    assert(!parse("K 0 0 192 0 ffff 0000 000c00cd Mine"));
    assert(pages[0].keys[0].icon == 192);
    assert(!parse("K 0 0 199 0 ffff 0000 000c00cd Mine"));
    /* slot 8: 24 of them now */
    assert(!parse("K 0 0 200 0 ffff 0000 000c00cd Mine"));
    assert(parse("K 0 0 100 0 ffff 0000 000c00cd Gap"));
    assert(parse("K 0 0 256 0 ffff 0000 000c00cd Big"));

    /* A row of a user icon. */
    {
        char line[128];
        int slot, row;
        uint8_t bits[ICON_SIZE / 2];

        snprintf(line, sizeof(line), "U 7 39 0123456789abcdefABCDEF0123456789abcdef01\r\n");
        assert(!deck_parse_icon_row(line, &slot, &row, bits));
        assert(slot == 7 && row == 39 && bits[0] == 0x01 && bits[7] == 0xef && bits[19] == 0x01);
        snprintf(line, sizeof(line), "U 24 0 0123456789abcdefABCDEF0123456789abcdef01");
        assert(deck_parse_icon_row(line, &slot, &row, bits));            /* no slot 24 */
        snprintf(line, sizeof(line), "U 0 40 0123456789abcdefABCDEF0123456789abcdef01");
        assert(deck_parse_icon_row(line, &slot, &row, bits));            /* no row 40 */
        snprintf(line, sizeof(line), "U 0 0 0123456789abcdefABCDEF0123456789abcdef0");
        assert(deck_parse_icon_row(line, &slot, &row, bits));            /* 39 digits */
        snprintf(line, sizeof(line), "U 0 0 0123456789abcdefABCDEF0123456789abcdef0g");
        assert(deck_parse_icon_row(line, &slot, &row, bits));            /* not hex */
        snprintf(line, sizeof(line), "U 0 0");
        assert(deck_parse_icon_row(line, &slot, &row, bits));
    }

    /* Half a row of a user icon's colours. */
    {
        char line[160];
        int slot, row, half;
        uint16_t px[ICON_SIZE / 2];
        char hex[81];

        for (int i = 0; i < 20; i++) {
            snprintf(hex + 4 * i, 5, "%04x", 0xf800 + i);
        }
        snprintf(line, sizeof(line), "C 23 39 1 %s\r\n", hex);
        assert(!deck_parse_icon_rgb(line, &slot, &row, &half, px));
        assert(slot == 23 && row == 39 && half == 1 && px[0] == 0xf800 && px[19] == 0xf813);
        snprintf(line, sizeof(line), "C 24 0 0 %s", hex);
        assert(deck_parse_icon_rgb(line, &slot, &row, &half, px));     /* no slot 24 */
        snprintf(line, sizeof(line), "C 0 0 2 %s", hex);
        assert(deck_parse_icon_rgb(line, &slot, &row, &half, px));     /* no half 2 */
        hex[79] = '\0';
        snprintf(line, sizeof(line), "C 0 0 0 %s", hex);
        assert(deck_parse_icon_rgb(line, &slot, &row, &half, px));     /* 79 digits */
    }
    assert(!parse("K 0 0 215 0 ffff 0000 000c00cd Last"));                  /* the 24th slot */
    assert(parse("K 0 0 216 0 ffff 0000 000c00cd Past"));

    /* An icon size and a title colour, and the round trip */
    assert(!parse("K 2 3 5 2 07e0 f800 01070006 Big red\t"));
    assert(pages[2].keys[3].icon_size == DECK_ICON_LARGE && pages[2].keys[3].label_color == 0xf800);
    deck_format_key(out, sizeof(out), 2, 3, &pages[2].keys[3]);
    assert(!strcmp(out, "K 2 3 5 2 07e0 f800 01070006 Big red\t"));
    assert(parse("K 2 3 5 3 07e0 f800 01070006 No size 3\t"));     /* sizes 0-2 */
    assert(parse("K 2 3 5 0 07e0 1f800 01070006 Big title\t"));    /* 16 bits */
    assert(parse("K 2 3 5 0 07e0 01070006 Old form\t"));           /* protocol 1: refused */
    /* 44 characters for an app or link now (its last bytes are the size and title) */
    assert(!parse("K 0 0 0 0 ffff 0000 0 Run\t01234567890123456789012345678901234567890123"));
    assert(parse("K 0 0 0 0 ffff 0000 0 Run\t012345678901234567890123456789012345678901234"));
    assert(sizeof(struct shortcut) == 68);

    puts("deck_test: all passed");
    return 0;
}
