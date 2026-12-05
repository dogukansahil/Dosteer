/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Shared pieces of the overlay implementation (ui_*.c): GDI+ canvas, drawing
 * helpers, colours, DPI, and the debug renderer used by tools/overlay_preview.
 */
#ifndef UI_INTERNAL_H
#define UI_INTERNAL_H

#include "platform/win32/ui.h"
#include "platform/win32/ui_gdip.h"

/* ---- Palette (ARGB without alpha; alpha is given per use) ---------------- */
#define UI_C_PANEL   0x111317u   /* near-black panel */
#define UI_C_RAISED  0x23262Cu   /* petals, cards */
#define UI_C_ACCENT  0x3D84E6u   /* calm blue */
#define UI_C_ACCENT2 0x8DB8F5u   /* light accent for text on dark */
#define UI_C_TEXT    0xF4F6F9u
#define UI_C_MUTED   0x9AA2AEu
#define UI_C_FAINT   0x5E6570u

#define UI_A_PANEL   226         /* about 88 % */

static inline ARGB ui_argb(unsigned a, DWORD rgb) { return ((ARGB)(a & 255) << 24) | (rgb & 0xFFFFFF); }

/* ---- Canvas: 32-bit premultiplied top-down DIB with a GDI+ graphics on it */
typedef struct {
    HDC         dc;
    HBITMAP     bmp, old;
    void       *bits;
    int         w, h;
    GpBitmap   *gbmp;
    GpGraphics *g;
} ui_canvas;

int  ui_canvas_init(ui_canvas *c, int w, int h);   /* reuses the buffer when the size matches */
void ui_canvas_free(ui_canvas *c);
void ui_canvas_clear(ui_canvas *c);
/* UpdateLayeredWindow with per-pixel alpha, times a global alpha (0..255). */
void ui_present(HWND hwnd, const ui_canvas *c, int x, int y, int alpha);

/* ---- Text and shapes ----------------------------------------------------- */
enum { UI_W_REGULAR, UI_W_SEMIBOLD, UI_W_BOLD };
enum { UI_AL_LEFT, UI_AL_CENTER, UI_AL_RIGHT };

void  ui_fill_round(GpGraphics *g, float x, float y, float w, float h, float r, ARGB c);
void  ui_stroke_round(GpGraphics *g, float x, float y, float w, float h, float r, float width, ARGB c);
void  ui_fill_circle(GpGraphics *g, float cx, float cy, float r, ARGB c);
void  ui_stroke_circle(GpGraphics *g, float cx, float cy, float r, float width, ARGB c);
void  ui_line(GpGraphics *g, float x1, float y1, float x2, float y2, float width, ARGB c);
void  ui_polyline(GpGraphics *g, const GpPointF *p, int n, float width, ARGB c);
void  ui_fill_poly(GpGraphics *g, const GpPointF *p, int n, ARGB c);
/* A dark translucent panel with a 1 px light border. */
void  ui_panel(GpGraphics *g, float x, float y, float w, float h, float r, float s);
/* Text vertically centred in the box; one line, ellipsis when too long
 * unless wrap is set (then up to as many lines as fit). */
void  ui_text(GpGraphics *g, const wchar_t *t, int len, float x, float y, float w, float h,
              float px, int weight, ARGB c, int align, int wrap);
float ui_text_width(GpGraphics *g, const wchar_t *t, int len, float px, int weight);
/* Code point to UTF-16; returns the number of units (0..2). */
int   ui_cp_to_utf16(unsigned cp, wchar_t out[3]);
/* UTF-8 to UTF-16 into a fixed buffer, always terminated. */
void  ui_utf8_to_w(const char *s, wchar_t *out, int cap);
/* Positional diamond glyph: four dots, the one at face `face` filled. */
void  ui_face_glyph(GpGraphics *g, float cx, float cy, float r, int face, ARGB on, ARGB off);

/* ---- Windows, monitors, DPI ---------------------------------------------- */
int   ui_register(const wchar_t *cls, WNDPROC proc);
HWND  ui_create_overlay(const wchar_t *cls);       /* hidden layered click-through popup */
void  ui_show_topmost(HWND hwnd);                  /* SW_SHOWNOACTIVATE and keep on top */
/* Shared handling for overlay windows: no activation, click-through. */
LRESULT ui_overlay_defproc(HWND h, UINT m, WPARAM wp, LPARAM lp);
float ui_monitor_scale(HMONITOR mon);              /* DPI / 96 */
HMONITOR ui_foreground_monitor(void);
void  ui_work_area(HMONITOR mon, RECT *r);
extern HINSTANCE ui_inst;
extern GpGraphics *ui_measure_g;                   /* for text measurement outside painting */

/* ---- Per overlay: size and paint (also used by the debug renderer) ------- */
void osk_layout_size(float s, int *w, int *h);
void osk_paint(ui_canvas *c, const osk_view *v, float s);

void radial_layout_size(float s, int *w, int *h);
void radial_paint(ui_canvas *c, const radial_item *items, int count, int selected, float s);

void toast_layout_size(const wchar_t *text, float s, int *w, int *h);
void toast_paint(ui_canvas *c, const wchar_t *text, float s);

void flash_paint(ui_canvas *c, float s);

void hint_layout_size(int held, const hint_item *items, int n, float s, int *w, int *h);
void hint_paint(ui_canvas *c, int held, const hint_item *items, int n, float s);

/* The guide fits itself into the work area (work_w x work_h pixels). */
void guide_layout_size(float s, int work_w, int work_h, int *w, int *h);
void guide_paint(ui_canvas *c, const guide_item *items, int n, float s, int work_w, int work_h);

typedef struct {
    const wchar_t *title;
    HICON          icon;
    int            thumb_w, thumb_h;   /* source size, used for the placeholder shape */
} ui_debug_card;
/* Paints the switcher into a GDI DC (w x h) with placeholders instead of
 * live thumbnails. */
void switcher_paint_debug(HDC dc, int w, int h, const ui_debug_card *cards, int n, int sel, float s);
void switcher_layout_debug(int n, float s, int mon_w, int mon_h, int *w, int *h);

/* Internal hooks between modules. */
int  osk_window_rect(RECT *r);     /* 1 and the keyboard's screen rect if shown */
int  ui_osk_init(void);  void ui_osk_shutdown(void);
int  ui_radial_init(void);  void ui_radial_shutdown(void);
int  ui_switcher_init(void);  void ui_switcher_shutdown(void);
int  ui_toast_init(void);  void ui_toast_shutdown(void);
int  ui_wins_init(void);  void ui_wins_shutdown(void);
int  ui_is_app_window(HWND w);   /* shown in the switcher and window switching */
void ui_bring_to_front(HWND w);  /* restore if minimised and activate */
int  ui_hint_init(void);  void ui_hint_shutdown(void);
int  ui_guide_init(void);  void ui_guide_shutdown(void);
int  ui_settings_init(void);  void ui_settings_shutdown(void);

/* ---- Debug rendering (tools/overlay_preview.c) --------------------------- */
enum { UI_DEBUG_OSK, UI_DEBUG_RADIAL, UI_DEBUG_TOAST, UI_DEBUG_FLASH, UI_DEBUG_SWITCHER, UI_DEBUG_HINT,
       UI_DEBUG_GUIDE, UI_DEBUG_SETTINGS };

typedef struct { int held; const hint_item *items; int count; } ui_debug_hint;
typedef struct { const radial_item *items; int count; int selected; } ui_debug_radial;
typedef struct { const ui_debug_card *cards; int count; int selected; } ui_debug_switcher;
typedef struct { const guide_item *items; int count; int work_w, work_h; } ui_debug_guide;

/* Settings window state for a debug render. modal: UI_DSET_*. focus: the
 * n-th item that can take focus (sidebar pages first, then the page, or the
 * dialog's items when one is open), -1 for none. w, h: client size in DIPs
 * (0: the default size). */
enum { UI_DSET_NONE, UI_DSET_PICKER, UI_DSET_KEYS, UI_DSET_APPS, UI_DSET_BUTTON, UI_DSET_CONFIRM };
typedef struct {
    const config *cfg;
    int page, profile, focus, modal, group, w, h;
} ui_debug_settings;
void settings_debug_size(const ui_debug_settings *d, float s, int *w, int *h);
void settings_debug_paint(ui_canvas *c, const ui_debug_settings *d, float s);

/* Renders what the overlay would show at scale s (DPI / 96) into a PNG.
 * arg: UI_DEBUG_OSK const osk_view *, UI_DEBUG_RADIAL const ui_debug_radial *,
 * UI_DEBUG_TOAST const wchar_t *, UI_DEBUG_FLASH NULL,
 * UI_DEBUG_SWITCHER const ui_debug_switcher *, UI_DEBUG_HINT const ui_debug_hint *,
 * UI_DEBUG_GUIDE const ui_debug_guide * (work area in pixels at scale s),
 * UI_DEBUG_SETTINGS const ui_debug_settings * (opaque; backdrop is ignored).
 * backdrop: 1 composites the overlay on a sample desktop (mixed bright and
 * dark areas) to judge contrast, 0 keeps the transparent pixels.
 * Returns 1 on success. */
int ui_debug_render_png(int which, const wchar_t *path, const void *arg, float s, int backdrop);

#endif
