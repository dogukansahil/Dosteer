/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Layer hint: a panel that lists what every button does while a layer button
 * (back, lb, rb, ...) is held. Layered, click-through, never takes focus. It
 * sits at the bottom centre above the toast and fades with a timer on its
 * own window by changing the global alpha passed to UpdateLayeredWindow;
 * the bitmap is painted only when the content changes.
 *
 * Buttons are drawn by position only: a plus shape for the d-pad, the
 * four-dot diamond for the face buttons, and a plain text chip for the rest.
 */
#include "platform/win32/ui_internal.h"
#include <math.h>
#include <string.h>

#define HINT_CLASS   L"DosteerOverlayHint"
#define TIMER_ID     1
#define TIMER_MS    15

#define HINT_PAD       22.0f   /* panel inner padding */
#define HINT_HEAD_H    36.0f   /* header row height */
#define HINT_HEAD_GAP  14.0f   /* below the header line */
#define HINT_ROW_H     38.0f
#define HINT_GLYPH     28.0f
#define HINT_GAP       12.0f   /* glyph to label */
#define HINT_COLGAP    44.0f
#define HINT_LABEL_PX  19.0f
#define HINT_CHIP_PX   16.0f
#define HINT_CHIP_H    26.0f
#define HINT_MAX_ROWS   8      /* rows per column before wrapping */
#define HINT_MAX_COLS   8
#define HINT_BOTTOM    (72.0f + 50.0f + 14.0f)   /* above the toast */
#define HINT_FADE_IN   100
#define HINT_FADE_OUT   80

enum { G_DPAD, G_FACE, G_OTHER };

typedef struct {
    int     btn;
    int     grp;
    wchar_t label[HINT_LABEL_MAX];
    float   lw;            /* label width */
} hint_row;

typedef struct {
    float x;               /* left edge of the column */
    float glyph_w;
    float text_w;
    int   first, count;
} hint_col;

typedef struct {
    hint_row rows[PAD_BUTTON_COUNT];
    int      nrows;
    hint_col cols[HINT_MAX_COLS];
    int      ncols;
    int      maxrows;
    float    head_chip_w, head_w;
    wchar_t  held_name[16];
    float    w, h;
} hint_lay;

static const int dpad_order[4]  = { PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT };
static const int face_order[4]  = { PAD_NORTH, PAD_EAST, PAD_SOUTH, PAD_WEST };
static const int other_order[8] = { PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_START, PAD_LSTICK, PAD_RSTICK, PAD_BACK };

static HWND      hint_hwnd;
static ui_canvas hint_cv;
static DWORD     hint_t0;
static int       hint_state;          /* 0 hidden, 1 shown or fading in, 2 fading out */
static int       hint_x, hint_y;
static int       hint_held, hint_n;
static HMONITOR  hint_mon;            /* monitor of the last layout */
static hint_item hint_items[PAD_BUTTON_COUNT];
static float     hint_scale;

/* Positional names only (never maker letters, colours or symbols). */
static const wchar_t *button_name(int b)
{
    switch (b) {
    case PAD_SOUTH:  return L"south";
    case PAD_EAST:   return L"east";
    case PAD_WEST:   return L"west";
    case PAD_NORTH:  return L"north";
    case PAD_LB:     return L"lb";
    case PAD_RB:     return L"rb";
    case PAD_LT:     return L"lt";
    case PAD_RT:     return L"rt";
    case PAD_BACK:   return L"back";
    case PAD_START:  return L"start";
    case PAD_LSTICK: return L"lstick";
    case PAD_RSTICK: return L"rstick";
    case PAD_UP:     return L"up";
    case PAD_DOWN:   return L"down";
    case PAD_LEFT:   return L"left";
    case PAD_RIGHT:  return L"right";
    default:         return L"?";
    }
}

static float chip_width(const wchar_t *name, float s)
{
    return ui_text_width(NULL, name, -1, HINT_CHIP_PX * s, UI_W_SEMIBOLD) + 18.0f * s;
}

static void add_rows(hint_lay *L, const hint_item *items, int n, int held, const int *order, int cnt,
                     int grp, float s)
{
    int i, k;
    for (i = 0; i < cnt; i++) {
        for (k = 0; k < n; k++) {
            hint_row *r;
            if (items[k].button != order[i] || order[i] == held || !items[k].label[0]) continue;
            if (L->nrows >= PAD_BUTTON_COUNT) return;
            r = &L->rows[L->nrows++];
            r->btn = order[i];
            r->grp = grp;
            ui_utf8_to_w(items[k].label, r->label, HINT_LABEL_MAX);
            r->lw = ui_text_width(NULL, r->label, -1, HINT_LABEL_PX * s, UI_W_REGULAR) + 6.0f * s;
            break;
        }
    }
}

static void hint_calc(hint_lay *L, int held, const hint_item *items, int n, float s)
{
    float x, pad = HINT_PAD * s, colgap = HINT_COLGAP * s;
    int i, grp, start;

    memset(L, 0, sizeof *L);
    if (n > PAD_BUTTON_COUNT) n = PAD_BUTTON_COUNT;
    if (n < 0) n = 0;
    add_rows(L, items, n, held, dpad_order, 4, G_DPAD, s);
    add_rows(L, items, n, held, face_order, 4, G_FACE, s);
    add_rows(L, items, n, held, other_order, 8, G_OTHER, s);

    /* Columns: one per group, split every HINT_MAX_ROWS rows. */
    i = 0;
    while (i < L->nrows && L->ncols < HINT_MAX_COLS) {
        hint_col *c = &L->cols[L->ncols];
        grp = L->rows[i].grp;
        start = i;
        c->glyph_w = HINT_GLYPH * s;
        while (i < L->nrows && L->rows[i].grp == grp && i - start < HINT_MAX_ROWS) {
            if (L->rows[i].lw > c->text_w) c->text_w = L->rows[i].lw;
            if (grp == G_OTHER) {
                float cw = chip_width(button_name(L->rows[i].btn), s);
                if (cw > c->glyph_w) c->glyph_w = cw;
            }
            i++;
        }
        c->first = start;
        c->count = i - start;
        if (c->count > L->maxrows) L->maxrows = c->count;
        L->ncols++;
    }

    x = pad;
    for (i = 0; i < L->ncols; i++) {
        hint_col *c = &L->cols[i];
        c->x = x;
        x += c->glyph_w + HINT_GAP * s + c->text_w + colgap;
    }
    if (L->ncols) x -= colgap;
    else x += 0;

    lstrcpynW(L->held_name, button_name(held), 16);
    L->head_chip_w = chip_width(L->held_name, s);
    L->head_w = L->head_chip_w + 12.0f * s + ui_text_width(NULL, L"held", -1, HINT_LABEL_PX * s, UI_W_REGULAR);

    L->w = x + pad;
    if (L->head_w + pad * 2 > L->w) L->w = L->head_w + pad * 2;
    L->h = pad + HINT_HEAD_H * s + HINT_HEAD_GAP * s + (float)L->maxrows * HINT_ROW_H * s + pad - 4.0f * s;
    if (!L->maxrows) L->h = pad * 2 + HINT_HEAD_H * s;
}

void hint_layout_size(int held, const hint_item *items, int n, float s, int *w, int *h)
{
    hint_lay L;
    hint_calc(&L, held, items, n, s);
    *w = (int)ceilf(L.w) + 1;
    *h = (int)ceilf(L.h) + 1;
}

/* A small plus shape with one arm lit. */
static void dpad_glyph(GpGraphics *g, float cx, float cy, float size, int dir, float s)
{
    float t = size / 3.0f, r = 2.5f * s, hs = size / 2;
    ARGB base = ui_argb(255, 0x505661), on = ui_argb(255, UI_C_ACCENT2);
    ui_fill_round(g, cx - hs, cy - t / 2, size, t, r, base);
    ui_fill_round(g, cx - t / 2, cy - hs, t, size, r, base);
    switch (dir) {
    case PAD_UP:    ui_fill_round(g, cx - t / 2, cy - hs, t, hs, r, on); break;
    case PAD_DOWN:  ui_fill_round(g, cx - t / 2, cy, t, hs, r, on); break;
    case PAD_LEFT:  ui_fill_round(g, cx - hs, cy - t / 2, hs, t, r, on); break;
    case PAD_RIGHT: ui_fill_round(g, cx, cy - t / 2, hs, t, r, on); break;
    default: break;
    }
}

static void chip(GpGraphics *g, const wchar_t *name, float x, float cy, float w, float s, ARGB fill, ARGB text)
{
    float h = HINT_CHIP_H * s;
    ui_fill_round(g, x, cy - h / 2, w, h, h / 2, fill);
    ui_text(g, name, -1, x, cy - h / 2, w, h, HINT_CHIP_PX * s, UI_W_SEMIBOLD, text, UI_AL_CENTER, 0);
}

void hint_paint(ui_canvas *c, int held, const hint_item *items, int n, float s)
{
    GpGraphics *g = c->g;
    hint_lay L;
    float pad = HINT_PAD * s, w = (float)c->w - 1.0f, h = (float)c->h - 1.0f;
    float hy, ry0;
    int i, k;

    hint_calc(&L, held, items, n, s);
    ui_panel(g, 0, 0, w, h, 18.0f * s, s);

    /* header: [held button] held */
    hy = pad + HINT_HEAD_H * s / 2;
    chip(g, L.held_name, pad, hy, L.head_chip_w, s, ui_argb(255, UI_C_ACCENT), ui_argb(255, UI_C_TEXT));
    ui_text(g, L"held", -1, pad + L.head_chip_w + 12.0f * s, hy - HINT_ROW_H * s / 2,
            L.head_w - L.head_chip_w - 12.0f * s + 6.0f * s, HINT_ROW_H * s, HINT_LABEL_PX * s,
            UI_W_REGULAR, ui_argb(255, UI_C_MUTED), UI_AL_LEFT, 0);
    if (L.nrows) {
        float ly = pad + HINT_HEAD_H * s + 4.0f * s;
        ui_line(g, pad, ly, w - pad, ly, 1.0f, ui_argb(40, 0xFFFFFF));
    }

    ry0 = pad + HINT_HEAD_H * s + HINT_HEAD_GAP * s;
    for (k = 0; k < L.ncols; k++) {
        const hint_col *col = &L.cols[k];
        for (i = 0; i < col->count; i++) {
            const hint_row *r = &L.rows[col->first + i];
            float cy = ry0 + ((float)i + 0.5f) * HINT_ROW_H * s;
            float gx = col->x + col->glyph_w / 2;
            float tx = col->x + col->glyph_w + HINT_GAP * s;
            switch (r->grp) {
            case G_DPAD:
                dpad_glyph(g, gx, cy, HINT_GLYPH * s * 0.92f, r->btn, s);
                break;
            case G_FACE: {
                int face = r->btn == PAD_NORTH ? 0 : r->btn == PAD_EAST ? 1 : r->btn == PAD_SOUTH ? 2 : 3;
                ui_face_glyph(g, gx, cy, HINT_GLYPH * s / 2, face, ui_argb(255, UI_C_ACCENT2),
                              ui_argb(255, UI_C_FAINT));
                break;
            }
            default: {
                const wchar_t *nm = button_name(r->btn);
                float cw = chip_width(nm, s);
                chip(g, nm, col->x, cy, cw, s, ui_argb(255, UI_C_RAISED), ui_argb(255, UI_C_TEXT));
                break;
            }
            }
            ui_text(g, r->label, -1, tx, cy - HINT_ROW_H * s / 2, col->text_w, HINT_ROW_H * s,
                    HINT_LABEL_PX * s, UI_W_REGULAR, ui_argb(255, UI_C_TEXT), UI_AL_LEFT, 0);
        }
    }
}

/* ---- Window ------------------------------------------------------------------ */

static int hint_alpha(DWORD now)
{
    int t = (int)(now - hint_t0);
    if (hint_state == 2) {
        if (t >= HINT_FADE_OUT) return -1;
        return 255 - 255 * t / HINT_FADE_OUT;
    }
    if (t >= HINT_FADE_IN) return 255;
    return 255 * t / HINT_FADE_IN;
}

static LRESULT CALLBACK hint_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_TIMER && wp == TIMER_ID) {
        int a = hint_alpha(GetTickCount());
        if (a < 0) {
            KillTimer(h, TIMER_ID);
            ShowWindow(h, SW_HIDE);
            hint_state = 0;
        } else {
            ui_present(h, &hint_cv, hint_x, hint_y, a);
            if (a >= 255 && hint_state == 1) KillTimer(h, TIMER_ID);
        }
        return 0;
    }
    return ui_overlay_defproc(h, m, wp, lp);
}

void hint_show(int held, const hint_item *items, int n)
{
    HMONITOR mon;
    MONITORINFO mi;
    RECT kb;
    float s;
    int w, h, x, y, same;

    if (!hint_hwnd) return;
    if (!items || n <= 0) { hint_hide(); return; }
    if (n > PAD_BUTTON_COUNT) n = PAD_BUTTON_COUNT;

    mon = ui_foreground_monitor();
    /* Called every tick while the layer is held: nothing changed, nothing to do. */
    if (hint_state == 1 && mon == hint_mon && hint_held == held && hint_n == n &&
        memcmp(hint_items, items, (size_t)n * sizeof *items) == 0 &&
        !osk_window_rect(&kb))
        return;
    hint_mon = mon;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(mon, &mi)) return;
    s = ui_monitor_scale(mon);

    hint_layout_size(held, items, n, s, &w, &h);
    x = (mi.rcWork.left + mi.rcWork.right - w) / 2;
    y = mi.rcWork.bottom - h - (int)(HINT_BOTTOM * s);
    /* Do not cover the keyboard: sit just above it instead. */
    if (osk_window_rect(&kb) && kb.left < x + w && kb.right > x && kb.top < y + h && kb.bottom > y)
        y = kb.top - h - (int)(12 * s);

    same = hint_state == 1 && hint_held == held && hint_n == n && hint_scale == s &&
           memcmp(hint_items, items, (size_t)n * sizeof *items) == 0;
    if (same && x == hint_x && y == hint_y) return;

    if (!same) {
        if (!ui_canvas_init(&hint_cv, w, h)) return;
        ui_canvas_clear(&hint_cv);
        hint_paint(&hint_cv, held, items, n, s);
        hint_held = held;
        hint_n = n;
        hint_scale = s;
        memcpy(hint_items, items, (size_t)n * sizeof *items);
    }
    hint_x = x;
    hint_y = y;

    if (hint_state == 0) {
        hint_t0 = GetTickCount();
        hint_state = 1;
        ui_present(hint_hwnd, &hint_cv, hint_x, hint_y, 0);
        ui_show_topmost(hint_hwnd);
        SetTimer(hint_hwnd, TIMER_ID, TIMER_MS, NULL);
    } else {
        if (hint_state == 2) {              /* shown again during the fade out: back to full */
            hint_state = 1;
            hint_t0 = GetTickCount() - HINT_FADE_IN;
        }
        ui_present(hint_hwnd, &hint_cv, hint_x, hint_y, hint_alpha(GetTickCount()));
        ui_show_topmost(hint_hwnd);
        SetTimer(hint_hwnd, TIMER_ID, TIMER_MS, NULL);
    }
}

void hint_hide(void)
{
    if (!hint_hwnd || hint_state != 1) return;
    hint_state = 2;
    hint_t0 = GetTickCount();
    SetTimer(hint_hwnd, TIMER_ID, TIMER_MS, NULL);
}

int ui_hint_init(void)
{
    if (!ui_register(HINT_CLASS, hint_proc)) return 0;
    hint_hwnd = ui_create_overlay(HINT_CLASS);
    return hint_hwnd != NULL;
}

void ui_hint_shutdown(void)
{
    if (hint_hwnd) DestroyWindow(hint_hwnd);
    hint_hwnd = NULL;
    hint_state = 0;
    ui_canvas_free(&hint_cv);
}
