/* SPDX-License-Identifier: GPL-3.0-only */
#include "keys.h"
#include "utf8.h"

static const char *const g_names[KEY_COUNT] = {
    "",
    "a", "b", "c", "d", "e", "f", "g", "h", "i", "j",
    "k", "l", "m", "n", "o", "p", "q", "r", "s", "t",
    "u", "v", "w", "x", "y", "z",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "f1", "f2", "f3", "f4", "f5", "f6",
    "f7", "f8", "f9", "f10", "f11", "f12",
    "enter", "escape", "backspace", "tab", "space",
    "insert", "delete", "home", "end", "page_up", "page_down",
    "left", "right", "up", "down",
    "ctrl", "shift", "alt", "super",
    "caps_lock", "print_screen", "menu",
    "volume_up", "volume_down", "volume_mute",
    "media_play_pause", "media_next", "media_prev", "media_stop",
    "browser_back", "browser_forward", "browser_refresh", "browser_home"
};

const char *key_name(key_code k)
{
    if ((int)k <= 0 || (int)k >= KEY_COUNT) return "";
    return g_names[k];
}

int key_from_name(const char *name)
{
    int i;
    if (!name || !*name) return -1;
    for (i = 1; i < KEY_COUNT; i++)
        if (cu_ieq(name, g_names[i])) return i;
    if (cu_ieq(name, "esc")) return KEY_ESCAPE;
    if (cu_ieq(name, "del")) return KEY_DELETE;
    if (cu_ieq(name, "win")) return KEY_SUPER;
    return -1;
}

int key_is_modifier(key_code k)
{
    return k == KEY_CTRL || k == KEY_SHIFT || k == KEY_ALT || k == KEY_SUPER;
}

int key_is_repeatable(key_code k)
{
    switch (k) {
    case KEY_LEFT: case KEY_RIGHT: case KEY_UP: case KEY_DOWN:
    case KEY_BACKSPACE: case KEY_DELETE: case KEY_PAGE_UP: case KEY_PAGE_DOWN:
    case KEY_VOLUME_UP: case KEY_VOLUME_DOWN:
        return 1;
    default:
        return 0;
    }
}
