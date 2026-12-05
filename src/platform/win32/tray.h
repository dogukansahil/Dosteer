/* SPDX-License-Identifier: GPL-3.0-only */
/* Notification area icon and its menu. */
#ifndef TRAY_H
#define TRAY_H

#include <windows.h>
#include "rt_res.h"

enum {
    TRAY_CMD_NONE = 0,
    TRAY_CMD_ENABLED = 100,
    TRAY_CMD_SETTINGS,
    TRAY_CMD_RELOAD,
    TRAY_CMD_AUTOSTART,
    TRAY_CMD_MAGNET,
    TRAY_CMD_HELP,
    TRAY_CMD_ABOUT,
    TRAY_CMD_QUIT
};

typedef struct {
    int            enabled;      /* check mark on "Enabled" */
    int            autostart;    /* check mark on "Start with Windows" */
    int            magnet;       /* check mark on "Pointer magnet" */
    const wchar_t *profile;      /* shown greyed, may be NULL */
} tray_menu_state;

/* msg is posted to hwnd for mouse events on the icon (lParam = mouse message). */
int  tray_add(HWND hwnd, UINT msg, HINSTANCE inst);
void tray_readd(void);                      /* after Explorer restarts (TaskbarCreated) */
void tray_remove(void);
void tray_set_tip(const wchar_t *text);     /* only updates if the text changed */

/* Shows the menu at the pointer and returns the chosen TRAY_CMD_*. */
int  tray_menu(const tray_menu_state *st);

#endif
