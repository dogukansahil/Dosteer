/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Overlay plumbing: GDI+ start-up, the premultiplied canvas, drawing
 * helpers, monitor and DPI queries, ui_init / ui_shutdown and the PNG debug
 * renderer.
 */
#include "platform/win32/ui_internal.h"
#include <shellscalingapi.h>
#include <math.h>
#include <string.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shcore.lib")

HINSTANCE   ui_inst;
GpGraphics *ui_measure_g;

static ULONG_PTR       gdip_token;
static GpFontFamily   *fam_regular, *fam_semibold;
static GpStringFormat *fmt_line, *fmt_wrap;
static ui_canvas       measure_canvas;

/* ---- Canvas ---------------------------------------------------------------- */

int ui_canvas_init(ui_canvas *c, int w, int h)
{
    BITMAPINFO bi;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (c->dc && c->w == w && c->h == h) return 1;
    ui_canvas_free(c);

    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;            /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    c->dc = CreateCompatibleDC(NULL);
    if (!c->dc) return 0;
    c->bmp = CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS, &c->bits, NULL, 0);
    if (!c->bmp) { DeleteDC(c->dc); c->dc = NULL; return 0; }
    c->old = (HBITMAP)SelectObject(c->dc, c->bmp);
    c->w = w;
    c->h = h;
    /* GDI+ draws straight into the DIB bits: premultiplied BGRA is exactly
     * what UpdateLayeredWindow wants with AC_SRC_ALPHA. */
    if (GdipCreateBitmapFromScan0(w, h, w * 4, GP_PIXEL_32BPP_PARGB, (BYTE *)c->bits, &c->gbmp) != GP_OK ||
        GdipGetImageGraphicsContext(c->gbmp, &c->g) != GP_OK) {
        ui_canvas_free(c);
        return 0;
    }
    GdipSetSmoothingMode(c->g, GP_SMOOTH_ANTIALIAS);
    GdipSetPixelOffsetMode(c->g, GP_PIXOFF_HALF);
    GdipSetCompositingQuality(c->g, GP_COMPOSITE_DEFAULT);
    GdipSetInterpolationMode(c->g, GP_INTERP_HIGHQ_BICUBIC);
    /* Grayscale antialiasing: ClearType needs an opaque background. */
    GdipSetTextRenderingHint(c->g, GP_TEXT_ANTIALIAS_GRID);
    return 1;
}

void ui_canvas_free(ui_canvas *c)
{
    if (c->g) GdipDeleteGraphics(c->g);
    if (c->gbmp) GdipDisposeImage(c->gbmp);
    if (c->dc) {
        if (c->old) SelectObject(c->dc, c->old);
        DeleteDC(c->dc);
    }
    if (c->bmp) DeleteObject(c->bmp);
    memset(c, 0, sizeof *c);
}

void ui_canvas_clear(ui_canvas *c)
{
    if (c->bits) memset(c->bits, 0, (size_t)c->w * (size_t)c->h * 4);
}

void ui_present(HWND hwnd, const ui_canvas *c, int x, int y, int alpha)
{
    POINT dst = { x, y }, src = { 0, 0 };
    SIZE sz = { c->w, c->h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    if (!c->dc) return;
    if (alpha < 0) alpha = 0;
    if (alpha > 255) alpha = 255;
    bf.SourceConstantAlpha = (BYTE)alpha;
    GdipFlush(c->g, 1);
    GdiFlush();
    UpdateLayeredWindow(hwnd, NULL, &dst, &sz, c->dc, &src, 0, &bf, ULW_ALPHA);
}

/* ---- Shapes ---------------------------------------------------------------- */

static GpPath *round_path(float x, float y, float w, float h, float r)
{
    GpPath *p = NULL;
    float d;
    if (GdipCreatePath(GP_FILL_WINDING, &p) != GP_OK) return NULL;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 0.5f) {
        GdipAddPathLine(p, x, y, x + w, y);
        GdipAddPathLine(p, x + w, y, x + w, y + h);
        GdipAddPathLine(p, x + w, y + h, x, y + h);
    } else {
        d = r * 2;
        GdipAddPathArc(p, x, y, d, d, 180, 90);
        GdipAddPathArc(p, x + w - d, y, d, d, 270, 90);
        GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0, 90);
        GdipAddPathArc(p, x, y + h - d, d, d, 90, 90);
    }
    GdipClosePathFigure(p);
    return p;
}

void ui_fill_round(GpGraphics *g, float x, float y, float w, float h, float r, ARGB c)
{
    GpPath *p = round_path(x, y, w, h, r);
    GpBrush *b = NULL;
    if (!p) return;
    if (GdipCreateSolidFill(c, &b) == GP_OK) {
        GdipFillPath(g, b, p);
        GdipDeleteBrush(b);
    }
    GdipDeletePath(p);
}

void ui_stroke_round(GpGraphics *g, float x, float y, float w, float h, float r, float width, ARGB c)
{
    GpPath *p = round_path(x, y, w, h, r);
    GpPen *pen = NULL;
    if (!p) return;
    if (GdipCreatePen1(c, width, GP_UNIT_WORLD, &pen) == GP_OK) {
        GdipDrawPath(g, pen, p);
        GdipDeletePen(pen);
    }
    GdipDeletePath(p);
}

void ui_fill_circle(GpGraphics *g, float cx, float cy, float r, ARGB c)
{
    GpBrush *b = NULL;
    if (GdipCreateSolidFill(c, &b) != GP_OK) return;
    GdipFillEllipse(g, b, cx - r, cy - r, r * 2, r * 2);
    GdipDeleteBrush(b);
}

void ui_stroke_circle(GpGraphics *g, float cx, float cy, float r, float width, ARGB c)
{
    GpPen *pen = NULL;
    if (GdipCreatePen1(c, width, GP_UNIT_WORLD, &pen) != GP_OK) return;
    GdipDrawEllipse(g, pen, cx - r, cy - r, r * 2, r * 2);
    GdipDeletePen(pen);
}

static GpPen *round_pen(float width, ARGB c)
{
    GpPen *pen = NULL;
    if (GdipCreatePen1(c, width, GP_UNIT_WORLD, &pen) != GP_OK) return NULL;
    GdipSetPenStartCap(pen, GP_CAP_ROUND);
    GdipSetPenEndCap(pen, GP_CAP_ROUND);
    GdipSetPenLineJoin(pen, GP_JOIN_ROUND);
    return pen;
}

void ui_line(GpGraphics *g, float x1, float y1, float x2, float y2, float width, ARGB c)
{
    GpPen *pen = round_pen(width, c);
    if (!pen) return;
    GdipDrawLine(g, pen, x1, y1, x2, y2);
    GdipDeletePen(pen);
}

void ui_polyline(GpGraphics *g, const GpPointF *p, int n, float width, ARGB c)
{
    GpPen *pen = round_pen(width, c);
    if (!pen) return;
    GdipDrawLines(g, pen, p, n);
    GdipDeletePen(pen);
}

void ui_fill_poly(GpGraphics *g, const GpPointF *p, int n, ARGB c)
{
    GpBrush *b = NULL;
    if (GdipCreateSolidFill(c, &b) != GP_OK) return;
    GdipFillPolygon(g, b, p, n, GP_FILL_WINDING);
    GdipDeleteBrush(b);
}

void ui_panel(GpGraphics *g, float x, float y, float w, float h, float r, float s)
{
    float b = 1.0f;
    ui_fill_round(g, x, y, w, h, r, ui_argb(UI_A_PANEL, UI_C_PANEL));
    (void)s;
    /* A 1 px hairline just inside the edge reads as glass on any backdrop. */
    ui_stroke_round(g, x + b / 2, y + b / 2, w - b, h - b, r - b / 2, b, ui_argb(40, 0xFFFFFF));
}

void ui_face_glyph(GpGraphics *g, float cx, float cy, float r, int face, ARGB on, ARGB off)
{
    static const float dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    float dot = r * 0.36f;
    int i;
    for (i = 0; i < 4; i++) {
        float x = cx + dx[i] * (r - dot), y = cy + dy[i] * (r - dot);
        if (i == face) ui_fill_circle(g, x, y, dot, on);
        else ui_stroke_circle(g, x, y, dot - 0.6f, 1.2f, off);
    }
}

/* ---- Text ------------------------------------------------------------------ */

static GpFont *make_font(float px, int weight)
{
    GpFont *f = NULL;
    const GpFontFamily *fam = fam_regular;
    int style = GP_FONT_REGULAR;
    if (weight == UI_W_SEMIBOLD && fam_semibold) fam = fam_semibold;
    else if (weight != UI_W_REGULAR) style = GP_FONT_BOLD;
    if (px < 1) px = 1;
    GdipCreateFont(fam, px, style, GP_UNIT_PIXEL, &f);
    return f;
}

void ui_text(GpGraphics *g, const wchar_t *t, int len, float x, float y, float w, float h,
             float px, int weight, ARGB c, int align, int wrap)
{
    GpFont *f;
    GpBrush *b = NULL;
    GpStringFormat *fmt = wrap ? fmt_wrap : fmt_line;
    GpRectF r;
    if (!t || !fmt) return;
    if (len < 0) len = (int)wcslen(t);
    if (!len) return;
    f = make_font(px, weight);
    if (!f) return;
    GdipSetStringFormatAlign(fmt, align == UI_AL_LEFT ? GP_ALIGN_NEAR :
                                  align == UI_AL_RIGHT ? GP_ALIGN_FAR : GP_ALIGN_CENTER);
    /* Segoe UI's line box has more room below the baseline than the visual
     * centre of lower case text needs; nudge up a little. */
    r.X = x; r.Y = y - px * 0.04f; r.Width = w; r.Height = h;
    if (GdipCreateSolidFill(c, &b) == GP_OK) {
        GdipDrawString(g, t, len, f, &r, fmt, b);
        GdipDeleteBrush(b);
    }
    GdipDeleteFont(f);
}

float ui_text_width(GpGraphics *g, const wchar_t *t, int len, float px, int weight)
{
    GpFont *f;
    GpRectF lay = { 0, 0, 100000.0f, 100000.0f }, out = { 0, 0, 0, 0 };
    if (!t) return 0;
    if (len < 0) len = (int)wcslen(t);
    if (!len) return 0;
    if (!g) g = ui_measure_g;
    f = make_font(px, weight);
    if (!f) return 0;
    GdipSetStringFormatAlign(fmt_line, GP_ALIGN_NEAR);
    GdipMeasureString(g, t, len, f, &lay, fmt_line, &out, NULL, NULL);
    GdipDeleteFont(f);
    return out.Width;
}

int ui_cp_to_utf16(unsigned cp, wchar_t out[3])
{
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { out[0] = 0; return 0; }
    if (cp < 0x10000) { out[0] = (wchar_t)cp; out[1] = 0; return 1; }
    cp -= 0x10000;
    out[0] = (wchar_t)(0xD800 + (cp >> 10));
    out[1] = (wchar_t)(0xDC00 + (cp & 0x3FF));
    out[2] = 0;
    return 2;
}

void ui_utf8_to_w(const char *s, wchar_t *out, int cap)
{
    int n;
    if (cap <= 0) return;
    out[0] = 0;
    if (!s || !*s) return;
    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap);
    if (n <= 0) {
        /* Too long or invalid: convert what fits. */
        n = MultiByteToWideChar(CP_UTF8, 0, s, (int)strlen(s), out, cap - 1);
        out[n > 0 ? n : 0] = 0;
    }
    out[cap - 1] = 0;
}

/* ---- Windows and monitors ------------------------------------------------- */

LRESULT ui_overlay_defproc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST:     return HTTRANSPARENT;
    default:               return DefWindowProcW(h, m, wp, lp);
    }
}

int ui_register(const wchar_t *cls, WNDPROC proc)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = proc;
    wc.hInstance = ui_inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = cls;
    if (RegisterClassExW(&wc)) return 1;
    return GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

HWND ui_create_overlay(const wchar_t *cls)
{
    return CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                           WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                           cls, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, ui_inst, NULL);
}

void ui_show_topmost(HWND hwnd)
{
    if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

float ui_monitor_scale(HMONITOR mon)
{
    UINT dx = 96, dy = 96;
    if (!mon || GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy) != S_OK || dx == 0) {
        HDC dc = GetDC(NULL);
        dx = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
        if (!dx) dx = 96;
    }
    return (float)dx / 96.0f;
}

HMONITOR ui_foreground_monitor(void)
{
    HWND fg = GetForegroundWindow();
    if (fg) return MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY);
    {
        POINT pt;
        GetCursorPos(&pt);
        return MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    }
}

void ui_work_area(HMONITOR mon, RECT *r)
{
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (mon && GetMonitorInfoW(mon, &mi)) { *r = mi.rcWork; return; }
    SystemParametersInfoW(SPI_GETWORKAREA, 0, r, 0);
}

/* ---- init / shutdown -------------------------------------------------------- */

static GpFontFamily *family(const wchar_t *const *names)
{
    GpFontFamily *f = NULL;
    for (; *names; names++)
        if (GdipCreateFontFamilyFromName(*names, NULL, &f) == GP_OK && f) return f;
    return NULL;
}

int ui_init(HINSTANCE inst)
{
    static const wchar_t *regular[] = { L"Segoe UI", NULL };
    static const wchar_t *semibold[] = { L"Segoe UI Semibold", NULL };
    GdiplusStartupInput in;

    ui_inst = inst ? inst : GetModuleHandleW(NULL);
    memset(&in, 0, sizeof in);
    in.GdiplusVersion = 1;
    if (GdiplusStartup(&gdip_token, &in, NULL) != GP_OK) return 0;

    fam_regular = family(regular);
    if (!fam_regular) GdipGetGenericFontFamilySansSerif(&fam_regular);
    fam_semibold = family(semibold);
    if (!fam_regular) { ui_shutdown(); return 0; }

    if (GdipCreateStringFormat(GP_SFF_NOWRAP | GP_SFF_NOCLIP, 0, &fmt_line) != GP_OK ||
        GdipCreateStringFormat(GP_SFF_NOCLIP, 0, &fmt_wrap) != GP_OK) { ui_shutdown(); return 0; }
    GdipSetStringFormatLineAlign(fmt_line, GP_ALIGN_CENTER);
    GdipSetStringFormatTrimming(fmt_line, GP_TRIM_ELLIPSIS_CHAR);
    GdipSetStringFormatLineAlign(fmt_wrap, GP_ALIGN_CENTER);
    GdipSetStringFormatTrimming(fmt_wrap, GP_TRIM_ELLIPSIS_CHAR);

    if (!ui_canvas_init(&measure_canvas, 4, 4)) { ui_shutdown(); return 0; }
    ui_measure_g = measure_canvas.g;

    if (!ui_osk_init() || !ui_radial_init() || !ui_switcher_init() || !ui_toast_init() ||
        !ui_hint_init() || !ui_guide_init() || !ui_wins_init() || !ui_settings_init()) {
        ui_shutdown();
        return 0;
    }
    return 1;
}

void ui_shutdown(void)
{
    ui_settings_shutdown();
    ui_wins_shutdown();
    ui_guide_shutdown();
    ui_hint_shutdown();
    ui_toast_shutdown();
    ui_switcher_shutdown();
    ui_radial_shutdown();
    ui_osk_shutdown();
    ui_measure_g = NULL;
    ui_canvas_free(&measure_canvas);
    if (fmt_line) GdipDeleteStringFormat(fmt_line);
    if (fmt_wrap) GdipDeleteStringFormat(fmt_wrap);
    if (fam_regular) GdipDeleteFontFamily(fam_regular);
    if (fam_semibold) GdipDeleteFontFamily(fam_semibold);
    fmt_line = fmt_wrap = NULL;
    fam_regular = fam_semibold = NULL;
    if (gdip_token) GdiplusShutdown(gdip_token);
    gdip_token = 0;
}

/* ---- Debug PNG renderer ------------------------------------------------------ */

/* Well-known CLSID of the built-in GDI+ PNG encoder. */
static const CLSID png_clsid = { 0x557CF406, 0x1A04, 0x11D3, { 0x9A, 0x73, 0x00, 0x00, 0xF8, 0x1E, 0xF3, 0x2E } };

/* A made-up desktop: a light document window on the left, a dark one on
 * the right, so translucency and contrast can be judged on both. */
static void paint_backdrop(ui_canvas *bg, float s)
{
    GpBrush *b = NULL;
    GpRectF r;
    int i;
    r.X = 0; r.Y = 0; r.Width = (REAL)bg->w; r.Height = (REAL)bg->h;
    if (GdipCreateLineBrushFromRectWithAngle(&r, 0xFF2B4C6Fu, 0xFF6E5A7Eu, 35.0f, TRUE, 0, &b) == GP_OK) {
        GdipFillRectangle(bg->g, b, 0, 0, r.Width, r.Height);
        GdipDeleteBrush(b);
    }
    ui_fill_round(bg->g, bg->w * 0.03f, bg->h * 0.05f, bg->w * 0.5f, bg->h * 0.9f, 8 * s, 0xFFF7F7F5u);
    for (i = 0; i < 40; i++) {
        float y = bg->h * 0.10f + i * 18 * s;
        float w = bg->w * (0.30f + 0.12f * (float)((i * 7) % 5) / 4.0f);
        if (y > bg->h * 0.9f) break;
        ui_fill_round(bg->g, bg->w * 0.06f, y, w, 7 * s, 3 * s, 0xFFB9BDC4u);
    }
    ui_fill_round(bg->g, bg->w * 0.58f, bg->h * 0.12f, bg->w * 0.38f, bg->h * 0.76f, 8 * s, 0xFF1C1E22u);
    for (i = 0; i < 30; i++) {
        float y = bg->h * 0.16f + i * 18 * s;
        if (y > bg->h * 0.84f) break;
        ui_fill_round(bg->g, bg->w * 0.61f, y, bg->w * (0.12f + 0.2f * (float)((i * 3) % 4) / 3.0f),
                      7 * s, 3 * s, 0xFF4A6F52u);
    }
}

static void force_opaque(ui_canvas *c)
{
    DWORD *p = (DWORD *)c->bits;
    size_t i, n = (size_t)c->w * (size_t)c->h;
    for (i = 0; i < n; i++) p[i] |= 0xFF000000u;
}

int ui_debug_render_png(int which, const wchar_t *path, const void *arg, float s, int backdrop)
{
    ui_canvas ov, bg;
    int w = 0, h = 0, ok = 0, margin;
    memset(&ov, 0, sizeof ov);
    memset(&bg, 0, sizeof bg);
    if (s <= 0) s = 1;

    switch (which) {
    case UI_DEBUG_OSK:
        osk_layout_size(s, &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        ui_canvas_clear(&ov);
        osk_paint(&ov, (const osk_view *)arg, s);
        break;
    case UI_DEBUG_RADIAL: {
        const ui_debug_radial *r = (const ui_debug_radial *)arg;
        radial_layout_size(s, &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        ui_canvas_clear(&ov);
        radial_paint(&ov, r->items, r->count, r->selected, s);
        break;
    }
    case UI_DEBUG_TOAST:
        toast_layout_size((const wchar_t *)arg, s, &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        ui_canvas_clear(&ov);
        toast_paint(&ov, (const wchar_t *)arg, s);
        break;
    case UI_DEBUG_FLASH:
        w = (int)(260 * s); h = (int)(90 * s);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        ui_canvas_clear(&ov);
        flash_paint(&ov, s);
        break;
    case UI_DEBUG_HINT: {
        const ui_debug_hint *d = (const ui_debug_hint *)arg;
        hint_layout_size(d->held, d->items, d->count, s, &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        ui_canvas_clear(&ov);
        hint_paint(&ov, d->held, d->items, d->count, s);
        break;
    }
    case UI_DEBUG_GUIDE: {
        const ui_debug_guide *d = (const ui_debug_guide *)arg;
        guide_layout_size(s, d->work_w, d->work_h, &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        ui_canvas_clear(&ov);
        guide_paint(&ov, d->items, d->count, s, d->work_w, d->work_h);
        break;
    }
    case UI_DEBUG_SETTINGS: {
        const ui_debug_settings *d = (const ui_debug_settings *)arg;
        settings_debug_size(d, s, &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        settings_debug_paint(&ov, d, s);
        backdrop = 0;
        break;
    }
    case UI_DEBUG_SWITCHER: {
        const ui_debug_switcher *d = (const ui_debug_switcher *)arg;
        switcher_layout_debug(d->count, s, (int)(1920 * s), (int)(1080 * s), &w, &h);
        if (!ui_canvas_init(&ov, w, h)) return 0;
        switcher_paint_debug(ov.dc, w, h, d->cards, d->count, d->selected, s);
        GdiFlush();
        force_opaque(&ov);
        break;
    }
    default:
        return 0;
    }
    GdipFlush(ov.g, 1);

    if (backdrop) {
        margin = (int)(48 * s);
        if (ui_canvas_init(&bg, w + margin * 2, h + margin * 2)) {
            paint_backdrop(&bg, s);
            GdipDrawImageRectI(bg.g, ov.gbmp, margin, margin, w, h);
            GdipFlush(bg.g, 1);
            ok = GdipSaveImageToFile(bg.gbmp, path, &png_clsid, NULL) == GP_OK;
        }
    } else {
        ok = GdipSaveImageToFile(ov.gbmp, path, &png_clsid, NULL) == GP_OK;
    }
    ui_canvas_free(&bg);
    ui_canvas_free(&ov);
    return ok;
}
