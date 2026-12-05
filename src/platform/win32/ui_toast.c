/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Toast (a short message pill near the bottom of the screen) and the
 * navigation flash (a brief accent outline around a UI element). Both fade
 * with a timer on their own window by changing the global alpha passed to
 * UpdateLayeredWindow; the bitmap is painted once.
 */
#include "platform/win32/ui_internal.h"
#include <math.h>
#include <string.h>

#define TOAST_CLASS L"DosteerOverlayToast"
#define FLASH_CLASS L"DosteerOverlayFlash"
#define TIMER_ID     1
#define TIMER_MS    15

#define TOAST_H      50.0f
#define TOAST_PAD    24.0f
#define TOAST_DOT    10.0f
#define TOAST_PX     18.0f
#define TOAST_FADE_IN   120
#define TOAST_FADE_OUT  320

#define FLASH_PAD    14.0f   /* window margin around the element */
#define FLASH_OUT     5.0f   /* outline distance from the element */
#define FLASH_FADE_IN   70
#define FLASH_FADE_OUT 350

static HWND      toast_hwnd, flash_hwnd;
static ui_canvas toast_cv, flash_cv;
static DWORD     toast_t0, flash_t0;
static int       toast_ms, toast_x, toast_y, toast_on;
static int       flash_x, flash_y, flash_on;

/* ---- Toast ------------------------------------------------------------------ */

void toast_layout_size(const wchar_t *text, float s, int *w, int *h)
{
    float tw = ui_text_width(NULL, text, -1, TOAST_PX * s, UI_W_REGULAR);
    *w = (int)ceilf(tw + (TOAST_PAD * 2 + TOAST_DOT + 12) * s + 2);
    *h = (int)ceilf(TOAST_H * s);
}

void toast_paint(ui_canvas *c, const wchar_t *text, float s)
{
    GpGraphics *g = c->g;
    float h = (float)c->h, w = (float)c->w;
    float dx = TOAST_PAD * s + TOAST_DOT * s / 2;
    ui_panel(g, 0, 0, w, h, h / 2, s);
    ui_fill_circle(g, dx, h / 2, TOAST_DOT * s / 2, ui_argb(255, UI_C_ACCENT2));
    ui_text(g, text, -1, (TOAST_PAD + TOAST_DOT + 12) * s, 0, w - (TOAST_PAD * 2 + TOAST_DOT + 12) * s + 2, h,
            TOAST_PX * s, UI_W_REGULAR, ui_argb(255, UI_C_TEXT), UI_AL_LEFT, 0);
}

static int toast_alpha(DWORD now)
{
    int t = (int)(now - toast_t0);
    if (t < TOAST_FADE_IN) return 255 * t / TOAST_FADE_IN;
    if (t < toast_ms) return 255;
    t -= toast_ms;
    if (t >= TOAST_FADE_OUT) return -1;
    return 255 - 255 * t / TOAST_FADE_OUT;
}

static LRESULT CALLBACK toast_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_TIMER && wp == TIMER_ID) {
        int a = toast_alpha(GetTickCount());
        if (a < 0) {
            KillTimer(h, TIMER_ID);
            ShowWindow(h, SW_HIDE);
            toast_on = 0;
        } else {
            ui_present(h, &toast_cv, toast_x, toast_y, a);
        }
        return 0;
    }
    return ui_overlay_defproc(h, m, wp, lp);
}

void toast_show(const wchar_t *text, int ms)
{
    HMONITOR mon;
    MONITORINFO mi;
    RECT kb;
    float s;
    int w, h, maxw;

    if (!toast_hwnd || !text || !*text) return;
    mon = ui_foreground_monitor();
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(mon, &mi)) return;
    s = ui_monitor_scale(mon);

    toast_layout_size(text, s, &w, &h);
    maxw = (mi.rcWork.right - mi.rcWork.left) * 8 / 10;
    if (w > maxw) w = maxw;                     /* the text gets an ellipsis */
    if (!ui_canvas_init(&toast_cv, w, h)) return;
    ui_canvas_clear(&toast_cv);
    toast_paint(&toast_cv, text, s);

    toast_x = (mi.rcWork.left + mi.rcWork.right - w) / 2;
    toast_y = mi.rcWork.bottom - h - (int)(72 * s);
    /* Do not cover the keyboard: sit just above it instead. */
    if (osk_window_rect(&kb) && kb.left < toast_x + w && kb.right > toast_x &&
        kb.top < toast_y + h && kb.bottom > toast_y)
        toast_y = kb.top - h - (int)(12 * s);

    toast_ms = ms > 0 ? ms : 1500;
    toast_t0 = GetTickCount();
    ui_present(toast_hwnd, &toast_cv, toast_x, toast_y, toast_on ? 255 : 0);
    if (toast_on) toast_t0 -= TOAST_FADE_IN;    /* replacing: no second fade in */
    ui_show_topmost(toast_hwnd);
    toast_on = 1;
    SetTimer(toast_hwnd, TIMER_ID, TIMER_MS, NULL);
}

/* ---- Navigation flash ---------------------------------------------------------- */

void flash_paint(ui_canvas *c, float s)
{
    GpGraphics *g = c->g;
    float m = (FLASH_PAD - FLASH_OUT) * s;
    float w = (float)c->w - m * 2, h = (float)c->h - m * 2;
    float r = 10 * s;
    ui_stroke_round(g, m, m, w, h, r, 9 * s, ui_argb(55, UI_C_ACCENT));
    ui_stroke_round(g, m, m, w, h, r, 5 * s, ui_argb(90, UI_C_ACCENT));
    ui_stroke_round(g, m, m, w, h, r, 2.5f * s, ui_argb(255, UI_C_ACCENT2));
}

static int flash_alpha(DWORD now)
{
    int t = (int)(now - flash_t0);
    if (t < FLASH_FADE_IN) return 255 * t / FLASH_FADE_IN;
    t -= FLASH_FADE_IN;
    if (t >= FLASH_FADE_OUT) return -1;
    /* ease out: stays bright a little, then drops */
    {
        float k = 1.0f - (float)t / FLASH_FADE_OUT;
        return (int)(255.0f * k * k * (3 - 2 * k));
    }
}

static LRESULT CALLBACK flash_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_TIMER && wp == TIMER_ID) {
        int a = flash_alpha(GetTickCount());
        if (a < 0) {
            KillTimer(h, TIMER_ID);
            ShowWindow(h, SW_HIDE);
            flash_on = 0;
        } else {
            ui_present(h, &flash_cv, flash_x, flash_y, a);
        }
        return 0;
    }
    return ui_overlay_defproc(h, m, wp, lp);
}

void nav_flash(const RECT *r)
{
    HMONITOR mon;
    float s;
    int pad, w, h;
    if (!flash_hwnd || !r || r->right <= r->left || r->bottom <= r->top) return;
    mon = MonitorFromRect(r, MONITOR_DEFAULTTONEAREST);
    s = ui_monitor_scale(mon);
    pad = (int)(FLASH_PAD * s);
    w = r->right - r->left + pad * 2;
    h = r->bottom - r->top + pad * 2;
    if (!ui_canvas_init(&flash_cv, w, h)) return;
    ui_canvas_clear(&flash_cv);
    flash_paint(&flash_cv, s);
    flash_x = r->left - pad;
    flash_y = r->top - pad;
    flash_t0 = GetTickCount();
    ui_present(flash_hwnd, &flash_cv, flash_x, flash_y, 0);
    ui_show_topmost(flash_hwnd);
    flash_on = 1;
    SetTimer(flash_hwnd, TIMER_ID, TIMER_MS, NULL);
}

/* ---- init / shutdown --------------------------------------------------------------- */

int ui_toast_init(void)
{
    if (!ui_register(TOAST_CLASS, toast_proc) || !ui_register(FLASH_CLASS, flash_proc)) return 0;
    toast_hwnd = ui_create_overlay(TOAST_CLASS);
    flash_hwnd = ui_create_overlay(FLASH_CLASS);
    return toast_hwnd && flash_hwnd;
}

void ui_toast_shutdown(void)
{
    if (toast_hwnd) DestroyWindow(toast_hwnd);
    if (flash_hwnd) DestroyWindow(flash_hwnd);
    toast_hwnd = flash_hwnd = NULL;
    toast_on = flash_on = 0;
    ui_canvas_free(&toast_cv);
    ui_canvas_free(&flash_cv);
}
