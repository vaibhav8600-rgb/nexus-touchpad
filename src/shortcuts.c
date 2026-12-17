/*
 * The shortcut pad's buttons as a new touchpad starts with them. Change them
 * on the touchpad (hold a button) or with the web editor (Anastasia UI, over
 * USB); edit here to change what "Reset to defaults" brings back.
 *
 * A page is up to 12 buttons, left to right, top to bottom. A button is
 *
 *     {"Label", ICON_..., K_colour, key}            sends a key
 *     {"Label", ICON_..., K_colour, 0, "name"}       opens something
 *
 * key: any ZMK key, with modifiers as in a keymap: LC(C) is Ctrl+C,
 * LG(LS(S)) Win+Shift+S, C_PP play/pause. Names are in ZMK's
 * dt-bindings/zmk/keys.h (zmk.dev/docs/keymaps/list-of-keycodes).
 *
 * "name": typed into Windows' Run box (Win+R) and entered: a program
 * ("chrome", "notepad"), a link ("https://..."), or an app's own link
 * ("spotify:", "ms-settings:"). Letters, digits and . - _ / : \ ? = & only,
 * on a US keyboard layout.
 *
 * Icons: ICON_* in icons.h (tools/gen_icons.py draws them; add one there).
 * Colours: K_* in deck.h.
 */
#include <zephyr/sys/util.h>

#include <dt-bindings/zmk/keys.h>
#include <dt-bindings/zmk/modifiers.h>

#include "deck.h"

static const struct shortcut everyday[] = {
    {"Copy", ICON_COPY, K_BLUE, LC(C)},
    {"Paste", ICON_PASTE, K_BLUE, LC(V)},
    {"Undo", ICON_UNDO, K_INDIGO, LC(Z)},
    {"Redo", ICON_REDO, K_INDIGO, LC(Y)},
    {"Screenshot", ICON_SCREENSHOT, K_PINK, LG(LS(S))},
    {"Clipboard", ICON_CLIP_HISTORY, K_TEAL, LG(V)},
    {"Emoji", ICON_EMOJI, K_YELLOW, LG(DOT)},
    {"Task view", ICON_TASK_VIEW, K_PURPLE, LG(TAB)},
    {"Desktop", ICON_DESKTOP, K_PURPLE, LG(D)},
    {"Explorer", ICON_FOLDER, K_ORANGE, LG(E)},
    {"Lock", ICON_LOCK, K_GRAY, LG(L)},
    {"Mute mic", ICON_MIC_OFF, K_RED, LG(LA(K))},
};

static const struct shortcut media[] = {
    {"Play", ICON_PLAY_PAUSE, K_GREEN, C_PP},
    {"Previous", ICON_PREV_TRACK, K_GRAY, C_PREV},
    {"Next", ICON_NEXT_TRACK, K_GRAY, C_NEXT},
    {"Volume -", ICON_VOL_DOWN, K_BLUE, C_VOL_DN},
    {"Volume +", ICON_VOL_UP, K_BLUE, C_VOL_UP},
    {"Mute", ICON_MUTE, K_RED, C_MUTE},
    {"Stop", ICON_STOP, K_GRAY, C_STOP},
    {"Spotify", ICON_MUSIC, K_GREEN, 0, "spotify:"},
    {"YouTube", ICON_VIDEO, K_RED, 0, "https://www.youtube.com"},
    {"Netflix", ICON_TV, K_RED, 0, "https://www.netflix.com"},
    {"Player", ICON_HEADPHONES, K_ORANGE, 0, "mswindowsmusic:"},
    {"Sound", ICON_SLIDERS, K_INDIGO, 0, "ms-settings:sound"},
};

static const struct shortcut apps[] = {
    {"Chrome", ICON_GLOBE, K_BLUE, 0, "chrome"},
    {"Edge", ICON_COMPASS, K_TEAL, 0, "msedge"},
    {"VS Code", ICON_CODE, K_BLUE, 0, "code"},
    {"Terminal", ICON_TERMINAL, K_GRAY, 0, "wt"},
    {"Notepad", ICON_NOTEPAD, K_BROWN, 0, "notepad"},
    {"Calculator", ICON_CALCULATOR, K_ORANGE, 0, "calc"},
    {"Mail", ICON_MAIL, K_BLUE, 0, "mailto:"},
    {"Slack", ICON_HASHTAG, K_PURPLE, 0, "slack://open"},
    {"Teams", ICON_PEOPLE, K_INDIGO, 0, "msteams:"},
    {"WhatsApp", ICON_CHAT, K_GREEN, 0, "whatsapp:"},
    {"Tasks", ICON_ACTIVITY, K_MINT, LC(LS(ESC))},
    {"Settings", ICON_GEAR, K_GRAY, 0, "ms-settings:"},
};

/* VS Code's default keys. */
static const struct shortcut developer[] = {
    {"Build", ICON_HAMMER, K_ORANGE, LC(LS(B))},
    {"Run", ICON_PLAY, K_GREEN, LC(F5)},
    {"Debug", ICON_BUG, K_RED, F5},
    {"Stop", ICON_STOP, K_GRAY, LS(F5)},
    {"Terminal", ICON_TERMINAL, K_GRAY, LC(GRAVE)},
    {"Search", ICON_SEARCH, K_BLUE, LC(LS(F))},
    {"Comment", ICON_COMMENT, K_TEAL, LC(SLASH)},
    {"Format", ICON_FMT, K_TEAL, LS(LA(F))},
    {"Git", ICON_BRANCH, K_ORANGE, LC(LS(G))},
    {"Commands", ICON_BOLT, K_PURPLE, LC(LS(P))},
    {"Go to file", ICON_FILE, K_INDIGO, LC(P)},
    {"Rename", ICON_PENCIL, K_INDIGO, F2},
};

#define PAGE(name, keys) {name, keys, ARRAY_SIZE(keys)}

const struct deck_default deck_defaults[DECK_PAGES] = {
    PAGE("Everyday", everyday),
    PAGE("Media", media),
    PAGE("Apps", apps),
    PAGE("Developer", developer),
};

BUILD_ASSERT(ARRAY_SIZE(everyday) <= DECK_KEYS && ARRAY_SIZE(media) <= DECK_KEYS &&
                 ARRAY_SIZE(apps) <= DECK_KEYS && ARRAY_SIZE(developer) <= DECK_KEYS,
             "12 buttons a page at most");
