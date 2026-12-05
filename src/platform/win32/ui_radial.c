/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Radial menu overlay: a ring of slices around the pointer, slot 0 up and
 * then clockwise. The centre says what releasing now would do.
 */
#include "platform/win32/ui_internal.h"
#include <math.h>
#include <string.h>

#define RADIAL_CLASS L"DosteerOverlayRadial"

#define OUTER_R  190.0f
#define INNER_R   80.0f
#define DISK_PAD   8.0f
#define CENTER_R  68.0f
#define SLICE_GAP  3.0f    /* half the gap between slices, DIP */
#define WIN_R    (OUTER_R + DISK_PAD + 2.0f)

static HWND      rad_hwnd;
static ui_canvas rad_cv;
static int       rad_shown;
static struct {
    radial_item items[RADIAL_MAX];
    int count, sel;
    float scale;
    int x, y;
} rad_last;

void radial_layout_size(float s, int *w, int *h)
{
    *w = *h = (int)ceilf(WIN_R * 2 * s);
}

static void slice(GpGraphics *g, float cx, float cy, float ro, float ri, float mid_deg, float half_deg,
                  float gap, ARGB fill, ARGB edge)
{
    const float rad2deg = 57.2957795f;
    float go = gap / ro * rad2deg, gi = gap / ri * rad2deg;
    float a0o = mid_deg - half_deg + go, swo = (half_deg - go) * 2;
    float a0i = mid_deg - half_deg + gi, swi = (half_deg - gi) * 2;
    GpPath *p = NULL;
    GpBrush *b = NULL;
    GpPen *pen = NULL;
    if (swo <= 0 || swi <= 0) return;
    if (GdipCreatePath(GP_FILL_WINDING, &p) != GP_OK) return;
    GdipAddPathArc(p, cx - ro, cy - ro, ro * 2, ro * 2, a0o, swo);
    GdipAddPathArc(p, cx - ri, cy - ri, ri * 2, ri * 2, a0i + swi, -swi);
    GdipClosePathFigure(p);
    if (GdipCreateSolidFill(fill, &b) == GP_OK) {
        GdipFillPath(g, b, p);
        GdipDeleteBrush(b);
    }
    if (edge && GdipCreatePen1(edge, 1.0f, GP_UNIT_WORLD, &pen) == GP_OK) {
        GdipDrawPath(g, pen, p);
        GdipDeletePen(pen);
    }
    GdipDeletePath(p);
}

void radial_paint(ui_canvas *c, const radial_item *items, int count, int selected, float s)
{
    GpGraphics *g = c->g;
    float cx = WIN_R * s, cy = WIN_R * s;
    float ro = OUTER_R * s, ri = INNER_R * s, step, half;
    int i;

    if (count > RADIAL_MAX) count = RADIAL_MAX;
    if (count < 0) count = 0;
    if (selected >= count) selected = -1;

    ui_fill_circle(g, cx, cy, ro + DISK_PAD * s, ui_argb(UI_A_PANEL, UI_C_PANEL));
    ui_stroke_circle(g, cx, cy, ro + DISK_PAD * s - 0.5f, 1.0f, ui_argb(40, 0xFFFFFF));
    if (count == 0) return;

    step = 360.0f / (float)count;
    half = step / 2;
    for (i = 0; i < count; i++) {
        float mid = -90.0f + step * (float)i;
        int on = i == selected;
        float rr = on ? ro + 4 * s : ro;
        slice(g, cx, cy, rr, ri, mid, half, SLICE_GAP * s,
              on ? ui_argb(255, UI_C_ACCENT) : ui_argb(230, UI_C_RAISED),
              on ? ui_argb(80, 0xFFFFFF) : ui_argb(22, 0xFFFFFF));
    }
    for (i = 0; i < count; i++) {
        float a = (float)i * step * 3.14159265f / 180.0f;
        float mr = (OUTER_R + INNER_R) / 2 * s;
        float lx = cx + sinf(a) * mr, ly = cy - cosf(a) * mr;
        float chord = 2 * mr * sinf(3.14159265f / (float)(count < 3 ? 3 : count)) - 14 * s;
        float bw = chord < 120 * s ? chord : 120 * s, bh = 58 * s;
        wchar_t t[RADIAL_LABEL_MAX + 1];
        int on = i == selected;
        if (bw > (OUTER_R - INNER_R - 10) * s * 1.25f) bw = (OUTER_R - INNER_R - 10) * s * 1.25f;
        ui_utf8_to_w(items[i].label, t, RADIAL_LABEL_MAX + 1);
        if (!t[0]) {
            ui_fill_circle(g, lx, ly, 2.5f * s, ui_argb(90, UI_C_TEXT));
            continue;
        }
        ui_text(g, t, -1, lx - bw / 2, ly - bh / 2, bw, bh, 16 * s, on ? UI_W_SEMIBOLD : UI_W_REGULAR,
                on ? ui_argb(255, 0xFFFFFF) : ui_argb(255, UI_C_TEXT), UI_AL_CENTER, 1);
    }

    /* centre */
    ui_fill_circle(g, cx, cy, CENTER_R * s, ui_argb(255, 0x17191D));
    ui_stroke_circle(g, cx, cy, CENTER_R * s - 0.5f, 1.0f,
                     selected >= 0 ? ui_argb(120, UI_C_ACCENT2) : ui_argb(30, 0xFFFFFF));
    if (selected >= 0) {
        float a = (float)selected * step * 3.14159265f / 180.0f;
        float pr = (CENTER_R + 5) * s;
        GpPointF p[3];
        float tx = sinf(a), ty = -cosf(a), w = 7 * s;
        wchar_t t[RADIAL_LABEL_MAX + 1];
        /* a small pointer on the centre's rim, facing the chosen slice */
        p[0].X = cx + tx * (pr + 6 * s); p[0].Y = cy + ty * (pr + 6 * s);
        p[1].X = cx + tx * pr - ty * w;  p[1].Y = cy + ty * pr + tx * w;
        p[2].X = cx + tx * pr + ty * w;  p[2].Y = cy + ty * pr - tx * w;
        ui_fill_poly(g, p, 3, ui_argb(255, UI_C_ACCENT2));
        ui_utf8_to_w(items[selected].label, t, RADIAL_LABEL_MAX + 1);
        ui_text(g, t, -1, cx - CENTER_R * s * 0.82f, cy - CENTER_R * s * 0.6f, CENTER_R * s * 1.64f,
                CENTER_R * s * 1.2f, 15 * s, UI_W_SEMIBOLD, ui_argb(255, UI_C_TEXT), UI_AL_CENTER, 1);
    } else {
        float u = 9 * s;
        ui_line(g, cx - u * 0.5f, cy - 12 * s - u * 0.5f, cx + u * 0.5f, cy - 12 * s + u * 0.5f, 2 * s,
                ui_argb(255, UI_C_MUTED));
        ui_line(g, cx - u * 0.5f, cy - 12 * s + u * 0.5f, cx + u * 0.5f, cy - 12 * s - u * 0.5f, 2 * s,
                ui_argb(255, UI_C_MUTED));
        ui_text(g, L"Cancel", -1, cx - 60 * s, cy - 2 * s, 120 * s, 28 * s, 15 * s, UI_W_REGULAR,
                ui_argb(255, UI_C_MUTED), UI_AL_CENTER, 0);
    }
}

static LRESULT CALLBACK radial_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    return ui_overlay_defproc(h, m, wp, lp);
}

int ui_radial_init(void)
{
    if (!ui_register(RADIAL_CLASS, radial_proc)) return 0;
    rad_hwnd = ui_create_overlay(RADIAL_CLASS);
    return rad_hwnd != NULL;
}

void ui_radial_shutdown(void)
{
    if (rad_hwnd) DestroyWindow(rad_hwnd);
    rad_hwnd = NULL;
    rad_shown = 0;
    ui_canvas_free(&rad_cv);
}

void radial_show(const radial_item *items, int count, int selected)
{
    POINT pt;
    HMONITOR mon;
    RECT wa;
    float s;
    int w, h, x, y;

    if (!rad_hwnd || !items) return;
    if (count > RADIAL_MAX) count = RADIAL_MAX;
    if (count < 0) count = 0;

    if (rad_shown) {
        /* Stay where it opened; only the selection changes while held. */
        if (selected == rad_last.sel && count == rad_last.count &&
            memcmp(items, rad_last.items, sizeof(radial_item) * (size_t)count) == 0)
            return;
        s = rad_last.scale;
        x = rad_last.x;
        y = rad_last.y;
    } else {
        GetCursorPos(&pt);
        mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        s = ui_monitor_scale(mon);
        ui_work_area(mon, &wa);
        radial_layout_size(s, &w, &h);
        if (h > wa.bottom - wa.top) {      /* tiny screens */
            s *= (float)(wa.bottom - wa.top) / (float)h;
            radial_layout_size(s, &w, &h);
        }
        x = pt.x - w / 2;
        y = pt.y - h / 2;
        if (x < wa.left) x = wa.left;
        if (y < wa.top) y = wa.top;
        if (x + w > wa.right) x = wa.right - w;
        if (y + h > wa.bottom) y = wa.bottom - h;
    }

    radial_layout_size(s, &w, &h);
    if (!ui_canvas_init(&rad_cv, w, h)) return;
    ui_canvas_clear(&rad_cv);
    radial_paint(&rad_cv, items, count, selected, s);
    ui_present(rad_hwnd, &rad_cv, x, y, 255);
    ui_show_topmost(rad_hwnd);

    memset(rad_last.items, 0, sizeof rad_last.items);
    memcpy(rad_last.items, items, sizeof(radial_item) * (size_t)count);
    rad_last.count = count;
    rad_last.sel = selected;
    rad_last.scale = s;
    rad_last.x = x;
    rad_last.y = y;
    rad_shown = 1;
}

void radial_hide(void)
{
    if (!rad_hwnd || !rad_shown) return;
    ShowWindow(rad_hwnd, SW_HIDE);
    rad_shown = 0;
}
