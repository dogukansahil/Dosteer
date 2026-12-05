/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Element navigation with Windows UI Automation. See uia_nav.h.
 *
 * One worker thread owns every UI Automation object. It runs in the COM
 * multithreaded apartment, so focus-changed events arrive on UIA's own
 * threads and never need a message loop here. The UI thread only touches
 * plain data guarded by a critical section and the volatile focus flag.
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <oleauto.h>
#include <UIAutomationClient.h>
#include <stdlib.h>
#include <string.h>

#include "platform/win32/uia_nav.h"
#include "core/mapper.h"
#include "core/magnet.h"

/* GUIDs defined here so linking does not depend on which import library
 * happens to carry them. Values are the documented ones from the SDK. */
static const CLSID k_clsid_uia  = {0xff48dba4, 0x60ef, 0x4201,
    {0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e}};
static const CLSID k_clsid_uia8 = {0xe22ad333, 0xb25f, 0x460c,
    {0x83, 0xd0, 0x05, 0x81, 0x10, 0x73, 0x95, 0xc9}};
static const IID k_iid_uia      = {0x30cbe57d, 0xd9d0, 0x452a,
    {0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee}};
static const IID k_iid_uia2     = {0x34723aff, 0x0c9d, 0x49d0,
    {0x98, 0x96, 0x7a, 0xb5, 0x2d, 0xf8, 0xcd, 0x8a}};
static const IID k_iid_focus_handler = {0xc270f6b5, 0x5c69, 0x4290,
    {0x97, 0x45, 0x7a, 0x7f, 0x97, 0x16, 0x94, 0x68}};
static const IID k_iid_unknown  = {0x00000000, 0x0000, 0x0000,
    {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

#define MAX_ELEMENTS      3000
#define CACHE_MS          1500
#define CENTRE_SKIP_PX    6
#define MIN_SIZE_PX       4
#define HALF_PLANE_PX     2
#define PERP_WEIGHT       2.5

/* ---- shared state ------------------------------------------------------ */

static CRITICAL_SECTION g_lock;
static int              g_lock_ready;
static HANDLE           g_thread;
static HANDLE           g_wake;      /* auto-reset: a request is waiting */
static HANDLE           g_quit;      /* manual-reset: stop the worker */
static HANDLE           g_ready;     /* manual-reset: worker finished init */
static volatile LONG    g_init_ok;
static HWND             g_notify;
static UINT             g_msg;

static volatile LONG    g_focus_password;
static volatile LONG    g_invalidate;      /* set by uia_invalidate: rescan on the next request */

/* Guarded by g_lock. */
static unsigned g_next_id;
static int      g_pending;
static unsigned g_pending_id;
static int      g_pending_dir;
static POINT    g_pending_from;
static unsigned g_result_id;
static int      g_result_found;
static POINT    g_result_target;
static RECT     g_result_bounds;
static int      g_scan_pending;
static unsigned g_snap_serial;
static int      g_snap_count;
static HWND     g_snap_hwnd;
static RECT     g_snap[UIA_MAX_TARGETS];

/* Worker-only state. */
static IUIAutomation        *g_uia;
static IUIAutomationCacheRequest *g_nav_cache;
static IUIAutomationCondition    *g_nav_cond;

typedef struct {
    HWND   hwnd;
    RECT   wrect;
    DWORD  tick;
    int    valid;
    int    count;
    RECT  *rects;
    int   *types;
} ElementCache;
static ElementCache g_cache;

/* ---- focus-changed handler (hand-written COM object) -------------------- */

typedef struct {
    IUIAutomationFocusChangedEventHandler iface;
    volatile LONG refs;
} FocusHandler;

static void update_focus_from(IUIAutomationElement *el)
{
    BOOL pw = FALSE;
    if (!el) {
        InterlockedExchange(&g_focus_password, 0);
        return;
    }
    if (FAILED(IUIAutomationElement_get_CachedIsPassword(el, &pw))) {
        if (FAILED(IUIAutomationElement_get_CurrentIsPassword(el, &pw)))
            pw = FALSE;
    }
    InterlockedExchange(&g_focus_password, pw ? 1 : 0);
}

static HRESULT STDMETHODCALLTYPE fh_query_interface(
    IUIAutomationFocusChangedEventHandler *self, REFIID riid, void **out)
{
    if (!out)
        return E_POINTER;
    if (IsEqualIID(riid, &k_iid_unknown) || IsEqualIID(riid, &k_iid_focus_handler)) {
        *out = self;
        IUIAutomationFocusChangedEventHandler_AddRef(self);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE fh_add_ref(IUIAutomationFocusChangedEventHandler *self)
{
    FocusHandler *h = (FocusHandler *)self;
    return (ULONG)InterlockedIncrement(&h->refs);
}

/* The object lives in static storage, so reaching zero frees nothing. */
static ULONG STDMETHODCALLTYPE fh_release(IUIAutomationFocusChangedEventHandler *self)
{
    FocusHandler *h = (FocusHandler *)self;
    LONG n = InterlockedDecrement(&h->refs);
    return n > 0 ? (ULONG)n : 0;
}

static HRESULT STDMETHODCALLTYPE fh_handle(
    IUIAutomationFocusChangedEventHandler *self, IUIAutomationElement *sender)
{
    update_focus_from(sender);
    return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl g_fh_vtbl = {
    fh_query_interface, fh_add_ref, fh_release, fh_handle
};
static FocusHandler g_focus_handler = { { &g_fh_vtbl }, 1 };
static int g_focus_registered;

/* ---- helpers ------------------------------------------------------------ */

static HRESULT bool_condition(PROPERTYID id, BOOL value, IUIAutomationCondition **out)
{
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BOOL;
    v.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    return IUIAutomation_CreatePropertyCondition(g_uia, id, v, out);
}

static HRESULT int_condition(PROPERTYID id, int value, IUIAutomationCondition **out)
{
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4;
    v.lVal = value;
    return IUIAutomation_CreatePropertyCondition(g_uia, id, v, out);
}

static void release_conds(IUIAutomationCondition **c, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (c[i]) {
            IUIAutomationCondition_Release(c[i]);
            c[i] = NULL;
        }
    }
}

/* IsOffscreen == FALSE AND IsEnabled == TRUE AND
 * (ControlType in {clickable types} OR IsInvokePatternAvailable). */
static HRESULT build_nav_condition(IUIAutomationCondition **out)
{
    const int types[] = {
        UIA_ButtonControlTypeId, UIA_HyperlinkControlTypeId,
        UIA_MenuItemControlTypeId, UIA_ListItemControlTypeId,
        UIA_TreeItemControlTypeId, UIA_TabItemControlTypeId,
        UIA_CheckBoxControlTypeId, UIA_RadioButtonControlTypeId,
        UIA_ComboBoxControlTypeId, UIA_EditControlTypeId,
        UIA_SplitButtonControlTypeId, UIA_DataItemControlTypeId,
        UIA_SliderControlTypeId, UIA_SpinnerControlTypeId,
        UIA_HeaderItemControlTypeId
    };
    enum { NTYPES = sizeof(types) / sizeof(types[0]) };
    IUIAutomationCondition *any[NTYPES + 1];
    IUIAutomationCondition *all[3] = { NULL, NULL, NULL };
    HRESULT hr = S_OK;
    int i, n = 0;

    *out = NULL;
    memset(any, 0, sizeof(any));
    for (i = 0; i < NTYPES && SUCCEEDED(hr); i++) {
        hr = int_condition(UIA_ControlTypePropertyId, types[i], &any[n]);
        if (SUCCEEDED(hr))
            n++;
    }
    if (SUCCEEDED(hr)) {
        hr = bool_condition(UIA_IsInvokePatternAvailablePropertyId, TRUE, &any[n]);
        if (SUCCEEDED(hr))
            n++;
    }
    if (SUCCEEDED(hr))
        hr = IUIAutomation_CreateOrConditionFromNativeArray(g_uia, any, n, &all[2]);
    if (SUCCEEDED(hr))
        hr = bool_condition(UIA_IsOffscreenPropertyId, FALSE, &all[0]);
    if (SUCCEEDED(hr))
        hr = bool_condition(UIA_IsEnabledPropertyId, TRUE, &all[1]);
    if (SUCCEEDED(hr))
        hr = IUIAutomation_CreateAndConditionFromNativeArray(g_uia, all, 3, out);

    release_conds(any, NTYPES + 1);
    release_conds(all, 3);
    if (FAILED(hr) && *out) {
        IUIAutomationCondition_Release(*out);
        *out = NULL;
    }
    if (SUCCEEDED(hr) && !*out)
        hr = E_FAIL;
    return hr;
}

static HRESULT build_nav_cache(IUIAutomationCacheRequest **out)
{
    IUIAutomationCacheRequest *cr = NULL;
    HRESULT hr = IUIAutomation_CreateCacheRequest(g_uia, &cr);
    *out = NULL;
    if (FAILED(hr) || !cr)
        return FAILED(hr) ? hr : E_FAIL;
    hr = IUIAutomationCacheRequest_AddProperty(cr, UIA_BoundingRectanglePropertyId);
    if (SUCCEEDED(hr))
        hr = IUIAutomationCacheRequest_AddProperty(cr, UIA_ControlTypePropertyId);
    if (FAILED(hr)) {
        IUIAutomationCacheRequest_Release(cr);
        return hr;
    }
    *out = cr;
    return S_OK;
}

static void set_initial_focus(void)
{
    IUIAutomationCacheRequest *cr = NULL;
    IUIAutomationElement *el = NULL;
    HRESULT hr = IUIAutomation_CreateCacheRequest(g_uia, &cr);
    if (SUCCEEDED(hr) && cr) {
        IUIAutomationCacheRequest_AddProperty(cr, UIA_IsPasswordPropertyId);
        hr = IUIAutomation_GetFocusedElementBuildCache(g_uia, cr, &el);
    } else {
        hr = IUIAutomation_GetFocusedElement(g_uia, &el);
    }
    if (SUCCEEDED(hr) && el) {
        update_focus_from(el);
        IUIAutomationElement_Release(el);
    }
    if (cr)
        IUIAutomationCacheRequest_Release(cr);
}

static void register_focus_handler(void)
{
    IUIAutomationCacheRequest *cr = NULL;
    HRESULT hr = IUIAutomation_CreateCacheRequest(g_uia, &cr);
    if (SUCCEEDED(hr) && cr)
        IUIAutomationCacheRequest_AddProperty(cr, UIA_IsPasswordPropertyId);
    hr = IUIAutomation_AddFocusChangedEventHandler(g_uia, cr,
        &g_focus_handler.iface);
    g_focus_registered = SUCCEEDED(hr);
    if (cr)
        IUIAutomationCacheRequest_Release(cr);
}

/* ---- scanning ----------------------------------------------------------- */

static void cache_clear(void)
{
    free(g_cache.rects);
    free(g_cache.types);
    memset(&g_cache, 0, sizeof(g_cache));
}

/* Fills g_cache with the bounding rectangles of candidate elements of the
 * foreground window, reusing a recent scan of the same window. */
static int scan_window(HWND hwnd)
{
    IUIAutomationElement *root = NULL;
    IUIAutomationElementArray *arr = NULL;
    RECT wr;
    int len = 0, i, n = 0;
    RECT *rects;
    int *types;
    HRESULT hr;

    if (!GetWindowRect(hwnd, &wr))
        return 0;
    if (InterlockedExchange(&g_invalidate, 0))
        g_cache.valid = 0;
    if (g_cache.valid && g_cache.hwnd == hwnd && EqualRect(&g_cache.wrect, &wr)
        && GetTickCount() - g_cache.tick < CACHE_MS)
        return 1;
    cache_clear();

    hr = IUIAutomation_ElementFromHandle(g_uia, hwnd, &root);
    if (FAILED(hr) || !root)
        return 0;
    hr = IUIAutomationElement_FindAllBuildCache(root, TreeScope_Descendants,
        g_nav_cond, g_nav_cache, &arr);
    IUIAutomationElement_Release(root);
    if (FAILED(hr) || !arr)
        return 0;
    if (FAILED(IUIAutomationElementArray_get_Length(arr, &len)) || len < 0)
        len = 0;
    if (len > MAX_ELEMENTS)
        len = MAX_ELEMENTS;

    rects = len ? (RECT *)malloc(sizeof(RECT) * (size_t)len) : NULL;
    types = len ? (int *)malloc(sizeof(int) * (size_t)len) : NULL;
    if (len && (!rects || !types)) {
        free(rects);
        free(types);
        IUIAutomationElementArray_Release(arr);
        return 0;
    }
    for (i = 0; i < len; i++) {
        IUIAutomationElement *el = NULL;
        RECT r;
        if (FAILED(IUIAutomationElementArray_GetElement(arr, i, &el)) || !el)
            continue;
        if (SUCCEEDED(IUIAutomationElement_get_CachedBoundingRectangle(el, &r))
            && r.right > r.left && r.bottom > r.top) {
            CONTROLTYPEID t = 0;
            if (FAILED(IUIAutomationElement_get_CachedControlType(el, &t)))
                t = 0;
            types[n] = (int)t;
            rects[n++] = r;
        }
        IUIAutomationElement_Release(el);
    }
    IUIAutomationElementArray_Release(arr);

    g_cache.hwnd = hwnd;
    g_cache.wrect = wr;
    g_cache.tick = GetTickCount();
    g_cache.valid = 1;
    g_cache.count = n;
    g_cache.rects = rects;
    g_cache.types = types;
    return 1;
}

/* Distance from v to the interval [lo, hi); 0 inside. */
static LONG axis_gap(LONG v, LONG lo, LONG hi)
{
    if (v < lo)
        return lo - v;
    if (v >= hi)
        return v - (hi - 1);
    return 0;
}

static int pick_target(int dir, POINT from, POINT *target, RECT *bounds)
{
    RECT screen, wr = g_cache.wrect;
    double best = 0.0;
    int found = 0, i;

    screen.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    screen.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    screen.right = screen.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    screen.bottom = screen.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);

    for (i = 0; i < g_cache.count; i++) {
        RECT r = g_cache.rects[i], vis, tmp;
        LONG cx, cy, primary, perp, edge;
        double score;

        /* Only the part that is on screen and inside the window counts. */
        if (!IntersectRect(&tmp, &r, &screen) || !IntersectRect(&vis, &tmp, &wr))
            continue;
        if (vis.right - vis.left < MIN_SIZE_PX || vis.bottom - vis.top < MIN_SIZE_PX)
            continue;
        if (PtInRect(&r, from))
            continue;   /* the element under the pointer */
        cx = (vis.left + vis.right) / 2;
        cy = (vis.top + vis.bottom) / 2;
        if (labs(cx - from.x) <= CENTRE_SKIP_PX && labs(cy - from.y) <= CENTRE_SKIP_PX)
            continue;

        switch (dir) {
        case NAV_RIGHT:
            if (cx <= from.x + HALF_PLANE_PX) continue;
            edge = vis.left - from.x;  primary = cx - from.x;
            perp = axis_gap(from.y, vis.top, vis.bottom);
            break;
        case NAV_LEFT:
            if (cx >= from.x - HALF_PLANE_PX) continue;
            edge = from.x - (vis.right - 1);  primary = from.x - cx;
            perp = axis_gap(from.y, vis.top, vis.bottom);
            break;
        case NAV_DOWN:
            if (cy <= from.y + HALF_PLANE_PX) continue;
            edge = vis.top - from.y;  primary = cy - from.y;
            perp = axis_gap(from.x, vis.left, vis.right);
            break;
        case NAV_UP:
            if (cy >= from.y - HALF_PLANE_PX) continue;
            edge = from.y - (vis.bottom - 1);  primary = from.y - cy;
            perp = axis_gap(from.x, vis.left, vis.right);
            break;
        default:
            return 0;
        }
        if (edge < 0)
            edge = 0;
        /* Nearest edge along the direction, the centre as a tie breaker,
         * and a heavy weight on leaving the current row or column. */
        score = (double)edge + 0.1 * (double)primary + PERP_WEIGHT * (double)perp;
        if (!found || score < best) {
            best = score;
            found = 1;
            target->x = cx;
            target->y = cy;
            *bounds = r;
        }
    }
    return found;
}

/* SEH guard: a misbehaving provider must not take the worker down. */
static int process_request(int dir, POINT from, POINT *target, RECT *bounds)
{
    int found = 0;
    __try {
        HWND fg = GetForegroundWindow();
        if (fg && scan_window(fg))
            found = pick_target(dir, from, target, bounds);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        found = 0;
        g_cache.valid = 0;
    }
    return found;
}

/* Publishes the magnet targets of the foreground window: the visible part
 * of each small element, without text fields (the pointer must be free to
 * land between letters there). */
static void publish_targets(void)
{
    static RECT tmp[UIA_MAX_TARGETS];
    HWND fg = GetForegroundWindow();
    int i, n = 0, ok = 0;
    __try {
        ok = fg && scan_window(fg);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
        g_cache.valid = 0;
    }
    if (ok) {
        RECT screen, wr = g_cache.wrect;
        screen.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        screen.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        screen.right = screen.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        screen.bottom = screen.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
        for (i = 0; i < g_cache.count && n < UIA_MAX_TARGETS; i++) {
            RECT a, vis;
            mag_rect m;
            if (g_cache.types[i] == UIA_EditControlTypeId) continue;
            if (!IntersectRect(&a, &g_cache.rects[i], &screen) || !IntersectRect(&vis, &a, &wr))
                continue;
            if (vis.right - vis.left < MIN_SIZE_PX || vis.bottom - vis.top < MIN_SIZE_PX)
                continue;
            m.left = vis.left; m.top = vis.top; m.right = vis.right; m.bottom = vis.bottom;
            if (magnet_weight(&m) <= 0.0f) continue;
            tmp[n++] = vis;
        }
    }
    EnterCriticalSection(&g_lock);
    /* An invalidate that came in during the scan makes this list stale. */
    if (!InterlockedCompareExchange(&g_invalidate, 0, 0)) {
        memcpy(g_snap, tmp, sizeof(RECT) * (size_t)n);
        g_snap_count = n;
        g_snap_hwnd = ok ? fg : NULL;
        g_snap_serial++;
    }
    LeaveCriticalSection(&g_lock);
}

/* ---- worker ------------------------------------------------------------- */

static void worker_cleanup(void)
{
    if (g_uia && g_focus_registered)
        IUIAutomation_RemoveAllEventHandlers(g_uia);
    g_focus_registered = 0;
    if (g_nav_cond) { IUIAutomationCondition_Release(g_nav_cond); g_nav_cond = NULL; }
    if (g_nav_cache) { IUIAutomationCacheRequest_Release(g_nav_cache); g_nav_cache = NULL; }
    if (g_uia) { IUIAutomation_Release(g_uia); g_uia = NULL; }
    cache_clear();
}

static int worker_init(void)
{
    IUIAutomation2 *uia2 = NULL;
    HRESULT hr = CoCreateInstance(&k_clsid_uia8, NULL, CLSCTX_INPROC_SERVER,
        &k_iid_uia, (void **)&g_uia);
    if (FAILED(hr) || !g_uia) {
        g_uia = NULL;
        hr = CoCreateInstance(&k_clsid_uia, NULL, CLSCTX_INPROC_SERVER,
            &k_iid_uia, (void **)&g_uia);
    }
    if (FAILED(hr) || !g_uia) {
        g_uia = NULL;
        return 0;
    }
    /* Bound how long a hung app can stall one call (Windows 8 and later). */
    if (SUCCEEDED(IUIAutomation_QueryInterface(g_uia, &k_iid_uia2, (void **)&uia2)) && uia2) {
        IUIAutomation2_put_ConnectionTimeout(uia2, 1000);
        IUIAutomation2_put_TransactionTimeout(uia2, 1500);
        IUIAutomation2_Release(uia2);
    }
    if (FAILED(build_nav_cache(&g_nav_cache)) || FAILED(build_nav_condition(&g_nav_cond)))
        return 0;
    __try {
        set_initial_focus();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedExchange(&g_focus_password, 0);
    }
    register_focus_handler();
    return 1;
}

static DWORD WINAPI worker_main(void *arg)
{
    HANDLE waits[2];
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int ok = SUCCEEDED(co) && worker_init();

    InterlockedExchange(&g_init_ok, ok ? 1 : 0);
    SetEvent(g_ready);
    if (!ok)
        goto done;

    waits[0] = g_quit;
    waits[1] = g_wake;
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        unsigned id;
        int dir, found, scan;
        POINT from, target = {0, 0};
        RECT bounds = {0, 0, 0, 0};

        if (w != WAIT_OBJECT_0 + 1)
            break;
        EnterCriticalSection(&g_lock);
        scan = g_scan_pending;
        g_scan_pending = 0;
        if (!g_pending) {
            LeaveCriticalSection(&g_lock);
            if (scan)
                publish_targets();
            continue;
        }
        g_pending = 0;
        id = g_pending_id;
        dir = g_pending_dir;
        from = g_pending_from;
        LeaveCriticalSection(&g_lock);

        found = process_request(dir, from, &target, &bounds);

        EnterCriticalSection(&g_lock);
        g_result_id = id;
        g_result_found = found;
        g_result_target = target;
        g_result_bounds = bounds;
        LeaveCriticalSection(&g_lock);
        if (g_notify)
            PostMessageW(g_notify, g_msg, (WPARAM)id, (LPARAM)(found ? 1 : 0));
        if (scan)
            publish_targets();
    }

done:
    worker_cleanup();
    if (SUCCEEDED(co))
        CoUninitialize();
    return 0;
}

/* ---- public API --------------------------------------------------------- */

static void close_handle(HANDLE *h)
{
    if (*h) {
        CloseHandle(*h);
        *h = NULL;
    }
}

int uia_start(HWND notify, UINT msg)
{
    if (g_thread)
        return 1;
    if (!g_lock_ready) {
        InitializeCriticalSection(&g_lock);
        g_lock_ready = 1;
    }
    g_notify = notify;
    g_msg = msg;
    g_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_quit = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_wake || !g_quit || !g_ready)
        goto fail;
    g_thread = CreateThread(NULL, 0, worker_main, NULL, 0, NULL);
    if (!g_thread)
        goto fail;
    WaitForSingleObject(g_ready, 5000);
    if (!g_init_ok) {
        uia_stop();
        return 0;
    }
    return 1;

fail:
    close_handle(&g_wake);
    close_handle(&g_quit);
    close_handle(&g_ready);
    return 0;
}

void uia_stop(void)
{
    if (!g_thread)
        return;
    SetEvent(g_quit);
    if (WaitForSingleObject(g_thread, 2000) != WAIT_OBJECT_0) {
        /* The worker is stuck inside a hung provider. Leave it and its
         * handles alone; the process is about to exit anyway. */
        CloseHandle(g_thread);
        g_thread = NULL;
        return;
    }
    CloseHandle(g_thread);
    g_thread = NULL;
    close_handle(&g_wake);
    close_handle(&g_quit);
    close_handle(&g_ready);
    InterlockedExchange(&g_init_ok, 0);
    InterlockedExchange(&g_focus_password, 0);
}

unsigned uia_request_nav(int dir, POINT from)
{
    unsigned id;
    if (!g_lock_ready)
        return 0;
    EnterCriticalSection(&g_lock);
    if (++g_next_id == 0)
        g_next_id = 1;
    id = g_next_id;
    g_pending = 1;
    g_pending_id = id;
    g_pending_dir = dir;
    g_pending_from = from;
    LeaveCriticalSection(&g_lock);
    if (g_wake)
        SetEvent(g_wake);
    return id;
}

int uia_take_result(unsigned id, POINT *target, RECT *bounds)
{
    int ok = 0;
    if (!g_lock_ready || id == 0)
        return 0;
    EnterCriticalSection(&g_lock);
    if (id == g_result_id && g_result_found) {
        if (target)
            *target = g_result_target;
        if (bounds)
            *bounds = g_result_bounds;
        ok = 1;
    }
    LeaveCriticalSection(&g_lock);
    return ok;
}

int uia_focus_is_password(void)
{
    return InterlockedCompareExchange(&g_focus_password, 0, 0) != 0;
}

void uia_invalidate(void)
{
    InterlockedExchange(&g_invalidate, 1);
    if (!g_lock_ready)
        return;
    EnterCriticalSection(&g_lock);
    if (g_snap_count) {
        g_snap_count = 0;
        g_snap_serial++;
    }
    LeaveCriticalSection(&g_lock);
}

void uia_request_targets(void)
{
    if (!g_lock_ready || !g_thread)
        return;
    EnterCriticalSection(&g_lock);
    g_scan_pending = 1;
    LeaveCriticalSection(&g_lock);
    if (g_wake)
        SetEvent(g_wake);
}

unsigned uia_targets_serial(void)
{
    unsigned s;
    if (!g_lock_ready)
        return 0;
    EnterCriticalSection(&g_lock);
    s = g_snap_serial;
    LeaveCriticalSection(&g_lock);
    return s;
}

int uia_copy_targets(RECT *out, int max, HWND *hwnd, unsigned *serial)
{
    int n;
    if (!g_lock_ready) {
        if (hwnd) *hwnd = NULL;
        return 0;
    }
    EnterCriticalSection(&g_lock);
    n = g_snap_count < max ? g_snap_count : max;
    if (n > 0)
        memcpy(out, g_snap, sizeof(RECT) * (size_t)n);
    if (hwnd) *hwnd = g_snap_hwnd;
    if (serial) *serial = g_snap_serial;
    LeaveCriticalSection(&g_lock);
    return n;
}
