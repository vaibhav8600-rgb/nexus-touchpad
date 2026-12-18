/*
 * The game pad: the shortcut pad's last page, a D-pad, A and B, and three
 * pills, held down as long as a finger is on them (two at once). keys.c
 * sends them from the system work queue, in order.
 *
 * With the NEXUS dongle each button is a NEXUS action, the same verbs the
 * keyboard's game layer sends, so it plays the dongle's games and never
 * types on the computer. On its own the touchpad sends keyboard keys
 * instead (arrows, X/Z, Enter, Esc: an emulator's usual defaults).
 *
 * PAD_BUTTONS is read by tools/gen_deck_dtsi.py too (the NEXUS action of
 * each code on the dongle): keep one F(...) per line.
 */
#pragma once

#include <stdbool.h>

/* F(name, label, NEXUS action on the dongle, key on its own; 0: none). The keys
 * are ZMK's (dt-bindings/zmk/keys.h): only keys.c expands them. */
#define PAD_BUTTONS(F)                                                                         \
    F(UP, "", NEXUS_ACT_UP, UP_ARROW)                                                          \
    F(DOWN, "", NEXUS_ACT_DOWN, DOWN_ARROW)                                                    \
    F(LEFT, "", NEXUS_ACT_LEFT, LEFT_ARROW)                                                    \
    F(RIGHT, "", NEXUS_ACT_RIGHT, RIGHT_ARROW)                                                 \
    F(A, "A", NEXUS_ACT_ROTATE, X)                                                             \
    F(B, "B", NEXUS_ACT_DROP, Z)                                                               \
    F(GAMES, "Games", NEXUS_ACT_GAME_CENTER, 0)                                                \
    F(BACK, "Back", NEXUS_ACT_BACK, ESCAPE)                                                    \
    F(START, "Start", NEXUS_ACT_SELECT, RETURN)

#define PAD_ENUM(name, label, act, key) PAD_##name,
enum pad_btn { PAD_BUTTONS(PAD_ENUM) PAD_COUNT };
#undef PAD_ENUM

/* To the dongle: input key codes from 0x2f0, bound there to NEXUS actions
 * (dts/nexus_touchpad/dongle.dtsi). */
#define PAD_CODE_BASE 0x2f0
#define PAD_CODE(b) (PAD_CODE_BASE + (b))

/* A button went down (true) or up: sent at once, from the caller's thread. */
void pad_key(enum pad_btn b, bool down);
