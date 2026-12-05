/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * uia_probe: checks uia_nav.c without moving the mouse or sending input.
 *
 *   uia_probe          self test: opens its own window with a 3x3 grid of
 *                      buttons and a password edit, brings it to the
 *                      foreground, checks the d-pad targets and the
 *                      password-focus flag. Exit code 0 = pass.
 *   uia_probe live     prints the targets in all four directions from the
 *                      current pointer position in the foreground window.
 *
 * It never calls SendInput, SetCursorPos or clicks anything.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "platform/win32/uia_nav.h"
#include "core/mapper.h"

#define WM_UIA_RESULT (WM_APP + 1)
#define BTN_W   90
#define BTN_H   32
#define STEP_X  120
#define STEP_Y  60
#define ORIGIN  20

static unsigned g_done_id;
static int      g_done_found;
static HWND     g_buttons[9];
static HWND     g_edit;

static LRESULT CALLBACK notify_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_UIA_RESULT) {
        g_done_id = (unsigned)w;
        g_done_found = (int)l;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK test_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_CLOSE) {
        DestroyWindow(h);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* Pumps messages (our window must answer UI Automation, which talks to it
 * through window messages) until done() is true or the time runs out. */
static int pump_until(int (*done)(void *), void *ctx, DWORD ms)
{
    DWORD start = GetTickCount();
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (done && done(ctx))
            return 1;
        if (GetTickCount() - start >= ms)
            return done ? 0 : 1;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
    }
}

static int result_arrived(void *ctx)
{
    return g_done_id == *(unsigned *)ctx;
}

static int password_is(void *ctx)
{
    return uia_focus_is_password() == *(int *)ctx;
}

static const char *dir_name(int d)
{
    switch (d) {
    case NAV_UP: return "UP";
    case NAV_RIGHT: return "RIGHT";
    case NAV_DOWN: return "DOWN";
    case NAV_LEFT: return "LEFT";
    }
    return "?";
}

/* Runs one request; returns 1 and fills bounds if a target was found. */
static int nav(int dir, POINT from, POINT *target, RECT *bounds)
{
    unsigned id = uia_request_nav(dir, from);
    DWORD t0 = GetTickCount();
    if (!pump_until(result_arrived, &id, 8000)) {
        printf("  %-5s from (%ld,%ld): timed out\n", dir_name(dir), from.x, from.y);
        return 0;
    }
    if (!g_done_found || !uia_take_result(id, target, bounds)) {
        printf("  %-5s from (%ld,%ld): nothing (%lu ms)\n", dir_name(dir),
               from.x, from.y, GetTickCount() - t0);
        return 0;
    }
    printf("  %-5s from (%ld,%ld): target (%ld,%ld) bounds [%ld,%ld,%ld,%ld] (%lu ms)\n",
           dir_name(dir), from.x, from.y, target->x, target->y,
           bounds->left, bounds->top, bounds->right, bounds->bottom,
           GetTickCount() - t0);
    return 1;
}

static POINT centre_of(HWND h)
{
    RECT r;
    POINT p;
    GetWindowRect(h, &r);
    p.x = (r.left + r.right) / 2;
    p.y = (r.top + r.bottom) / 2;
    return p;
}

static int expect(int dir, HWND from, HWND want, const char *label)
{
    POINT t;
    RECT b, wr;
    int ok;
    GetWindowRect(want, &wr);
    ok = nav(dir, centre_of(from), &t, &b) && EqualRect(&b, &wr);
    printf("  %s: %s\n", label, ok ? "ok" : "FAIL");
    return ok;
}

static int bring_to_front(HWND w)
{
    HWND fg;
    DWORD fg_thread, me;
    if (SetForegroundWindow(w) && GetForegroundWindow() == w)
        return 1;
    /* Our own window only: share input state with the current foreground
     * thread so the foreground lock lets us activate it. No input is sent. */
    fg = GetForegroundWindow();
    fg_thread = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
    me = GetCurrentThreadId();
    if (fg_thread && fg_thread != me && AttachThreadInput(me, fg_thread, TRUE)) {
        BringWindowToTop(w);
        SetForegroundWindow(w);
        AttachThreadInput(me, fg_thread, FALSE);
    }
    pump_until(NULL, NULL, 200);
    return GetForegroundWindow() == w;
}

static int run_live(void)
{
    POINT p, t;
    RECT b;
    int d;
    GetCursorPos(&p);
    printf("foreground window %p, pointer (%ld,%ld)\n", (void *)GetForegroundWindow(), p.x, p.y);
    for (d = NAV_UP; d <= NAV_LEFT; d++)
        nav(d, p, &t, &b);
    return 0;
}

static int run_self_test(HINSTANCE inst)
{
    WNDCLASSW wc;
    HWND win;
    RECT rc;
    int i, fails = 0, want;

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = test_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"uia_probe_test";
    RegisterClassW(&wc);

    rc.left = 0;
    rc.top = 0;
    rc.right = ORIGIN * 2 + STEP_X * 2 + BTN_W;
    rc.bottom = ORIGIN * 2 + STEP_Y * 3 + BTN_H;
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    win = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"uia_probe test",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200,
        rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, inst, NULL);
    if (!win) {
        printf("FAIL: cannot create the test window\n");
        return 1;
    }
    for (i = 0; i < 9; i++) {
        wchar_t name[16];
        swprintf(name, 16, L"Button %d", i + 1);
        g_buttons[i] = CreateWindowExW(0, L"BUTTON", name,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            ORIGIN + (i % 3) * STEP_X, ORIGIN + (i / 3) * STEP_Y, BTN_W, BTN_H,
            win, (HMENU)(INT_PTR)(100 + i), inst, NULL);
    }
    g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
        ORIGIN + STEP_X, ORIGIN + 3 * STEP_Y, BTN_W, BTN_H,
        win, (HMENU)(INT_PTR)200, inst, NULL);
    ShowWindow(win, SW_SHOWNORMAL);
    UpdateWindow(win);
    pump_until(NULL, NULL, 300);

    if (!bring_to_front(win)) {
        printf("FAIL: could not make the test window the foreground window "
               "(foreground lock); run it from an interactive console\n");
        DestroyWindow(win);
        return 2;
    }
    printf("test window is in the foreground\n");

    /* Grid indices: 0 1 2 / 3 4 5 / 6 7 8, password edit under 7. */
    fails += !expect(NAV_RIGHT, g_buttons[4], g_buttons[5], "centre RIGHT -> 6");
    fails += !expect(NAV_LEFT,  g_buttons[4], g_buttons[3], "centre LEFT  -> 4");
    fails += !expect(NAV_UP,    g_buttons[4], g_buttons[1], "centre UP    -> 2");
    fails += !expect(NAV_DOWN,  g_buttons[4], g_buttons[7], "centre DOWN  -> 8");
    fails += !expect(NAV_RIGHT, g_buttons[0], g_buttons[1], "1 RIGHT      -> 2");
    fails += !expect(NAV_DOWN,  g_buttons[2], g_buttons[5], "3 DOWN       -> 6");
    fails += !expect(NAV_LEFT,  g_buttons[8], g_buttons[7], "9 LEFT       -> 8");
    fails += !expect(NAV_DOWN,  g_buttons[7], g_edit,       "8 DOWN       -> password edit");
    fails += !expect(NAV_UP,    g_edit,       g_buttons[7], "edit UP      -> 8");

    SetFocus(g_edit);
    want = 1;
    i = pump_until(password_is, &want, 3000);
    printf("  focus on password edit: uia_focus_is_password() = %d: %s\n",
           uia_focus_is_password(), i ? "ok" : "FAIL");
    fails += !i;

    SetFocus(g_buttons[0]);
    want = 0;
    i = pump_until(password_is, &want, 3000);
    printf("  focus on a button: uia_focus_is_password() = %d: %s\n",
           uia_focus_is_password(), i ? "ok" : "FAIL");
    fails += !i;

    DestroyWindow(win);
    pump_until(NULL, NULL, 100);
    printf(fails ? "RESULT: %d check(s) failed\n" : "RESULT: all checks passed\n", fails);
    return fails ? 1 : 0;
}

int main(int argc, char **argv)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW wc;
    HWND notify;
    int rc;

    /* Physical pixels, as the real app uses them. */
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = notify_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"uia_probe_notify";
    RegisterClassW(&wc);
    notify = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, NULL, inst, NULL);
    if (!notify) {
        printf("FAIL: cannot create the message window\n");
        return 1;
    }
    if (!uia_start(notify, WM_UIA_RESULT)) {
        printf("FAIL: uia_start returned 0 (UI Automation unavailable)\n");
        return 1;
    }
    printf("uia_start ok, initial password focus = %d\n", uia_focus_is_password());

    if (argc > 1 && strcmp(argv[1], "live") == 0)
        rc = run_live();
    else
        rc = run_self_test(inst);

    uia_stop();
    DestroyWindow(notify);
    return rc;
}
