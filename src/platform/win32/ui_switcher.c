/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Window switcher: a grid of cards with live DWM thumbnails, app icons and
 * titles. DWM can only draw thumbnails into an ordinary top-level window;
 * a layered window fed by UpdateLayeredWindow cannot host them. So unlike
 * the other overlays this one is a plain topmost popup (still
 * WS_EX_NOACTIVATE, so the app in front keeps the focus), painted with GDI+
 * on a memory DC, with rounded corners and dark mode asked from DWM.
 */
#include "platform/win32/ui_internal.h"
#include <dwmapi.h>
#include <math.h>
#include <string.h>

#define SW_CLASS L"DosteerOverlaySwitcher"
#define SWI_MAX   64
#define SW_TITLE_MAX 256
#define REFRESH_TIMER 2
#define REFRESH_MS  450

/* DIP */
#define CARD_W   296.0f
#define THUMB_H  176.0f
#define TITLE_H   38.0f
#define CARD_PAD  10.0f
#define CARD_GAP  16.0f
#define PANEL_PAD 24.0f
#define FOOTER_H  50.0f
#define MAX_COLS  4

#define BG_COLOR   0x15171Bu
#define CARD_COLOR 0x202329u
#define WELL_COLOR 0x0D0E11u

typedef struct {
    HWND        hwnd;
    wchar_t     title[SW_TITLE_MAX];
    HICON       icon;
    int         iconic;
    SIZE        src;
    HTHUMBNAIL  thumb;
} sw_item;

typedef struct {
    float s;
    int   cols, rows, vis_rows, top_row;
    int   w, h;
} sw_layout;

static HWND      sw_hwnd;
static sw_item   sw_items[SWI_MAX];
static int       sw_count, sw_sel, sw_open;
static sw_layout sw_lay;
static RECT      sw_work;

/* ---- Layout -------------------------------------------------------------------- */

static float card_h(void) { return CARD_PAD + THUMB_H + 4.0f + TITLE_H + CARD_PAD - 6.0f; }

static float panel_w(const sw_layout *L)
{
    return PANEL_PAD * 2 + CARD_W * (float)L->cols + CARD_GAP * (float)(L->cols - 1);
}

static float panel_h(const sw_layout *L)
{
    return PANEL_PAD + card_h() * (float)L->vis_rows + CARD_GAP * (float)(L->vis_rows - 1) + FOOTER_H;
}

static void layout_compute(sw_layout *L, int n, float s, int mon_w, int mon_h)
{
    float k, fw = (float)mon_w * 0.94f, fh = (float)mon_h * 0.88f;
    memset(L, 0, sizeof *L);
    if (n < 1) n = 1;
    L->cols = n < MAX_COLS ? n : MAX_COLS;
    L->rows = (n + L->cols - 1) / L->cols;
    L->vis_rows = L->rows;
    /* Shrink to fit the monitor, down to 70 % of the DPI size; past that,
     * show fewer rows and scroll. */
    k = 1.0f;
    if (panel_w(L) * s > fw) k = fw / (panel_w(L) * s);
    if (panel_h(L) * s * k > fh) k = fh / (panel_h(L) * s);
    if (k < 0.7f) {
        k = 0.7f;
        if (panel_w(L) * s * k > fw) k = fw / (panel_w(L) * s);
        while (L->vis_rows > 1 && panel_h(L) * s * k > fh) L->vis_rows--;
    }
    L->s = s * k;
    L->w = (int)ceilf(panel_w(L) * L->s);
    L->h = (int)ceilf(panel_h(L) * L->s);
}

/* Card rectangle in client coordinates; 0 if the card is scrolled away. */
static int card_rect(const sw_layout *L, int i, float *x, float *y)
{
    int row = i / L->cols, col = i % L->cols;
    float s = L->s;
    if (row < L->top_row || row >= L->top_row + L->vis_rows) return 0;
    *x = (PANEL_PAD + (CARD_W + CARD_GAP) * (float)col) * s;
    *y = (PANEL_PAD + (card_h() + CARD_GAP) * (float)(row - L->top_row)) * s;
    return 1;
}

static void thumb_well(const sw_layout *L, float cx, float cy, float *x, float *y, float *w, float *h)
{
    float s = L->s;
    *x = cx + CARD_PAD * s;
    *y = cy + CARD_PAD * s;
    *w = (CARD_W - CARD_PAD * 2) * s;
    *h = THUMB_H * s;
}

/* Thumbnail placed inside the well, keeping the source aspect ratio. */
static void fit(SIZE src, float x, float y, float w, float h, RECT *out)
{
    float k, tw, th;
    if (src.cx <= 0 || src.cy <= 0) { src.cx = 16; src.cy = 10; }
    k = w / (float)src.cx;
    if ((float)src.cy * k > h) k = h / (float)src.cy;
    tw = (float)src.cx * k;
    th = (float)src.cy * k;
    out->left = (LONG)(x + (w - tw) / 2 + 0.5f);
    out->top = (LONG)(y + (h - th) / 2 + 0.5f);
    out->right = out->left + (LONG)(tw + 0.5f);
    out->bottom = out->top + (LONG)(th + 0.5f);
}

/* ---- Paint ------------------------------------------------------------------------ */

static void footer(GpGraphics *g, const sw_layout *L)
{
    static const int faces[3] = { FACE_SOUTH, FACE_WEST, FACE_EAST };
    static const wchar_t *what[3] = { L"Switch", L"Close window", L"Cancel" };
    float s = L->s, y = (float)L->h - FOOTER_H * s, total = 0, x, gl = 20 * s, sp = 9 * s, gap = 32 * s;
    float tw[3];
    int i;
    for (i = 0; i < 3; i++) {
        tw[i] = ui_text_width(g, what[i], -1, 16 * s, UI_W_REGULAR);
        total += gl + sp + tw[i] + (i ? gap : 0);
    }
    x = ((float)L->w - total) / 2;
    for (i = 0; i < 3; i++) {
        if (i) x += gap;
        ui_face_glyph(g, x + gl / 2, y + FOOTER_H * s / 2 - 2 * s, gl / 2, faces[i],
                      ui_argb(255, UI_C_ACCENT2), ui_argb(150, UI_C_MUTED));
        x += gl + sp;
        ui_text(g, what[i], -1, x, y, tw[i] + 4 * s, FOOTER_H * s - 4 * s, 16 * s, UI_W_REGULAR,
                ui_argb(255, UI_C_MUTED), UI_AL_LEFT, 0);
        x += tw[i];
    }
}

/* debug: placeholders drawn where DWM would put the live thumbnails */
static void paint_items(HDC dc, const sw_layout *L, const sw_item *items, int n, int sel, int debug)
{
    GpGraphics *g = NULL;
    float s = L->s;
    int i;

    if (GdipCreateFromHDC(dc, &g) != GP_OK) return;
    GdipSetSmoothingMode(g, GP_SMOOTH_ANTIALIAS);
    GdipSetPixelOffsetMode(g, GP_PIXOFF_HALF);
    GdipSetTextRenderingHint(g, GP_TEXT_CLEARTYPE_GRID);   /* opaque surface */
    GdipGraphicsClear(g, ui_argb(255, BG_COLOR));

    for (i = 0; i < n; i++) {
        float cx, cy, wx, wy, ww, wh, r = 12 * s;
        int on = i == sel;
        if (!card_rect(L, i, &cx, &cy)) continue;
        if (on) {
            ui_fill_round(g, cx - 4 * s, cy - 4 * s, CARD_W * s + 8 * s, card_h() * s + 8 * s, r + 4 * s,
                          ui_argb(255, UI_C_ACCENT));
            ui_fill_round(g, cx, cy, CARD_W * s, card_h() * s, r, ui_argb(255, 0x1F2C40));
        } else {
            ui_fill_round(g, cx, cy, CARD_W * s, card_h() * s, r, ui_argb(255, CARD_COLOR));
        }
        thumb_well(L, cx, cy, &wx, &wy, &ww, &wh);
        ui_fill_round(g, wx, wy, ww, wh, 7 * s, ui_argb(255, WELL_COLOR));
        if (items[i].iconic) {
            ui_text(g, L"Minimised", -1, wx, wy + wh * 0.62f, ww, wh * 0.3f, 14 * s, UI_W_REGULAR,
                    ui_argb(255, UI_C_FAINT), UI_AL_CENTER, 0);
        } else if (debug) {
            RECT fr;
            float inset = 6 * s;
            fit(items[i].src, wx + inset, wy + inset, ww - inset * 2, wh - inset * 2, &fr);
            ui_fill_round(g, (float)fr.left, (float)fr.top, (float)(fr.right - fr.left),
                          (float)(fr.bottom - fr.top), 3 * s, 0xFFE9ECF1u);
            ui_fill_round(g, (float)fr.left, (float)fr.top, (float)(fr.right - fr.left), 14 * s, 3 * s,
                          0xFFC9CED6u);
        }
        {
            float ty = wy + wh + 4 * s, ix = cx + CARD_PAD * s + 2 * s, isz = 22 * s;
            ui_text(g, items[i].title, -1, ix + isz + 10 * s, ty, CARD_W * s - (CARD_PAD * 2 + 14) * s - isz,
                    TITLE_H * s, 16 * s, on ? UI_W_SEMIBOLD : UI_W_REGULAR,
                    ui_argb(255, on ? 0xFFFFFF : UI_C_TEXT), UI_AL_LEFT, 0);
        }
    }
    if (L->top_row > 0 || L->top_row + L->vis_rows < L->rows) {
        wchar_t t[48];
        wsprintfW(t, L"%d windows", n);
        ui_text(g, t, -1, (float)L->w - 160 * s - PANEL_PAD * s, (float)L->h - FOOTER_H * s, 160 * s,
                FOOTER_H * s - 4 * s, 13 * s, UI_W_REGULAR, ui_argb(255, UI_C_FAINT), UI_AL_RIGHT, 0);
    }
    footer(g, L);
    GdipFlush(g, 1);
    GdipDeleteGraphics(g);

    /* icons with GDI, after GDI+ is done with the DC */
    for (i = 0; i < n; i++) {
        float cx, cy, wx, wy, ww, wh;
        int isz = (int)(22 * s), big = (int)(48 * s);
        if (!card_rect(L, i, &cx, &cy)) continue;
        thumb_well(L, cx, cy, &wx, &wy, &ww, &wh);
        if (!items[i].icon) continue;
        DrawIconEx(dc, (int)(cx + CARD_PAD * s + 2 * s), (int)(wy + wh + 4 * s + (TITLE_H * s - (float)isz) / 2),
                   items[i].icon, isz, isz, 0, NULL, DI_NORMAL);
        if (items[i].iconic)
            DrawIconEx(dc, (int)(wx + (ww - (float)big) / 2), (int)(wy + wh * 0.5f - (float)big * 0.75f),
                       items[i].icon, big, big, 0, NULL, DI_NORMAL);
    }
}

/* ---- Window list ---------------------------------------------------------------- */

static HICON window_icon(HWND w)
{
    DWORD_PTR r = 0;
    if (SendMessageTimeoutW(w, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &r) && r)
        return (HICON)r;
    if (SendMessageTimeoutW(w, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &r) && r)
        return (HICON)r;
    r = (DWORD_PTR)GetClassLongPtrW(w, GCLP_HICON);
    if (!r) r = (DWORD_PTR)GetClassLongPtrW(w, GCLP_HICONSM);
    if (!r) r = (DWORD_PTR)LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    return (HICON)r;
}

static BOOL CALLBACK enum_proc(HWND w, LPARAM lp)
{
    sw_item *it;
    (void)lp;
    if (sw_count >= SWI_MAX) return FALSE;
    if (!ui_is_app_window(w)) return TRUE;
    it = &sw_items[sw_count];
    memset(it, 0, sizeof *it);
    it->hwnd = w;
    GetWindowTextW(w, it->title, SW_TITLE_MAX);
    if (!it->title[0]) return TRUE;
    it->icon = window_icon(w);
    it->iconic = IsIconic(w) != 0;
    sw_count++;
    return TRUE;
}

static void unregister_thumbs(void)
{
    int i;
    for (i = 0; i < sw_count; i++)
        if (sw_items[i].thumb) {
            DwmUnregisterThumbnail(sw_items[i].thumb);
            sw_items[i].thumb = NULL;
        }
}

static void enumerate(void)
{
    HWND fg = GetForegroundWindow(), root = fg ? GetAncestor(fg, GA_ROOTOWNER) : NULL;
    int i;
    unregister_thumbs();
    sw_count = 0;
    EnumWindows(enum_proc, 0);   /* top to bottom Z order */
    /* the window in front first, even if a topmost window sits above it */
    for (i = 1; i < sw_count; i++)
        if (sw_items[i].hwnd == fg || sw_items[i].hwnd == root) {
            sw_item t = sw_items[i];
            memmove(&sw_items[1], &sw_items[0], sizeof(sw_item) * (size_t)i);
            sw_items[0] = t;
            break;
        }
}

/* Registers thumbnails and positions them for the current layout. */
static void apply_thumbs(void)
{
    int i;
    for (i = 0; i < sw_count; i++) {
        sw_item *it = &sw_items[i];
        DWM_THUMBNAIL_PROPERTIES p;
        float cx, cy, wx, wy, ww, wh;
        int vis = card_rect(&sw_lay, i, &cx, &cy) && !it->iconic;
        if (!it->thumb && !it->iconic) {
            if (FAILED(DwmRegisterThumbnail(sw_hwnd, it->hwnd, &it->thumb))) it->thumb = NULL;
            else DwmQueryThumbnailSourceSize(it->thumb, &it->src);
        }
        if (!it->thumb) continue;
        memset(&p, 0, sizeof p);
        p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
        p.fVisible = vis;
        p.opacity = 255;
        p.fSourceClientAreaOnly = FALSE;
        if (vis) {
            float inset = 6 * sw_lay.s;
            thumb_well(&sw_lay, cx, cy, &wx, &wy, &ww, &wh);
            fit(it->src, wx + inset, wy + inset, ww - inset * 2, wh - inset * 2, &p.rcDestination);
        }
        DwmUpdateThumbnailProperties(it->thumb, &p);
    }
}

static void ensure_visible(void)
{
    int row = sw_sel / sw_lay.cols;
    if (row < sw_lay.top_row) sw_lay.top_row = row;
    if (row >= sw_lay.top_row + sw_lay.vis_rows) sw_lay.top_row = row - sw_lay.vis_rows + 1;
}

static void relayout(int keep_top)
{
    int top = sw_lay.top_row;
    HMONITOR mon = ui_foreground_monitor();
    float s = ui_monitor_scale(mon);
    ui_work_area(mon, &sw_work);
    layout_compute(&sw_lay, sw_count, s, sw_work.right - sw_work.left, sw_work.bottom - sw_work.top);
    if (keep_top) sw_lay.top_row = top;
    if (sw_lay.top_row > sw_lay.rows - sw_lay.vis_rows) sw_lay.top_row = sw_lay.rows - sw_lay.vis_rows;
    if (sw_lay.top_row < 0) sw_lay.top_row = 0;
    ensure_visible();
    SetWindowPos(sw_hwnd, HWND_TOPMOST,
                 (sw_work.left + sw_work.right - sw_lay.w) / 2, (sw_work.top + sw_work.bottom - sw_lay.h) / 2,
                 sw_lay.w, sw_lay.h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    apply_thumbs();
    InvalidateRect(sw_hwnd, NULL, FALSE);
}

static void hide_switcher(void)
{
    KillTimer(sw_hwnd, REFRESH_TIMER);
    unregister_thumbs();
    ShowWindow(sw_hwnd, SW_HIDE);
    sw_open = 0;
    sw_count = 0;
}

/* ---- Window procedure --------------------------------------------------------- */

static LRESULT CALLBACK sw_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        HDC mem;
        HBITMAP bmp, old;
        GetClientRect(h, &rc);
        mem = CreateCompatibleDC(dc);
        bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        old = (HBITMAP)SelectObject(mem, bmp);
        paint_items(mem, &sw_lay, sw_items, sw_count, sw_sel, 0);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (wp == REFRESH_TIMER) {
            KillTimer(h, REFRESH_TIMER);
            if (!sw_open) return 0;
            enumerate();
            if (sw_count == 0) { hide_switcher(); return 0; }
            if (sw_sel >= sw_count) sw_sel = sw_count - 1;
            relayout(1);
        }
        return 0;
    default:
        return ui_overlay_defproc(h, m, wp, lp);
    }
}

int ui_switcher_init(void)
{
    BOOL dark = TRUE;
    DWORD corner = 2;          /* DWMWCP_ROUND */
    COLORREF border = RGB(0x3A, 0x3E, 0x46);
    if (!ui_register(SW_CLASS, sw_proc)) return 0;
    sw_hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, SW_CLASS, L"",
                              WS_POPUP, 0, 0, 1, 1, NULL, NULL, ui_inst, NULL);
    if (!sw_hwnd) return 0;
    /* 20 = DWMWA_USE_IMMERSIVE_DARK_MODE, 33 = DWMWA_WINDOW_CORNER_PREFERENCE,
     * 34 = DWMWA_BORDER_COLOR; older systems ignore them. */
    DwmSetWindowAttribute(sw_hwnd, 20, &dark, sizeof dark);
    DwmSetWindowAttribute(sw_hwnd, 33, &corner, sizeof corner);
    DwmSetWindowAttribute(sw_hwnd, 34, &border, sizeof border);
    return 1;
}

void ui_switcher_shutdown(void)
{
    if (sw_hwnd) {
        unregister_thumbs();
        DestroyWindow(sw_hwnd);
    }
    sw_hwnd = NULL;
    sw_open = 0;
    sw_count = 0;
}

/* ---- API ------------------------------------------------------------------------- */

int switcher_open(void)
{
    if (!sw_hwnd) return 0;
    enumerate();
    if (sw_count == 0) { hide_switcher(); return 0; }
    sw_sel = sw_count > 1 ? 1 : 0;
    sw_lay.top_row = 0;
    sw_open = 1;
    relayout(0);
    ShowWindow(sw_hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(sw_hwnd);
    return sw_count;
}

void switcher_move(int dx, int dy)
{
    int n;
    if (!sw_open || sw_count == 0) return;
    n = sw_sel + dx + dy * sw_lay.cols;
    if (dy != 0 && (n < 0 || n >= sw_count)) {
        /* vertical moves stop at the edges, landing on the last card if the
         * last row is short */
        if (dy > 0 && sw_sel / sw_lay.cols < sw_lay.rows - 1) n = sw_count - 1;
        else return;
    }
    if (n < 0) n = sw_count - 1;          /* horizontal moves wrap */
    if (n >= sw_count) n = 0;
    if (n == sw_sel) return;
    sw_sel = n;
    {
        int top = sw_lay.top_row;
        ensure_visible();
        if (top != sw_lay.top_row) apply_thumbs();
    }
    InvalidateRect(sw_hwnd, NULL, FALSE);
}

void switcher_activate(void)
{
    HWND w;
    if (!sw_open) return;
    w = sw_sel >= 0 && sw_sel < sw_count ? sw_items[sw_sel].hwnd : NULL;
    hide_switcher();
    if (w && IsWindow(w)) ui_bring_to_front(w);
}

void switcher_close_selected(void)
{
    if (!sw_open || sw_sel < 0 || sw_sel >= sw_count) return;
    PostMessageW(sw_items[sw_sel].hwnd, WM_CLOSE, 0, 0);
    /* give the app a moment, then rebuild the list (it may also have
     * asked to save, in which case the window stays) */
    SetTimer(sw_hwnd, REFRESH_TIMER, REFRESH_MS, NULL);
}

void switcher_cancel(void)
{
    if (sw_open) hide_switcher();
}

int switcher_is_open(void)
{
    return sw_open;
}

/* ---- Debug ------------------------------------------------------------------------ */

void switcher_layout_debug(int n, float s, int mon_w, int mon_h, int *w, int *h)
{
    sw_layout L;
    layout_compute(&L, n, s, mon_w, mon_h);
    *w = L.w;
    *h = L.h;
}

void switcher_paint_debug(HDC dc, int w, int h, const ui_debug_card *cards, int n, int sel, float s)
{
    static sw_item items[SWI_MAX];
    sw_layout L;
    int i;
    if (n > SWI_MAX) n = SWI_MAX;
    layout_compute(&L, n, s, (int)(1920 * s), (int)(1080 * s));
    L.w = w;
    L.h = h;
    for (i = 0; i < n; i++) {
        memset(&items[i], 0, sizeof items[i]);
        lstrcpynW(items[i].title, cards[i].title ? cards[i].title : L"", SW_TITLE_MAX);
        items[i].icon = cards[i].icon;
        items[i].src.cx = cards[i].thumb_w;
        items[i].src.cy = cards[i].thumb_h;
        items[i].iconic = cards[i].thumb_w == 0;
    }
    paint_items(dc, &L, items, n, sel, 1);
}
