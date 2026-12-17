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
    assert(!parse("K 1 2 3 0a5f 01070006 Copy it\t\r\n"));
    assert(!strcmp(k->label, "Copy it") && k->icon == 3 && k->color == 0x0a5f);
    assert(k->key == 0x01070006 && !k->run[0]);
    deck_format_key(out, sizeof(out), 1, 2, k);
    assert(!strcmp(out, "K 1 2 3 0a5f 01070006 Copy it\t"));
    assert(!parse(out) && k->key == 0x01070006);

    /* A run name wins over the key; a media key; no tab at all. */
    assert(!parse("K 0 0 0 ffff 0 Spotify\tspotify:"));
    assert(!strcmp(pages[0].keys[0].run, "spotify:") && pages[0].keys[0].key == 0);
    assert(!parse("K 0 1 0 ffff 000c00cd Play"));
    assert(!strcmp(pages[0].keys[1].label, "Play"));

    /* A page line. */
    assert(!parse("P 3 12 My page"));
    assert(pages[3].n == 12 && !strcmp(pages[3].name, "My page"));

    /* Refused, and the button left as it was. */
    assert(parse("K 4 0 0 ffff 000c00cd Page 4"));          /* no such page */
    assert(parse("K 0 12 0 ffff 000c00cd Key 12"));         /* no such key */
    assert(parse("K 0 0 99 ffff 000c00cd Icon"));           /* no such icon */
    assert(parse("K 0 0 0 ffff 00000004 No page"));         /* not a keyboard key */
    assert(parse("K 0 0 0 ffff 00070000 No id"));
    assert(parse("K 0 0 0 ffff 000c00cd Twelve chars"));    /* label too long */
    assert(parse("K 0 0 0 ffff 000c00cd \tno label"));
    assert(parse("K 0 0 0 ffff 0 Run\tnotepad;rm"));        /* can't type ; */
    assert(parse("K 0 0 0 ffff 0 Run\t"
                 "0123456789012345678901234567890123456789012345678")); /* 49 */
    assert(parse("K 0 0 0 ffff 0 Nothing\t"));              /* no key, no run */
    assert(parse("K 0 0 0 -1 000c00cd Neg"));
    assert(parse("K 0 0 0 1ffff 000c00cd Big"));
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

    puts("deck_test: all passed");
    return 0;
}
