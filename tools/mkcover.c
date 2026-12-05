/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * mkcover: draws the 1280 x 640 repository cover (README banner and GitHub
 * social preview) and writes it as PNG. The picture is drawn here: the logo
 * comes from icon_art.h, the overlays on the right are painted by the
 * program's own code (hint_paint and radial_paint, linked from
 * src/platform/win32/ui_*.c), and the text is set with Segoe UI. The PNG
 * encoder is the one built into Windows (GDI+); no third-party code or
 * artwork is involved. The method follows the cover tool of the author's
 * other project, Domdly.
 *
 * Windows only. Build and run with "build.bat cover", which writes
 * docs/images/cover.png.
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "platform/win32/ui_internal.h"
#include "core/config.h"
#include "icon_art.h"

#define W 1280
#define H 640
#define RAD_X 784
#define RAD_Y 46
#define RAD_S 0.85f
#define HINT_X 1038
#define HINT_Y 376
#define HINT_S 1.0f

static DWORD *g_px; /* 0x00RRGGBB, top-down */
static HDC g_dc;

/* ---- pixels ------------------------------------------------------------- */

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static void blend(int x, int y, COLORREF c, double a)
{
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    if (a > 1) a = 1;
    DWORD *p = &g_px[y * W + x];
    double r0 = (double)((*p >> 16) & 255), g0 = (double)((*p >> 8) & 255), b0 = (double)(*p & 255);
    double r = r0 + ((double)GetRValue(c) - r0) * a;
    double g = g0 + ((double)GetGValue(c) - g0) * a;
    double b = b0 + ((double)GetBValue(c) - b0) * a;
    *p = ((DWORD)(r + 0.5) << 16) | ((DWORD)(g + 0.5) << 8) | (DWORD)(b + 0.5);
}

/* ---- shapes as signed distance functions ------------------------------- */

enum { SH_RRECT, SH_CIRCLE, SH_SEG };

typedef struct shape {
    int kind;
    double cx, cy, hw, hh, r; /* rounded rectangle / circle */
    double x1, y1, x2, y2;    /* segment (r = half thickness) */
} shape;

static double sd_shape(const shape *s, double x, double y)
{
    if (s->kind == SH_RRECT) return sd_round_rect(x, y, s->cx, s->cy, s->hw, s->hh, s->r);
    if (s->kind == SH_CIRCLE) return sqrt((x - s->cx) * (x - s->cx) + (y - s->cy) * (y - s->cy)) - s->r;
    double dx = s->x2 - s->x1, dy = s->y2 - s->y1, px = x - s->x1, py = y - s->y1;
    double len2 = dx * dx + dy * dy, t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    double ex = px - dx * t, ey = py - dy * t;
    return sqrt(ex * ex + ey * ey) - s->r;
}

/* Fills a shape; feather > 1 gives a soft edge (used for shadows). */
static void fill(const shape *s, COLORREF c, double alpha, double feather)
{
    double ext = (s->kind == SH_SEG ? s->r : 0) + feather + 2;
    double x0, y0, x1, y1;
    if (s->kind == SH_SEG) {
        x0 = fmin(s->x1, s->x2) - ext;
        x1 = fmax(s->x1, s->x2) + ext;
        y0 = fmin(s->y1, s->y2) - ext;
        y1 = fmax(s->y1, s->y2) + ext;
    } else {
        double hw = s->kind == SH_CIRCLE ? s->r : s->hw, hh = s->kind == SH_CIRCLE ? s->r : s->hh;
        x0 = s->cx - hw - ext;
        x1 = s->cx + hw + ext;
        y0 = s->cy - hh - ext;
        y1 = s->cy + hh + ext;
    }
    for (int y = (int)y0; y <= (int)y1; y++)
        for (int x = (int)x0; x <= (int)x1; x++) {
            double d = sd_shape(s, x + 0.5, y + 0.5);
            blend(x, y, c, alpha * clamp01(0.5 - d / feather));
        }
}

static void rrect(double x, double y, double w, double h, double r, COLORREF c, double a)
{
    shape s = {SH_RRECT, x + w / 2, y + h / 2, w / 2, h / 2, r, 0, 0, 0, 0};
    fill(&s, c, a, 1);
}

static void circle(double cx, double cy, double r, COLORREF c, double a)
{
    shape s = {SH_CIRCLE, cx, cy, 0, 0, r, 0, 0, 0, 0};
    fill(&s, c, a, 1);
}

static void line(double x1, double y1, double x2, double y2, double width, COLORREF c, double a)
{
    shape s = {SH_SEG, 0, 0, 0, 0, width / 2, x1, y1, x2, y2};
    fill(&s, c, a, 1);
}

/* ---- text (GDI on the same pixels) -------------------------------------- */

static void text(int x, int y, const WCHAR *t, const WCHAR *face, int px, int weight, COLORREF c)
{
    GdiFlush();
    HFONT f = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    HGDIOBJ old = SelectObject(g_dc, f);
    SetBkMode(g_dc, TRANSPARENT);
    SetTextColor(g_dc, c);
    TextOutW(g_dc, x, y, t, (int)wcslen(t));
    SelectObject(g_dc, old);
    DeleteObject(f);
    GdiFlush();
}

static int text_width(const WCHAR *t, const WCHAR *face, int px, int weight)
{
    HFONT f = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    HGDIOBJ old = SelectObject(g_dc, f);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(g_dc, t, (int)wcslen(t), &sz);
    SelectObject(g_dc, old);
    DeleteObject(f);
    return sz.cx;
}

/* A rounded label with an outline. */
static int pill(int x, int y, const WCHAR *t)
{
    int w = text_width(t, L"Segoe UI", 21, FW_SEMIBOLD) + 36;
    rrect(x, y, w, 42, 21, RGB(120, 160, 255), 0.13);
    rrect(x + 1, y + 1, w - 2, 40, 20, RGB(16, 26, 48), 0.85);
    text(x + 18, y + 9, t, L"Segoe UI", 21, FW_SEMIBOLD, RGB(214, 226, 248));
    return x + w + 14;
}

/* ---- the logo ----------------------------------------------------------- */

static void logo(int x0, int y0, int size)
{
    const int ss = 4;
    for (int py = -6; py < size + 24; py++)
        for (int px = -6; px < size + 6; px++) {
            /* soft glow below the tile */
            double gy = (py - size * 0.62) / (size * 0.55), gx = (px - size * 0.5) / (size * 0.62);
            double glow = 1 - sqrt(gx * gx + gy * gy);
            if (glow > 0) blend(x0 + px, y0 + py + 10, RGB(47, 111, 235), glow * glow * 0.35);
        }
    for (int py = 0; py < size; py++)
        for (int px = 0; px < size; px++) {
            double bg = 0, fg = 0;
            for (int sy = 0; sy < ss; sy++)
                for (int sx = 0; sx < ss; sx++) {
                    double x = (px + (sx + 0.5) / ss) / size, y = (py + (sy + 0.5) / ss) / size;
                    if (sd_round_rect(x, y, 0.5, 0.5, 0.5, 0.5, icon_radius) <= 0) {
                        bg += 1;
                        if (sd_mark(x, y, size) <= 0) fg += 1;
                    }
                }
            bg /= ss * ss;
            fg /= ss * ss;
            double t = (double)py / (size - 1);
            double r = icon_top[0] + (icon_bottom[0] - icon_top[0]) * t;
            double g = icon_top[1] + (icon_bottom[1] - icon_top[1]) * t;
            double b = icon_top[2] + (icon_bottom[2] - icon_top[2]) * t;
            double k = bg > 0 ? fg / bg : 0;
            r = r * (1 - k) + k;
            g = g * (1 - k) + k;
            b = b * (1 - k) + k;
            blend(x0 + px, y0 + py, RGB((int)(r * 255), (int)(g * 255), (int)(b * 255)), bg);
        }
}

/* ---- overlays painted by the program's own code -------------------------- */

typedef struct { ui_canvas c; int w, h; } overlay;

/* Source-over of a premultiplied canvas onto the cover, at (x0, y0). */
static void put_overlay(const overlay *o, int x0, int y0)
{
    const DWORD *src = (const DWORD *)o->c.bits;
    for (int y = 0; y < o->h; y++)
        for (int x = 0; x < o->w; x++) {
            DWORD s = src[y * o->w + x];
            int a = (int)(s >> 24), dx = x0 + x, dy = y0 + y;
            if (a == 0 || dx < 0 || dy < 0 || dx >= W || dy >= H) continue;
            DWORD *p = &g_px[dy * W + dx];
            int r = (int)((s >> 16) & 255) + (int)(((*p >> 16) & 255) * (255 - a) / 255);
            int g = (int)((s >> 8) & 255) + (int)(((*p >> 8) & 255) * (255 - a) / 255);
            int b = (int)(s & 255) + (int)((*p & 255) * (255 - a) / 255);
            *p = ((DWORD)(r > 255 ? 255 : r) << 16) | ((DWORD)(g > 255 ? 255 : g) << 8) | (DWORD)(b > 255 ? 255 : b);
        }
}

static void overlay_shadow(int x, int y, int w, int h, double r)
{
    shape sh = {SH_RRECT, x + w / 2.0, y + h / 2.0 + 18, w / 2.0, h / 2.0, r, 0, 0, 0, 0};
    fill(&sh, RGB(0, 0, 0), 0.5, 40);
}

static int g_hint_w, g_hint_h, g_rad_w, g_rad_h;

static void radial_overlay(int x, int y, float s, int selected)
{
    static config cfg;
    overlay o;
    memset(&o, 0, sizeof o);
    config_defaults(&cfg);
    radial_layout_size(s, &o.w, &o.h);
    g_rad_w = o.w; g_rad_h = o.h;
    if (!ui_canvas_init(&o.c, o.w, o.h)) return;
    ui_canvas_clear(&o.c);
    radial_paint(&o.c, cfg.radial, cfg.radial_count, selected, s);
    GdipFlush(o.c.g, 1);
    put_overlay(&o, x, y);
    ui_canvas_free(&o.c);
}

/* The panel shown while lb is held, built from the default settings exactly
 * as the program builds it. */
static void hint_overlay(int x, int y, float s, int held)
{
    static config cfg;
    static hint_item items[PAD_BUTTON_COUNT];
    const profile *pr;
    overlay o;
    memset(&o, 0, sizeof o);
    int n = 0;
    config_defaults(&cfg);
    pr = &cfg.profiles[0];
    for (int bt = 0; bt < PAD_BUTTON_COUNT; bt++) {
        const action *la = &pr->layer[held][bt];
        if (la->type == ACT_NONE) continue;
        memset(&items[n], 0, sizeof items[n]);
        items[n].button = (unsigned char)bt;
        if (pr->layer_label[held][bt][0])
            strncpy(items[n].label, pr->layer_label[held][bt], HINT_LABEL_MAX - 1);
        else
            action_label(la, items[n].label, HINT_LABEL_MAX);
        n++;
    }
    hint_layout_size(held, items, n, s, &o.w, &o.h);
    g_hint_w = o.w; g_hint_h = o.h;
    if (!ui_canvas_init(&o.c, o.w, o.h)) return;
    ui_canvas_clear(&o.c);
    hint_paint(&o.c, held, items, n, s);
    GdipFlush(o.c.g, 1);
    overlay_shadow(x, y, o.w, o.h, 16 * s);
    put_overlay(&o, x, y);
    ui_canvas_free(&o.c);
}

/* ---- PNG through GDI+ (part of Windows) ---------------------------------- */

static int save_png(const WCHAR *path)
{
    static const CLSID png = {0x557CF406, 0x1A04, 0x11D3, {0x9A, 0x73, 0x00, 0x00, 0xF8, 0x1E, 0xF3, 0x2E}};
    GpBitmap *bmp = NULL;
    int ok = GdipCreateBitmapFromScan0(W, H, W * 4, 0x00022009 /* 32bpp RGB */, (BYTE *)g_px, &bmp) == 0 &&
             GdipSaveImageToFile(bmp, path, &png, NULL) == 0;
    if (bmp) GdipDisposeImage(bmp);
    return ok;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc != 2) {
        fwprintf(stderr, L"usage: mkcover <output.png>\n");
        return 2;
    }
    if (!ui_init(GetModuleHandleW(NULL))) return 1;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_dc = CreateCompatibleDC(NULL);
    HBITMAP dib = CreateDIBSection(g_dc, &bi, DIB_RGB_COLORS, (void **)&g_px, NULL, 0);
    if (!dib || !g_px) return 1;
    SelectObject(g_dc, dib);

    /* background: deep navy, lighter towards the bottom right, a soft glow
     * behind the overlays and a faint dot grid */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            double t = (x / (double)W) * 0.55 + (y / (double)H) * 0.45;
            double r = 10 + 14 * t, g = 16 + 22 * t, b = 32 + 42 * t;
            double gx = (x - 990) / 560.0, gy = (y - 330) / 420.0;
            double glow = 1 - sqrt(gx * gx + gy * gy);
            if (glow > 0) {
                glow = glow * glow * 0.42;
                r += (28 - r) * glow;
                g += (130 - g) * glow;
                b += (190 - b) * glow;
            }
            g_px[y * W + x] = ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
        }
    for (int y = 20; y < H; y += 32)
        for (int x = 20; x < W; x += 32) circle(x, y, 1.3, RGB(255, 255, 255), 0.05);

    /* right: the real overlays */
    radial_overlay(RAD_X, RAD_Y, RAD_S, 1);
    hint_overlay(HINT_X, HINT_Y, HINT_S, PAD_LB);
    fprintf(stderr, "radial %dx%d hint %dx%d\n", g_rad_w, g_rad_h, g_hint_w, g_hint_h);

    /* left column */
    logo(96, 118, 112);
    text(232, 112, L"Dosteer", L"Segoe UI", 104, FW_SEMIBOLD, RGB(245, 248, 252));
    text(98, 278, L"Your PC, from the couch", L"Segoe UI", 40, FW_SEMIBOLD, RGB(230, 237, 246));
    text(98, 334, L"Use the whole PC with a game controller. Written from", L"Segoe UI", 25, FW_NORMAL,
         RGB(152, 170, 200));
    text(98, 366, L"scratch in plain C, no libraries, no telemetry.", L"Segoe UI", 25, FW_NORMAL, RGB(152, 170, 200));
    int px = 98;
    px = pill(px, 430, L"Pointer magnet");
    px = pill(px, 430, L"On-screen keyboard");
    pill(px, 430, L"Window sizing");
    text(100, 520, L"Windows 10 and 11   \x00B7   GPL-3.0", L"Segoe UI", 19, FW_NORMAL, RGB(120, 138, 168));

    GdiFlush();
    int ok = save_png(argv[1]);
    DeleteObject(dib);
    DeleteDC(g_dc);
    ui_shutdown();
    if (!ok) {
        fwprintf(stderr, L"mkcover: could not write %ls\n", argv[1]);
        return 1;
    }
    return 0;
}
