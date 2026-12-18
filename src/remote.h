/*
 * The TV remote: the shortcut pad's last page (ui.c). Android TV's keys, as
 * any Bluetooth remote or keyboard sends them: arrows move, Enter selects,
 * AC Back and AC Home (media keys), Application is Menu. Best on a
 * Bluetooth profile of the TV's own (Output screen): through the dongle,
 * Power, Search, Back and Home (media keys above 0xFF) only work if the
 * dongle is built with ZMK's full consumer range.
 */
#pragma once

#include <stdbool.h>

/* F(name, key): ZMK's keys (dt-bindings/zmk/keys.h), only keys.c expands
 * them. The D-pad first, in the game pad's order: ui.c draws it the same. */
#define REMOTE_BUTTONS(F)                                                                          \
    F(UP, UP_ARROW)                                                                                \
    F(DOWN, DOWN_ARROW)                                                                            \
    F(LEFT, LEFT_ARROW)                                                                            \
    F(RIGHT, RIGHT_ARROW)                                                                          \
    F(OK, RETURN)                                                                                  \
    F(POWER, C_POWER)                                                                              \
    F(SEARCH, C_AC_SEARCH)                                                                         \
    F(MENU, K_APPLICATION)                                                                         \
    F(BACK, C_AC_BACK)                                                                             \
    F(HOME, C_AC_HOME)                                                                             \
    F(PLAY, C_PLAY_PAUSE)                                                                          \
    F(VOL_DN, C_VOLUME_DOWN)                                                                       \
    F(MUTE, C_MUTE)                                                                                \
    F(VOL_UP, C_VOLUME_UP)                                                                         \
    F(KEYBOARD, 0) /* not a key: opens the remote's keyboard (ui.c) */

#define RM_ENUM(name, key) RM_##name,
enum rm_btn { REMOTE_BUTTONS(RM_ENUM) RM_COUNT };
#undef RM_ENUM

/* A button went down (true) or up: held as long as the finger is, so the
 * TV repeats a held arrow. Queued with the game pad's (keys.c). */
void remote_key(enum rm_btn b, bool down);

/* The remote's keyboard: c typed now ('\b' Backspace), or button b
 * tapped (the arrows, OK as Enter). In order, with the shortcut pad's keys
 * (keys.c's queue). */
void remote_type(char c);
void remote_tap(enum rm_btn b);
