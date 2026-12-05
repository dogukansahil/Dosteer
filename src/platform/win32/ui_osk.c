/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Flower keyboard overlay. Eight round petals sit on a ring around a hub;
 * each petal holds its four characters in a small diamond whose corners
 * match the face button positions (north, east, south, west), so the shape
 * itself tells which button types which character.
 *
 * Layout in device independent pixels (multiplied by the scale):
 *
 *          [   suggestion bar   ]
 *   [layer]      ( flower )       [hints]
 */
#include "platform/win32/ui_internal.h"
#include <math.h>
#include <string.h>

#define OSK_CLASS L"DosteerOverlayKeyboard"

/* Geometry, DIP. */
#define RING_R     140.0f   /* centre to petal centre */
#define PETAL_R     46.0f
#define PETAL_HL_R  58.0f
#define HUB_R       64.0f
#define DISK_R     (RING_R + PETAL_HL_R + 12.0f)
#define SIDE_W     132.0f
#define SIDE_GAP    14.0f
#define SUGG_W     540.0f
#define SUGG_H      54.0f
#define SUGG_GAP    14.0f
#define PAD          2.0f
#define BOTTOM_MARGIN 20.0f

#define TOTAL_W (DISK_R * 2 + (SIDE_W + SIDE_GAP) * 2 + PAD * 2)
#define TOTAL_H (SUGG_H + SUGG_GAP + DISK_R * 2 + PAD * 2)

typedef struct {
    int      petal, layer, caps, symbols, password, sel, count;
    unsigned chars[FLOWER_PETALS][FLOWER_FACES];
    char     sugg[3][PREDICT_WORD_MAX];
    HMONITOR mon;
    float    scale;
} osk_state;

static HWND      osk_hwnd;
static ui_canvas osk_cv;
static osk_state osk_last;
static int       osk_shown;
static RECT      osk_rect;

static const float face_dx[4] = { 0, 1, 0, -1 };   /* FACE_NORTH, EAST, SOUTH, WEST */
static const float face_dy[4] = { -1, 0, 1, 0 };

void osk_layout_size(float s, int *w, int *h)
{
    *w = (int)ceilf(TOTAL_W * s);
    *h = (int)ceilf(TOTAL_H * s);
}

/* ---- Small shape icons for the hub (all of our own design) ---------------- */

static void icon_space(GpGraphics *g, float cx, float cy, float u, ARGB c)
{
    GpPointF p[4];
    p[0].X = cx - u;      p[0].Y = cy - u * 0.35f;
    p[1].X = cx - u;      p[1].Y = cy + u * 0.35f;
    p[2].X = cx + u;      p[2].Y = cy + u * 0.35f;
    p[3].X = cx + u;      p[3].Y = cy - u * 0.35f;
    ui_polyline(g, p, 4, u * 0.2f, c);
}

static void icon_backspace(GpGraphics *g, float cx, float cy, float u, ARGB c)
{
    GpPointF p[6];
    float t = u * 0.17f, x0 = cx - u * 1.05f, x1 = cx - u * 0.45f, x2 = cx + u, hh = u * 0.62f;
    p[0].X = x0; p[0].Y = cy;
    p[1].X = x1; p[1].Y = cy - hh;
    p[2].X = x2; p[2].Y = cy - hh;
    p[3].X = x2; p[3].Y = cy + hh;
    p[4].X = x1; p[4].Y = cy + hh;
    p[5].X = x0; p[5].Y = cy;
    ui_polyline(g, p, 6, t, c);
    {
        float mx = (x1 + x2) / 2 + u * 0.05f, k = u * 0.27f;
        ui_line(g, mx - k, cy - k, mx + k, cy + k, t, c);
        ui_line(g, mx - k, cy + k, mx + k, cy - k, t, c);
    }
}

static void icon_close(GpGraphics *g, float cx, float cy, float u, ARGB c)
{
    float k = u * 0.55f;
    ui_line(g, cx - k, cy - k, cx + k, cy + k, u * 0.2f, c);
    ui_line(g, cx - k, cy + k, cx + k, cy - k, u * 0.2f, c);
}

static void icon_dot(GpGraphics *g, float cx, float cy, float u, ARGB c)
{
    ui_fill_circle(g, cx, cy, u * 0.36f, c);
}

static void icon_lock(GpGraphics *g, float cx, float cy, float u, ARGB c)
{
    float bw = u * 1.5f, bh = u * 1.15f, t = u * 0.2f, r = u * 0.48f, top = cy - bh * 0.15f;
    GpPath *path = NULL;
    GpPen *pen = NULL;
    ui_fill_round(g, cx - bw / 2, top, bw, bh, u * 0.25f, c);
    /* shackle: two short legs and a half circle */
    ui_line(g, cx - r, top, cx - r, top - u * 0.35f, t, c);
    ui_line(g, cx + r, top, cx + r, top - u * 0.35f, t, c);
    if (GdipCreatePath(GP_FILL_ALTERNATE, &path) == GP_OK) {
        GdipAddPathArc(path, cx - r, top - u * 0.35f - r, r * 2, r * 2, 180, 180);
        if (GdipCreatePen1(c, t, GP_UNIT_WORLD, &pen) == GP_OK) {
            GdipDrawPath(g, pen, path);
            GdipDeletePen(pen);
        }
        GdipDeletePath(path);
    }
}

static void icon_caps(GpGraphics *g, float cx, float cy, float u, ARGB c, int filled)
{
    GpPointF p[8];
    float w = u * 0.9f, sw = u * 0.42f, top = cy - u * 0.95f, mid = cy - u * 0.05f, bot = cy + u * 0.45f;
    p[0].X = cx;      p[0].Y = top;
    p[1].X = cx + w;  p[1].Y = mid;
    p[2].X = cx + sw; p[2].Y = mid;
    p[3].X = cx + sw; p[3].Y = bot;
    p[4].X = cx - sw; p[4].Y = bot;
    p[5].X = cx - sw; p[5].Y = mid;
    p[6].X = cx - w;  p[6].Y = mid;
    p[7].X = cx;      p[7].Y = top;
    if (filled) ui_fill_poly(g, p, 7, c);
    else ui_polyline(g, p, 8, u * 0.16f, c);
    ui_line(g, cx - sw, cy + u * 0.85f, cx + sw, cy + u * 0.85f, u * 0.18f, c);
}

/* ---- Paint ------------------------------------------------------------------ */

static void draw_petal(GpGraphics *g, const flower *f, int i, float cx, float cy, float s, int any_hl)
{
    int hl = f->petal == i, face;
    float r = (hl ? PETAL_HL_R : PETAL_R) * s;
    float d = r * (hl ? 0.54f : 0.55f);
    float px = (hl ? 31.0f : 23.0f) * s;
    ARGB tc = hl ? ui_argb(255, 0xFFFFFF) : any_hl ? ui_argb(150, UI_C_TEXT) : ui_argb(255, UI_C_TEXT);

    if (hl) {
        ui_fill_circle(g, cx, cy, r + 5 * s, ui_argb(60, UI_C_ACCENT));
        ui_fill_circle(g, cx, cy, r, ui_argb(255, UI_C_ACCENT));
        ui_stroke_circle(g, cx, cy, r - 0.5f * s, 1.0f * s, ui_argb(70, 0xFFFFFF));
    } else {
        ui_fill_circle(g, cx, cy, r, ui_argb(any_hl ? 170 : 235, UI_C_RAISED));
        ui_stroke_circle(g, cx, cy, r - 0.5f, 1.0f, ui_argb(26, 0xFFFFFF));
    }
    for (face = 0; face < FLOWER_FACES; face++) {
        unsigned cp = flower_char(f, i, face);
        wchar_t t[3];
        float x = cx + face_dx[face] * d, y = cy + face_dy[face] * d;
        float box = px * 1.6f;
        if (hl) ui_fill_circle(g, x, y, px * 0.66f, ui_argb(42, 0xFFFFFF));
        if (!ui_cp_to_utf16(cp, t)) {
            ui_fill_circle(g, x, y, 1.6f * s, ui_argb(70, UI_C_TEXT));
            continue;
        }
        ui_text(g, t, -1, x - box / 2, y - box / 2, box, box, px,
                hl ? UI_W_SEMIBOLD : UI_W_SEMIBOLD, tc, UI_AL_CENTER, 0);
    }
}

static void draw_hub(GpGraphics *g, float cx, float cy, float s, int active)
{
    float r = HUB_R * s, d = 35 * s, u = 10.5f * s;
    ARGB c = active ? ui_argb(255, UI_C_TEXT) : ui_argb(120, UI_C_TEXT);
    ui_fill_circle(g, cx, cy, r, ui_argb(255, 0x1A1C21));
    ui_stroke_circle(g, cx, cy, r - 0.5f, 1.0f, active ? ui_argb(110, UI_C_ACCENT2) : ui_argb(26, 0xFFFFFF));
    icon_dot(g, cx, cy - d, u, c);
    icon_close(g, cx + d, cy, u * 0.95f, c);
    icon_space(g, cx, cy + d, u, c);
    icon_backspace(g, cx - d, cy, u, c);
}

static void draw_suggestions(GpGraphics *g, const osk_view *v, float x, float y, float s)
{
    float w = SUGG_W * s, h = SUGG_H * s, r = h / 2;
    int i, n = v->sugg ? v->sugg_count : 0;
    ui_panel(g, x, y, w, h, r, s);
    if (v->password) {
        const wchar_t *t = L"Password field: no suggestions";
        float tw = ui_text_width(g, t, -1, 17 * s, UI_W_REGULAR);
        float iw = 22 * s, total = iw + 10 * s + tw, x0 = x + (w - total) / 2;
        icon_lock(g, x0 + iw / 2, y + h / 2, 10 * s, ui_argb(255, UI_C_ACCENT2));
        ui_text(g, t, -1, x0 + iw + 10 * s, y, tw + 4 * s, h, 17 * s, UI_W_REGULAR,
                ui_argb(255, UI_C_MUTED), UI_AL_LEFT, 0);
        return;
    }
    if (n > 3) n = 3;
    if (n == 0) {
        ui_text(g, L"Suggestions appear as you type", -1, x, y, w, h, 16 * s, UI_W_REGULAR,
                ui_argb(255, UI_C_FAINT), UI_AL_CENTER, 0);
        return;
    }
    {
        float inset = 6 * s, sw = (w - inset * 2) / 3;
        for (i = 0; i < 3; i++) {
            float sx = x + inset + sw * (float)i;
            wchar_t t[PREDICT_WORD_MAX];
            if (i > 0 && i < n && i != v->sugg_sel && i - 1 != v->sugg_sel)
                ui_line(g, sx, y + h * 0.3f, sx, y + h * 0.7f, 1.0f, ui_argb(40, 0xFFFFFF));
            if (i >= n) continue;
            if (i == v->sugg_sel)
                ui_fill_round(g, sx + 2 * s, y + inset, sw - 4 * s, h - inset * 2, (h - inset * 2) / 2,
                              ui_argb(255, UI_C_ACCENT));
            ui_utf8_to_w(v->sugg[i], t, PREDICT_WORD_MAX);
            ui_text(g, t, -1, sx + 14 * s, y, sw - 28 * s, h, 20 * s,
                    i == v->sugg_sel ? UI_W_SEMIBOLD : UI_W_REGULAR,
                    i == v->sugg_sel ? ui_argb(255, 0xFFFFFF) : ui_argb(255, UI_C_TEXT), UI_AL_CENTER, 0);
        }
    }
}

static void draw_layer_panel(GpGraphics *g, const flower *f, float x, float y, float s)
{
    static const wchar_t *names[3] = { L"abc", L"ABC", L"?123" };
    float w = SIDE_W * s, rowh = 34 * s, pad = 8 * s;
    float h = pad * 2 + rowh * 3 + 10 * s + 1 * s + 10 * s + rowh;
    int i;
    ui_panel(g, x, y, w, h, 18 * s, s);
    for (i = 0; i < 3; i++) {
        float ry = y + pad + rowh * (float)i;
        int on = f->layer == i;
        if (on) ui_fill_round(g, x + pad, ry + 2 * s, w - pad * 2, rowh - 4 * s, (rowh - 4 * s) / 2,
                              ui_argb(255, UI_C_ACCENT));
        ui_text(g, names[i], -1, x + pad, ry, w - pad * 2, rowh, 17 * s, on ? UI_W_SEMIBOLD : UI_W_REGULAR,
                on ? ui_argb(255, 0xFFFFFF) : ui_argb(255, UI_C_MUTED), UI_AL_CENTER, 0);
    }
    {
        float ly = y + pad + rowh * 3 + 10 * s;
        float cy = ly + 1 * s + 10 * s;
        ARGB c = f->caps_lock ? ui_argb(255, UI_C_ACCENT2) : ui_argb(255, UI_C_FAINT);
        ui_line(g, x + pad * 2, ly, x + w - pad * 2, ly, 1.0f, ui_argb(34, 0xFFFFFF));
        icon_caps(g, x + pad + 22 * s, cy + rowh / 2, 9 * s, c, f->caps_lock);
        ui_text(g, f->caps_lock ? L"Caps on" : L"Caps", -1, x + pad + 40 * s, cy, w - pad * 2 - 40 * s, rowh,
                16 * s, f->caps_lock ? UI_W_SEMIBOLD : UI_W_REGULAR, c, UI_AL_LEFT, 0);
    }
}

static void keycap(GpGraphics *g, const wchar_t *name, float x, float cy, float s)
{
    float w = 34 * s, h = 22 * s;
    ui_stroke_round(g, x + 0.5f, cy - h / 2, w, h, 6 * s, 1.2f * s, ui_argb(120, UI_C_MUTED));
    ui_text(g, name, -1, x, cy - h / 2, w + 1, h, 12.5f * s, UI_W_SEMIBOLD, ui_argb(255, UI_C_MUTED),
            UI_AL_CENTER, 0);
}

static void draw_hint_panel(GpGraphics *g, const flower *f, float x, float y, float s)
{
    const wchar_t *keys[4] = { L"LB", L"RB", L"LT", L"\x25B8" };
    const wchar_t *what[4];
    float w = SIDE_W * s, rowh = 34 * s, pad = 8 * s;
    float h = pad * 2 + rowh * 4;
    int i;
    what[0] = f->layer == FLOWER_SYMBOLS ? L"letters" : L"symbols";
    what[1] = L"accept";
    what[2] = L"shift";
    what[3] = L"enter";
    keys[3] = L"start";
    ui_panel(g, x, y, w, h, 18 * s, s);
    for (i = 0; i < 4; i++) {
        float ry = y + pad + rowh * (float)i, cy = ry + rowh / 2;
        if (i == 3) {
            /* the start button has no letters; a small pill shape stands for it */
            float pw = 34 * s, ph = 22 * s;
            ui_stroke_round(g, x + pad + 4 * s + 0.5f, cy - ph / 2, pw, ph, ph / 2, 1.2f * s,
                            ui_argb(120, UI_C_MUTED));
            ui_line(g, x + pad + 4 * s + pw * 0.33f, cy, x + pad + 4 * s + pw * 0.67f, cy, 2.0f * s,
                    ui_argb(200, UI_C_MUTED));
        } else {
            keycap(g, keys[i], x + pad + 4 * s, cy, s);
        }
        ui_text(g, what[i], -1, x + pad + 46 * s, ry, w - pad * 2 - 46 * s, rowh, 16 * s, UI_W_REGULAR,
                ui_argb(255, UI_C_TEXT), UI_AL_LEFT, 0);
    }
}

void osk_paint(ui_canvas *c, const osk_view *v, float s)
{
    GpGraphics *g = c->g;
    const flower *f = v->fl;
    float W = TOTAL_W * s;
    float cx = W / 2, cy = (PAD + SUGG_H + SUGG_GAP + DISK_R) * s;
    float dr = DISK_R * s;
    int i, any = f && f->petal >= 0 && f->petal < FLOWER_PETALS;

    draw_suggestions(g, v, cx - SUGG_W * s / 2, PAD * s, s);
    if (!f) return;

    /* the flower disk */
    ui_fill_circle(g, cx, cy, dr, ui_argb(UI_A_PANEL, UI_C_PANEL));
    ui_stroke_circle(g, cx, cy, dr - 0.5f, 1.0f, ui_argb(40, 0xFFFFFF));
    ui_stroke_circle(g, cx, cy, RING_R * s, 1.0f, ui_argb(18, 0xFFFFFF));

    for (i = 0; i < FLOWER_PETALS; i++) {
        float a = (float)i * 3.14159265f / 4.0f;
        if (i == f->petal) continue;
        draw_petal(g, f, i, cx + sinf(a) * RING_R * s, cy - cosf(a) * RING_R * s, s, any);
    }
    draw_hub(g, cx, cy, s, !any);
    if (any) {
        float a = (float)f->petal * 3.14159265f / 4.0f;
        /* a soft spoke from hub to the picked petal */
        ui_line(g, cx + sinf(a) * HUB_R * s, cy - cosf(a) * HUB_R * s,
                cx + sinf(a) * (RING_R - PETAL_HL_R) * s, cy - cosf(a) * (RING_R - PETAL_HL_R) * s,
                3.0f * s, ui_argb(150, UI_C_ACCENT));
        draw_petal(g, f, f->petal, cx + sinf(a) * RING_R * s, cy - cosf(a) * RING_R * s, s, any);
    }

    {
        float sy = cy + dr - (34 * 3 + 16 + 21 + 34) * s - 16 * s;
        draw_layer_panel(g, f, cx - dr - SIDE_GAP * s - SIDE_W * s, sy, s);
        draw_hint_panel(g, f, cx + dr + SIDE_GAP * s, cy + dr - (34 * 4 + 16) * s - 16 * s, s);
    }
}

/* ---- Window ----------------------------------------------------------------- */

static LRESULT CALLBACK osk_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    return ui_overlay_defproc(h, m, wp, lp);
}

int ui_osk_init(void)
{
    if (!ui_register(OSK_CLASS, osk_proc)) return 0;
    osk_hwnd = ui_create_overlay(OSK_CLASS);
    return osk_hwnd != NULL;
}

void ui_osk_shutdown(void)
{
    if (osk_hwnd) DestroyWindow(osk_hwnd);
    osk_hwnd = NULL;
    osk_shown = 0;
    ui_canvas_free(&osk_cv);
}

static void capture_state(osk_state *st, const osk_view *v, HMONITOR mon, float scale)
{
    int i, j;
    memset(st, 0, sizeof *st);
    st->petal = v->fl ? v->fl->petal : -2;
    st->layer = v->fl ? v->fl->layer : -1;
    st->caps = v->fl ? v->fl->caps_lock : 0;
    st->symbols = v->fl ? v->fl->symbols : 0;
    st->password = v->password;
    st->sel = v->sugg_sel;
    st->count = v->sugg ? v->sugg_count : 0;
    if (st->count > 3) st->count = 3;
    if (st->count < 0) st->count = 0;
    if (v->fl)
        for (i = 0; i < FLOWER_PETALS; i++)
            for (j = 0; j < FLOWER_FACES; j++) st->chars[i][j] = flower_char(v->fl, i, j);
    for (i = 0; i < st->count; i++) {
        memcpy(st->sugg[i], v->sugg[i], PREDICT_WORD_MAX);
        st->sugg[i][PREDICT_WORD_MAX - 1] = 0;
    }
    st->mon = mon;
    st->scale = scale;
}

void osk_show(const osk_view *v)
{
    HMONITOR mon;
    MONITORINFO mi;
    osk_state st;
    float s, smax;
    int w, h, x, y;

    if (!osk_hwnd || !v) return;
    mon = ui_foreground_monitor();
    /* Keep the keyboard where it is while it is shown, unless the user
     * moved to an app on another monitor. */
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(mon, &mi)) return;
    s = ui_monitor_scale(mon);
    smax = 0.40f * (float)(mi.rcMonitor.bottom - mi.rcMonitor.top) / TOTAL_H;
    if (s > smax) s = smax;

    capture_state(&st, v, mon, s);
    if (osk_shown && memcmp(&st, &osk_last, sizeof st) == 0) return;
    osk_last = st;

    osk_layout_size(s, &w, &h);
    if (!ui_canvas_init(&osk_cv, w, h)) return;
    ui_canvas_clear(&osk_cv);
    osk_paint(&osk_cv, v, s);

    x = (mi.rcWork.left + mi.rcWork.right - w) / 2;
    y = mi.rcWork.bottom - h - (int)(BOTTOM_MARGIN * s);
    ui_present(osk_hwnd, &osk_cv, x, y, 255);
    SetRect(&osk_rect, x, y, x + w, y + h);
    ui_show_topmost(osk_hwnd);
    osk_shown = 1;
}

void osk_hide(void)
{
    if (!osk_hwnd || !osk_shown) return;
    ShowWindow(osk_hwnd, SW_HIDE);
    osk_shown = 0;
}

int osk_visible(void)
{
    return osk_shown;
}

int osk_window_rect(RECT *r)
{
    if (!osk_shown) return 0;
    *r = osk_rect;
    return 1;
}
