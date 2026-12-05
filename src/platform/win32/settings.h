/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Settings window: a normal, activatable top-level window that edits a copy
 * of the settings. Every change is handed to the host at once (apply) and
 * saved after a short pause (save). It is drawn with the overlay canvas and
 * works with the mouse, a keyboard and the controller (main.c routes the
 * controller buttons here through settings_pad while the window is in
 * front). Implemented in ui_settings.c; UI thread only.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <windows.h>
#include <stddef.h>
#include "core/config.h"

/* What the window needs from the program. Every member may be NULL. */
typedef struct {
    void           (*apply)(const config *c);                 /* use these settings now */
    int            (*save)(const config *c, char *err, size_t errcap); /* 1 ok, else 0 + reason */
    int            (*autostart_get)(void);
    int            (*autostart_set)(int on);
    const wchar_t *(*config_path)(void);                      /* full path of the settings file */
    void           (*open_path)(const wchar_t *path_or_url);  /* shell open */
    int            (*running_installed)(void);
    int            (*installed_version)(wchar_t *out, size_t cap); /* 1 if installed */
    void           (*install)(HWND owner);                    /* install or update; may quit the program */
    void           (*uninstall)(HWND owner);
} settings_host;

enum {
    SETTINGS_PAGE_GENERAL, SETTINGS_PAGE_POINTER, SETTINGS_PAGE_BUTTONS, SETTINGS_PAGE_RADIAL,
    SETTINGS_PAGE_ABOUT, SETTINGS_PAGE_COUNT
};

void settings_set_host(const settings_host *h);

/* Opens the window with a copy of *current, or brings the open one to the
 * front. page: SETTINGS_PAGE_*, or -1 to keep the page shown last. */
void settings_open(const config *current, int page);
/* Saves anything pending and closes the window. */
void settings_close(void);
int  settings_is_open(void);
/* 1 while the settings window is the foreground window. */
int  settings_is_foreground(void);

/* The settings file changed on disk and was loaded: show it, unless the
 * window has unsaved edits of its own (they are saved over it). */
void settings_reload(const config *c);

/* Controller input while the window is in front. buttons is this tick's
 * button mask (PAD_BIT, already masked for buttons held at a mode change).
 * settings_pad_reset forgets the previous mask; call it when routing
 * starts. Returns SETTINGS_PAD_KEYBOARD when the on-screen keyboard should
 * open (north, or south on a text field). */
#define SETTINGS_PAD_NONE     0
#define SETTINGS_PAD_KEYBOARD 1
void settings_pad_reset(void);
int  settings_pad(unsigned buttons, double now_ms);

#endif
