/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Window actions for the d-pad (switch straight to the previous / next
 * window, maximize, minimize) and the focus frame: a thin accent outline
 * that follows the window in front for two seconds after it changes, so
 * it is always clear which window and tab the controller is working in.
 *
 * The frame is a plain popup with a solid background clipped to a ring by
 * a window region, faded with SetLayeredWindowAttributes: no bitmap the
 * size of the window is needed, however large it is.
 */
#include "platform/win32/ui_internal.h"
#include <dwmapi.h>
#include <stdlib.h>
#include <string.h>

#define FRAME_CLASS   L"DosteerFocusFrame"
#define FRAME_TIMER   1
#define FRAME_TICK    15
#define FRAME_SHOW_MS 2000
#define FRAME_FADE_MS 350
#define FRAME_WIDTH   3.0f   /* px at 96 DPI */
#define FRAME_RADIUS  8.0f   /* Windows 11 window corner */
#define RING_CLASS    L"DosteerHoverRing"
#define RING_TIMER    2
#define RING_WIDTH    2.0f   /* px at 96 DPI */
#define RING_PAD      3.0f   /* px outside the element */
#define RING_RADIUS   6.0f
#define RING_ALPHA    200
#define RING_HOLD_MS  90     /* still shown this long after the last call */
#define RING_FADE_MS  140

#define CYCLE_MAX       64
#define CYCLE_KEEP_MS   2500  /* presses closer than this walk one snapshot */

/* ---- Which windows count -------------------------------------------------- */

int ui_is_app_window(HWND w)
{
    LONG_PTR ex;
    HWND owner;
    DWORD pid = 0, cloaked = 0;
    wchar_t cls[64];
    if (!w || !IsWindowVisible(w)) return 0;
    ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return 0;
    if ((ex & WS_EX_NOACTIVATE) && !(ex & WS_EX_APPWINDOW)) return 0;
    owner = GetWindow(w, GW_OWNER);
    if (owner && IsWindowVisible(owner)) return 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) return 0;
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) return 0;
    if (GetWindowTextLengthW(w) <= 0) return 0;
    if (GetClassNameW(w, cls, 64) &&
        (!lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"WorkerW") || !lstrcmpW(cls, L"Shell_TrayWnd")))
        return 0;
    return 1;
}

/*
 * Windows only lets the foreground process move the foreground. When a
 * plain SetForegroundWindow is refused, borrow the foreground thread's
 * input state with AttachThreadInput for the duration of the call. It is
 * documented, injects no input, and unlike the Alt key tap trick it cannot
 * open a menu bar in the target app.
 */
void ui_bring_to_front(HWND w)
{
    HWND fg = GetForegroundWindow();
    DWORD me = GetCurrentThreadId(), fgt = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
    BOOL attached = FALSE;
    if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
    if (fg == w) return;
    if (SetForegroundWindow(w) && GetForegroundWindow() == w) return;
    if (fgt && fgt != me) attached = AttachThreadInput(me, fgt, TRUE);
    BringWindowToTop(w);
    SetForegroundWindow(w);
    if (attached) AttachThreadInput(me, fgt, FALSE);
}

/* The app window the user is in: the foreground window's root owner. */
static HWND front_window(void)
{
    HWND fg = GetForegroundWindow();
    HWND root = fg ? GetAncestor(fg, GA_ROOTOWNER) : NULL;
    if (root && ui_is_app_window(root)) return root;
    return ui_is_app_window(fg) ? fg : NULL;
}

/* ---- Switching ------------------------------------------------------------- */

static HWND  cyc_list[CYCLE_MAX];
static int   cyc_count, cyc_pos;
static HWND  cyc_last;      /* the window the last switch brought forward */
static DWORD cyc_time;

static BOOL CALLBACK cycle_enum(HWND w, LPARAM lp)
{
    (void)lp;
    if (cyc_count >= CYCLE_MAX) return FALSE;
    if (ui_is_app_window(w)) cyc_list[cyc_count++] = w;
    return TRUE;
}

/* Snapshot in Z order (most recently used first), the window in front at 0. */
static void cycle_snapshot(void)
{
    HWND front = front_window();
    int i;
    cyc_count = 0;
    EnumWindows(cycle_enum, 0);
    cyc_pos = 0;
    for (i = 1; i < cyc_count; i++)
        if (cyc_list[i] == front) {
            memmove(&cyc_list[1], &cyc_list[0], sizeof(HWND) * (size_t)i);
            cyc_list[0] = front;
            break;
        }
}

HWND win_switch(int dir)
{
    DWORD now = GetTickCount();
    HWND front = front_window();
    int tries;
    /* A quick series of presses walks one fixed list, so every window is
     * reached; after a pause, or if the user went somewhere else, the list
     * is taken again so "previous" is the window used just before. */
    if (!cyc_count || now - cyc_time > CYCLE_KEEP_MS || front != cyc_last)
        cycle_snapshot();
    cyc_time = now;
    if (cyc_count < 2) return NULL;
    for (tries = 0; tries < cyc_count; tries++) {
        HWND w;
        cyc_pos = (cyc_pos + (dir < 0 ? cyc_count - 1 : 1)) % cyc_count;
        w = cyc_list[cyc_pos];
        if (!IsWindow(w) || !IsWindowVisible(w)) continue;
        ui_bring_to_front(w);
        cyc_last = w;
        return w;
    }
    return NULL;
}

HWND win_toggle_maximize(void)
{
    HWND w = front_window();
    if (!w) return NULL;
    if (!(GetWindowLongPtrW(w, GWL_STYLE) & WS_MAXIMIZEBOX) && !IsZoomed(w)) return NULL;
    ShowWindowAsync(w, IsZoomed(w) ? SW_RESTORE : SW_MAXIMIZE);
    return w;
}

void win_minimize(void)
{
    HWND w = front_window();
    if (w && (GetWindowLongPtrW(w, GWL_STYLE) & WS_MINIMIZEBOX))
        ShowWindowAsync(w, SW_MINIMIZE);
}

/* The visible bounds of a window (without the invisible resize border). */
static int target_rect(HWND w, RECT *r)
{
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, r, sizeof *r)) &&
        !GetWindowRect(w, r))
        return 0;
    return r->right - r->left > 8 && r->bottom - r->top > 8;
}

/* ---- Sizing by direction --------------------------------------------------- */

/* Per window: the size it had before we first placed it (to go back to),
 * and the rectangle we last gave it (to tell whether the user moved it). */
#define PLACED_MAX 32
typedef struct { HWND w; RECT orig, placed; } placed_win;
static placed_win pl[PLACED_MAX];

static placed_win *placed_find(HWND w, int create)
{
    int i, free_i = -1;
    for (i = 0; i < PLACED_MAX; i++) {
        if (pl[i].w == w) return &pl[i];
        if (free_i < 0 && (!pl[i].w || !IsWindow(pl[i].w))) free_i = i;
    }
    if (!create) return NULL;
    if (free_i < 0) free_i = 0;   /* full: reuse the first slot */
    memset(&pl[free_i], 0, sizeof pl[free_i]);
    pl[free_i].w = w;
    return &pl[free_i];
}

/* Moves w so that its VISIBLE frame covers r: the invisible resize border
 * Windows adds around most windows is added back on every side. */
static void place_visible(HWND w, const RECT *r)
{
    RECT wr, vis;
    int l = 0, t = 0, rr = 0, b = 0;
    if (GetWindowRect(w, &wr) &&
        SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &vis, sizeof vis))) {
        l = vis.left - wr.left; t = vis.top - wr.top;
        rr = wr.right - vis.right; b = wr.bottom - vis.bottom;
    }
    SetWindowPos(w, NULL, r->left - l, r->top - t, (r->right - r->left) + l + rr,
                 (r->bottom - r->top) + t + b, SWP_NOZORDER | SWP_NOACTIVATE);
}

/* A "free" window: not filling the screen and not sitting in a half or a
 * quarter, i.e. it touches at most one edge of the work area and covers
 * less than 85 % of it. */
static int is_free(const RECT *r, const RECT *work)
{
    const int tol = 8;
    int edges = 0;
    double area = (double)(r->right - r->left) * (r->bottom - r->top);
    double warea = (double)(work->right - work->left) * (work->bottom - work->top);
    if (r->right - r->left < 200 || r->bottom - r->top < 150) return 0;   /* too small to be useful */
    if (abs(r->left - work->left) <= tol) edges++;
    if (abs(r->top - work->top) <= tol) edges++;
    if (abs(r->right - work->right) <= tol) edges++;
    if (abs(r->bottom - work->bottom) <= tol) edges++;
    return edges <= 1 && area < warea * 0.85;
}

HWND win_snap(int h, int v)
{
    HWND w = front_window();
    placed_win *p;
    MONITORINFO mi;
    RECT cur, r;
    int zoomed, mw, mh;
    if (!w || IsHungAppWindow(w)) return NULL;
    if (!(GetWindowLongPtrW(w, GWL_STYLE) & WS_THICKFRAME) && !IsZoomed(w)) return NULL;  /* not resizable */
    zoomed = IsZoomed(w) != 0;

    /* up alone: full size */
    if (h == 0 && v < 0) {
        if (!zoomed) {
            p = placed_find(w, 1);
            if (target_rect(w, &cur) && (!p->orig.right || !EqualRect(&cur, &p->placed))) p->orig = cur;
            ShowWindowAsync(w, SW_MAXIMIZE);
        }
        return w;
    }

    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return NULL;

    /* down alone: a normal, free-floating window. Never hides it: back to
     * the size the user gave it, or, if that was itself full screen, a
     * half or a quarter, a comfortable size in the middle of the screen. */
    if (h == 0 && v > 0) {
        p = placed_find(w, 0);
        if (zoomed) ShowWindow(w, SW_RESTORE);
        if (p && p->orig.right && is_free(&p->orig, &mi.rcWork)) {
            r = p->orig;
        } else if (target_rect(w, &cur) && is_free(&cur, &mi.rcWork) && !(p && p->placed.right)) {
            r = cur;                   /* already a normal window: leave it */
        } else {
            int ww = mi.rcWork.right - mi.rcWork.left, wh = mi.rcWork.bottom - mi.rcWork.top;
            r.left = mi.rcWork.left + ww / 6;
            r.top = mi.rcWork.top + wh / 6;
            r.right = r.left + ww * 2 / 3;
            r.bottom = r.top + wh * 2 / 3;
        }
        place_visible(w, &r);
        if (p) memset(p, 0, sizeof *p);   /* back to free */
        return w;
    }

    /* half or quarter of the work area of the window's monitor */
    p = placed_find(w, 1);
    if (zoomed) ShowWindow(w, SW_RESTORE);   /* now its normal size can be read */
    if (target_rect(w, &cur) && (!p->orig.right || !EqualRect(&cur, &p->placed)))
        p->orig = cur;            /* the user's own size: remember it */
    r = mi.rcWork;
    mw = (r.right - r.left) / 2;
    mh = (r.bottom - r.top) / 2;
    if (h < 0) r.right = r.left + mw;
    if (h > 0) r.left = r.left + mw;
    if (v < 0) r.bottom = r.top + mh;
    if (v > 0) r.top = r.top + mh;
    place_visible(w, &r);
    /* what it really got (a minimum size may make it larger than asked) */
    if (!target_rect(w, &p->placed)) p->placed = r;
    return w;
}

/* ---- Focus frame ---------------------------------------------------------- */

static HWND  fr_hwnd, fr_target;
static DWORD fr_t0;
static RECT  fr_rect;
static int   fr_zoomed, fr_alpha;

static void frame_place(const RECT *r, int zoomed)
{
    HMONITOR mon = MonitorFromRect(r, MONITOR_DEFAULTTONEAREST);
    float s = ui_monitor_scale(mon);
    int w = r->right - r->left, h = r->bottom - r->top;
    int t = (int)(FRAME_WIDTH * s + 0.5f);
    int rad = zoomed ? 0 : (int)(FRAME_RADIUS * s + 0.5f) * 2;
    HRGN outer, inner;
    if (t < 2) t = 2;
    /* The ring lies just inside the window edge, so it shows even when the
     * window fills the screen. */
    outer = rad ? CreateRoundRectRgn(0, 0, w + 1, h + 1, rad, rad) : CreateRectRgn(0, 0, w, h);
    inner = rad ? CreateRoundRectRgn(t, t, w - t + 1, h - t + 1, rad - t, rad - t)
                : CreateRectRgn(t, t, w - t, h - t);
    CombineRgn(outer, outer, inner, RGN_DIFF);
    DeleteObject(inner);
    SetWindowPos(fr_hwnd, HWND_TOPMOST, r->left, r->top, w, h,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    SetWindowRgn(fr_hwnd, outer, TRUE);   /* the system owns the region now */
    fr_rect = *r;
    fr_zoomed = zoomed;
}

static void frame_end(void)
{
    KillTimer(fr_hwnd, FRAME_TIMER);
    ShowWindow(fr_hwnd, SW_HIDE);
    fr_target = NULL;
}

static void frame_step(void)
{
    DWORD t = GetTickCount() - fr_t0;
    RECT r;
    int zoomed, a;
    if (!fr_target || !IsWindow(fr_target) || !IsWindowVisible(fr_target) || IsIconic(fr_target) ||
        t >= FRAME_SHOW_MS) {
        frame_end();
        return;
    }
    /* follow the window while it moves, snaps or maximizes */
    zoomed = IsZoomed(fr_target) != 0;
    if (target_rect(fr_target, &r) &&
        (!EqualRect(&r, &fr_rect) || zoomed != fr_zoomed))
        frame_place(&r, zoomed);
    a = t < FRAME_SHOW_MS - FRAME_FADE_MS ? 255
        : 255 * (int)(FRAME_SHOW_MS - t) / FRAME_FADE_MS;
    if (a != fr_alpha) {
        SetLayeredWindowAttributes(fr_hwnd, 0, (BYTE)a, LWA_ALPHA);
        fr_alpha = a;
    }
}

static LRESULT CALLBACK frame_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_TIMER && wp == FRAME_TIMER) {
        frame_step();
        return 0;
    }
    if (m == WM_ERASEBKGND) {
        RECT rc;
        HBRUSH b = CreateSolidBrush(RGB((UI_C_ACCENT >> 16) & 255, (UI_C_ACCENT >> 8) & 255,
                                        UI_C_ACCENT & 255));
        GetClientRect(h, &rc);
        FillRect((HDC)wp, &rc, b);
        DeleteObject(b);
        return 1;
    }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        return 0;
    }
    return ui_overlay_defproc(h, m, wp, lp);
}

void focus_frame_show(HWND w)
{
    RECT r;
    HWND root = w ? GetAncestor(w, GA_ROOTOWNER) : NULL;
    if (root && ui_is_app_window(root)) w = root;
    if (!fr_hwnd || !ui_is_app_window(w) || IsIconic(w) || !target_rect(w, &r)) return;
    fr_target = w;
    fr_t0 = GetTickCount();
    fr_alpha = 255;
    SetLayeredWindowAttributes(fr_hwnd, 0, 255, LWA_ALPHA);
    frame_place(&r, IsZoomed(w) != 0);
    ShowWindow(fr_hwnd, SW_SHOWNOACTIVATE);
    SetTimer(fr_hwnd, FRAME_TIMER, FRAME_TICK, NULL);
}

void focus_frame_hide(void)
{
    if (fr_hwnd && fr_target) frame_end();
}

/* ---- Hover ring ------------------------------------------------------------ */

static HWND  rg_hwnd;
static RECT  rg_rect;
static DWORD rg_last;
static int   rg_on, rg_alpha;

static void ring_place(const RECT *el)
{
    HMONITOR mon = MonitorFromRect(el, MONITOR_DEFAULTTONEAREST);
    float s = ui_monitor_scale(mon);
    int pad = (int)(RING_PAD * s + 0.5f), t = (int)(RING_WIDTH * s + 0.5f);
    int rad = (int)(RING_RADIUS * s + 0.5f) * 2;
    RECT r = *el;
    int w, h;
    HRGN outer, inner;
    if (t < 2) t = 2;
    InflateRect(&r, pad + t, pad + t);
    w = r.right - r.left;
    h = r.bottom - r.top;
    outer = CreateRoundRectRgn(0, 0, w + 1, h + 1, rad, rad);
    inner = CreateRoundRectRgn(t, t, w - t + 1, h - t + 1, rad - t, rad - t);
    CombineRgn(outer, outer, inner, RGN_DIFF);
    DeleteObject(inner);
    SetWindowPos(rg_hwnd, HWND_TOPMOST, r.left, r.top, w, h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    SetWindowRgn(rg_hwnd, outer, TRUE);
    rg_rect = *el;
}

static void ring_alpha(int a)
{
    if (a == rg_alpha) return;
    SetLayeredWindowAttributes(rg_hwnd, 0, (BYTE)a, LWA_ALPHA);
    rg_alpha = a;
}

void hover_ring_hide(void)
{
    if (!rg_hwnd || !rg_on) return;
    KillTimer(rg_hwnd, RING_TIMER);
    ShowWindow(rg_hwnd, SW_HIDE);
    rg_on = 0;
}

static void ring_step(void)
{
    DWORD t = GetTickCount() - rg_last;
    if (t <= RING_HOLD_MS) { ring_alpha(RING_ALPHA); return; }
    if (t >= RING_HOLD_MS + RING_FADE_MS) { hover_ring_hide(); return; }
    ring_alpha(RING_ALPHA * (int)(RING_HOLD_MS + RING_FADE_MS - t) / RING_FADE_MS);
}

static LRESULT CALLBACK ring_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_TIMER && wp == RING_TIMER) {
        ring_step();
        return 0;
    }
    return frame_proc(h, m, wp, lp);   /* same accent paint */
}

void hover_ring_show(const RECT *r)
{
    if (!rg_hwnd || !r || r->right <= r->left || r->bottom <= r->top) return;
    rg_last = GetTickCount();
    if (!rg_on || !EqualRect(r, &rg_rect)) ring_place(r);
    ring_alpha(RING_ALPHA);
    if (!rg_on) {
        ShowWindow(rg_hwnd, SW_SHOWNOACTIVATE);
        SetTimer(rg_hwnd, RING_TIMER, FRAME_TICK, NULL);
        rg_on = 1;
    }
}

int ui_wins_init(void)
{
    if (!ui_register(FRAME_CLASS, frame_proc)) return 0;
    fr_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                              WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                              FRAME_CLASS, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, ui_inst, NULL);
    if (!fr_hwnd) return 0;
    SetLayeredWindowAttributes(fr_hwnd, 0, 255, LWA_ALPHA);
    if (!ui_register(RING_CLASS, ring_proc)) return 0;
    rg_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                              WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                              RING_CLASS, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, ui_inst, NULL);
    if (!rg_hwnd) return 0;
    SetLayeredWindowAttributes(rg_hwnd, 0, RING_ALPHA, LWA_ALPHA);
    rg_alpha = RING_ALPHA;
    return 1;
}

void ui_wins_shutdown(void)
{
    if (fr_hwnd) DestroyWindow(fr_hwnd);
    fr_hwnd = NULL;
    if (rg_hwnd) DestroyWindow(rg_hwnd);
    rg_hwnd = NULL;
    rg_on = 0;
    fr_target = NULL;
}
