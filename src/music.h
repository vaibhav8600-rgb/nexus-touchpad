/*
 * The music screen, the shortcut pad's last page (ui_music.c): what it has
 * keys.c send. The song itself comes from host_info.h.
 */
#pragma once

enum music_key { MUSIC_PREV, MUSIC_PLAY, MUSIC_NEXT, MUSIC_SHUFFLE, MUSIC_REPEAT, MUSIC_KEYS };

/* Tap a media key, on the shortcut pad's key thread: returns at once. */
void music_key(enum music_key k);
/* Volume up (or down, negative) that many presses, on the same thread. More
 * may be asked for, or taken back, before they have all gone. */
void music_volume(int presses);
