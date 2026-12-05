/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Portable key codes. Each platform maps these to its own codes (Windows:
 * virtual-key codes). Only layout-independent keys are listed; text is
 * always sent as Unicode characters, never as punctuation key presses.
 */
#ifndef KEYS_H
#define KEYS_H

typedef enum {
    KEY_NONE = 0,
    KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J,
    KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T,
    KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
    KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
    KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
    KEY_ENTER, KEY_ESCAPE, KEY_BACKSPACE, KEY_TAB, KEY_SPACE,
    KEY_INSERT, KEY_DELETE, KEY_HOME, KEY_END, KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
    KEY_CTRL, KEY_SHIFT, KEY_ALT, KEY_SUPER,   /* SUPER = Windows / Command key */
    KEY_CAPS_LOCK, KEY_PRINT_SCREEN, KEY_CONTEXT_MENU,
    KEY_VOLUME_UP, KEY_VOLUME_DOWN, KEY_VOLUME_MUTE,
    KEY_MEDIA_PLAY_PAUSE, KEY_MEDIA_NEXT, KEY_MEDIA_PREV, KEY_MEDIA_STOP,
    KEY_BROWSER_BACK, KEY_BROWSER_FORWARD, KEY_BROWSER_REFRESH, KEY_BROWSER_HOME,
    KEY_COUNT
} key_code;

/* Config names: "a".."z", "0".."9", "f1".."f12", "enter", "escape" (alias
 * "esc"), "backspace", "tab", "space", "insert", "delete" (alias "del"),
 * "home", "end", "page_up", "page_down", "left", "right", "up", "down",
 * "ctrl", "shift", "alt", "super" (alias "win"), "caps_lock",
 * "print_screen", "menu", "volume_up", "volume_down", "volume_mute",
 * "media_play_pause", "media_next", "media_prev", "media_stop",
 * "browser_back", "browser_forward", "browser_refresh", "browser_home". */
const char *key_name(key_code k);              /* canonical name; "" for KEY_NONE */
int         key_from_name(const char *name);   /* case-insensitive; -1 if unknown */

int key_is_modifier(key_code k);               /* ctrl, shift, alt, super */
/* Keys that auto-repeat while their button is held: arrows, backspace,
 * delete, page up/down, volume up/down. */
int key_is_repeatable(key_code k);

#endif
