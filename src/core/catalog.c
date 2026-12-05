/* SPDX-License-Identifier: GPL-3.0-only */
#include <string.h>
#include "catalog.h"

static const catalog_entry g_entries[] = {
    /* Mouse */
    { CAT_MOUSE, "mouse left", NULL },
    { CAT_MOUSE, "mouse right", NULL },
    { CAT_MOUSE, "mouse middle", NULL },
    { CAT_MOUSE, "mouse x1", NULL },
    { CAT_MOUSE, "mouse x2", NULL },
    /* Windows */
    { CAT_WINDOWS, "switcher", "Window switcher" },
    { CAT_WINDOWS, "keys alt+tab", "Switch window (Alt+Tab)" },
    { CAT_WINDOWS, "keys super+tab", NULL },
    { CAT_WINDOWS, "keys super+d", NULL },
    { CAT_WINDOWS, "keys alt+f4", NULL },
    { CAT_WINDOWS, "keys f11", NULL },
    { CAT_WINDOWS, "keys super+shift+left", NULL },
    { CAT_WINDOWS, "keys super+shift+right", NULL },
    { CAT_WINDOWS, "keys super+left", NULL },
    { CAT_WINDOWS, "keys super+right", NULL },
    { CAT_WINDOWS, "window prev", NULL },
    { CAT_WINDOWS, "window next", NULL },
    { CAT_WINDOWS, "window maximize", NULL },
    { CAT_WINDOWS, "window minimize", NULL },
    { CAT_WINDOWS, "window up", NULL },
    { CAT_WINDOWS, "window right", NULL },
    { CAT_WINDOWS, "window down", NULL },
    { CAT_WINDOWS, "window left", NULL },
    /* Tabs and pages */
    { CAT_TABS, "keys ctrl+tab", NULL },
    { CAT_TABS, "keys ctrl+shift+tab", NULL },
    { CAT_TABS, "keys ctrl+t", NULL },
    { CAT_TABS, "keys ctrl+w", NULL },
    { CAT_TABS, "keys ctrl+shift+t", NULL },
    { CAT_TABS, "keys f5", NULL },
    { CAT_TABS, "keys alt+left", NULL },
    { CAT_TABS, "keys alt+right", NULL },
    { CAT_TABS, "keys ctrl+l", NULL },
    { CAT_TABS, "keys page_up", NULL },
    { CAT_TABS, "keys page_down", NULL },
    { CAT_TABS, "keys home", "Top of page" },
    { CAT_TABS, "keys end", "Bottom of page" },
    { CAT_TABS, "keys ctrl+0", "Reset zoom" },
    { CAT_TABS, "keys f", "Video full screen" },
    /* Media */
    { CAT_MEDIA, "keys media_play_pause", NULL },
    { CAT_MEDIA, "keys media_next", NULL },
    { CAT_MEDIA, "keys media_prev", NULL },
    { CAT_MEDIA, "keys volume_up", NULL },
    { CAT_MEDIA, "keys volume_down", NULL },
    { CAT_MEDIA, "keys volume_mute", NULL },
    /* Keys */
    { CAT_KEYS, "keys enter", NULL },
    { CAT_KEYS, "keys escape", NULL },
    { CAT_KEYS, "keys tab", "Tab" },
    { CAT_KEYS, "keys shift+tab", "Shift+Tab" },
    { CAT_KEYS, "keys backspace", "Backspace" },
    { CAT_KEYS, "keys delete", "Delete" },
    { CAT_KEYS, "keys space", "Space" },
    { CAT_KEYS, "keys up", NULL },
    { CAT_KEYS, "keys down", NULL },
    { CAT_KEYS, "keys left", NULL },
    { CAT_KEYS, "keys right", NULL },
    { CAT_KEYS, "keys ctrl+c", NULL },
    { CAT_KEYS, "keys ctrl+v", NULL },
    { CAT_KEYS, "keys ctrl+x", NULL },
    { CAT_KEYS, "keys ctrl+z", NULL },
    { CAT_KEYS, "keys ctrl+y", NULL },
    { CAT_KEYS, "keys ctrl+a", NULL },
    { CAT_KEYS, "keys ctrl+s", "Save" },
    { CAT_KEYS, "keys ctrl+f", "Find" },
    { CAT_KEYS, "keys super", NULL },
    { CAT_KEYS, "keys super+shift+s", "Screenshot" },
    /* Program */
    { CAT_APP, "keyboard", NULL },
    { CAT_APP, "radial", NULL },
    { CAT_APP, "precision", NULL },
    { CAT_APP, "toggle", NULL },
    { CAT_APP, "voice", NULL },
    { CAT_APP, "guide", NULL },
    { CAT_APP, "nav up", NULL },
    { CAT_APP, "nav down", NULL },
    { CAT_APP, "nav left", NULL },
    { CAT_APP, "nav right", NULL },
    { CAT_APP, "none", "Nothing" }
};

#define N_ENTRIES ((int)(sizeof g_entries / sizeof g_entries[0]))

const char *catalog_group_name(int group)
{
    static const char *const names[CAT_COUNT] = {
        "Mouse", "Windows", "Tabs and pages", "Media", "Keys", "Program"
    };
    return group >= 0 && group < CAT_COUNT ? names[group] : "";
}

int catalog_count(void) { return N_ENTRIES; }

const catalog_entry *catalog_get(int i)
{
    return i >= 0 && i < N_ENTRIES ? &g_entries[i] : NULL;
}

int catalog_find(const action *a)
{
    char want[96], got[96];
    int i;
    if (!a) return -1;
    action_format(a, want, sizeof want);
    for (i = 0; i < N_ENTRIES; i++) {
        action e;
        if (action_parse(&e, g_entries[i].text) != 0) continue;
        action_format(&e, got, sizeof got);
        if (!strcmp(want, got)) return i;
    }
    return -1;
}

size_t catalog_label(int i, char *buf, size_t cap)
{
    const catalog_entry *e = catalog_get(i);
    action a;
    size_t n;
    if (!e) {
        if (cap) buf[0] = '\0';
        return 0;
    }
    if (e->label) {
        n = strlen(e->label);
        if (cap) {
            size_t k = n < cap ? n : cap - 1;
            memcpy(buf, e->label, k);
            buf[k] = '\0';
        }
        return n;
    }
    action_parse(&a, e->text);
    return action_label(&a, buf, cap);
}
