/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * On-screen overlays: flower keyboard, radial menu, window switcher, toast
 * and the element highlight. All overlays are topmost, click-through,
 * layered windows that never take focus (WS_EX_NOACTIVATE), so keys we
 * inject still go to the app the user is working in. The one exception is
 * the window switcher: a layered window cannot host DWM thumbnails, so it
 * is a plain topmost no-activate popup. Every function here
 * must be called from the UI thread (the thread that called ui_init).
 * Implemented in ui_*.c.
 */
#ifndef UI_H
#define UI_H

#include <windows.h>
#include "core/flower.h"
#include "core/config.h"
#include "core/predict.h"
#include "core/pad.h"

int  ui_init(HINSTANCE inst);   /* registers classes, creates hidden windows; 0 on failure */
void ui_shutdown(void);

/* ---- Flower keyboard ---------------------------------------------------- */
typedef struct {
    const flower *fl;                         /* petal, layer and characters to draw */
    const char  (*sugg)[PREDICT_WORD_MAX];    /* UTF-8 suggestions, may be NULL */
    int           sugg_count;
    int           sugg_sel;                   /* highlighted suggestion, -1 none */
    int           password;                   /* 1: focused field is a password; show no suggestions, show a lock mark */
} osk_view;

/* Shows the keyboard (bottom centre of the monitor that holds the
 * foreground window) or redraws it if already shown. Cheap to call every
 * tick: redraws only if something visible changed. */
void osk_show(const osk_view *v);
void osk_hide(void);
int  osk_visible(void);

/* ---- Radial menu -------------------------------------------------------- */
/* Shows or updates the menu centred on the mouse pointer. selected: -1 none. */
void radial_show(const radial_item *items, int count, int selected);
void radial_hide(void);

/* ---- Window switcher ---------------------------------------------------- */
/* Lists top-level app windows (visible, not tool windows, not cloaked) with
 * live DWM thumbnails, current window first, the selection on the second.
 * Returns the number of windows; 0 means nothing was shown. */
int  switcher_open(void);
void switcher_move(int dx, int dy);     /* grid navigation */
void switcher_activate(void);           /* bring the selected window to the front (restore if minimised) and close */
void switcher_close_selected(void);     /* WM_CLOSE to the selected window; the list stays open */
void switcher_cancel(void);
int  switcher_is_open(void);

/* ---- Windows ------------------------------------------------------------ */
/* Switch straight to the previous (dir < 0) or next window. Presses in quick
 * succession walk one list so every window is reached. Returns the window
 * brought forward, or NULL. */
HWND win_switch(int dir);
HWND win_toggle_maximize(void);   /* the window in front; NULL if it cannot */
/* Sizes the window in front. h: -1 left, 0 full width, 1 right; v: -1 top,
 * 0 full height, 1 bottom. (0, -1) maximizes, (0, 1) gives back the size it
 * had before it was first placed, otherwise it takes that half or quarter
 * of its monitor's work area. Returns the window, or NULL. */
HWND win_snap(int h, int v);
void win_minimize(void);
/* Thin accent outline that follows w for two seconds, then fades. */
void focus_frame_show(HWND w);
void focus_frame_hide(void);
/* Thin ring around the element the pointer magnet would click (screen
 * pixels). Call it every tick while it should show; it fades out by itself
 * shortly after the calls stop. */
void hover_ring_show(const RECT *r);
void hover_ring_hide(void);

/* ---- Small things ------------------------------------------------------- */
void toast_show(const wchar_t *text, int ms);  /* short message near the bottom of the screen */
void nav_flash(const RECT *r);                 /* brief outline around a UI element (screen pixels) */

/* ---- Layer hint --------------------------------------------------------- */
#define HINT_LABEL_MAX 40
typedef struct {
    unsigned char button;                 /* pad_button (core/pad.h) */
    char          label[HINT_LABEL_MAX];  /* UTF-8, e.g. "Snap left" */
} hint_item;
/* Shows, or updates, a panel listing what each button does while the
 * layer button `held` is held: bottom centre of the monitor that holds the
 * foreground window, above where the toast sits, never covering the flower
 * keyboard. Cheap to call every tick: redraws only if held or items changed.
 * n == 0 hides it. */
void hint_show(int held, const hint_item *items, int n);
void hint_hide(void);


/* ---- Controls guide ----------------------------------------------------- */
#define GUIDE_LABEL_MAX 48
typedef struct {
    unsigned char button;                 /* pad_button (core/pad.h) */
    char          main[GUIDE_LABEL_MAX];  /* UTF-8: what a press does, e.g. "Next tab"; for
                                             PAD_LSTICK / PAD_RSTICK what moving the stick does */
    char          more[GUIDE_LABEL_MAX];  /* UTF-8 second line, may be "": e.g. "Hold: tab tools",
                                             "Press: middle click" */
} guide_item;
/* Shows the guide centred on the monitor that holds the foreground window,
 * with a short fade in. Items may come in any order; buttons with no item
 * are drawn but not labelled. Cheap to call again with the same items. */
void guide_show(const guide_item *items, int n);
void guide_hide(void);     /* short fade out */
int  guide_visible(void);  /* 1 while shown or fading in */

#endif
