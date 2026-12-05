/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Runtime entry point: tray app, main loop and the per-tick logic that
 * turns controller input into pointer motion, keys, text and overlays.
 * Behaviour follows docs/CONTROLS.md. Everything runs on one UI thread;
 * only UI Automation lookups run on their own worker (uia_nav.c).
 */
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <wtsapi32.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#include "version.h"
#include "core/pad.h"
#include "core/keys.h"
#include "core/stick.h"
#include "core/mouse.h"
#include "core/mapper.h"
#include "core/flower.h"
#include "core/predict.h"
#include "core/config.h"
#include "core/utf8.h"
#include "ui.h"
#include "uia_nav.h"
#include "install.h"
#include "core/magnet.h"
#include "pad_xinput.h"
#include "inject.h"
#include "sys.h"
#include "tray.h"
#include "settings.h"

#define WM_APP_TRAY    (WM_APP + 1)
#define WM_APP_UIA     (WM_APP + 2)
#define WM_APP_SECOND  (WM_APP + 3)

#define CLASS_NAME     APP_NAME_W L".Runtime"
#define MUTEX_NAME     L"Local\\" APP_NAME_W L".Instance"

#define TICK_ACTIVE_MS   4      /* 250 Hz while a controller is in use */
#define TICK_PAUSED_MS   16
#define TICK_IDLE_MS     100    /* no controller: slot probing is once per second anyway */
#define FALLBACK_TIMER   1      /* WM_TIMER that keeps ticking inside modal loops */
#define MENU_TIMER       2      /* a single click on the tray icon waits for a double click */
#define PROFILE_EVERY_MS 250.0
#define CONFIG_EVERY_MS  1000.0
#define WORDS_EVERY_MS   (180.0 * 1000.0)
#define GLIDE_MS         80.0
#define TOAST_MS         1500
#define SUGG_MAX         3
#define SW_THRESHOLD     0.6f
#define SW_KEEP          0.45f
#define SW_REPEAT_MS     140.0

typedef enum { MODE_DESKTOP, MODE_KEYBOARD, MODE_RADIAL, MODE_SWITCHER, MODE_GUIDE } run_mode;
typedef enum { PEND_NONE, PEND_KEYBOARD, PEND_SWITCHER, PEND_PAUSE, PEND_GUIDE } pending_kind;

#define GUIDE_AUTO_CLOSE_MS 90000.0   /* also closes by itself, for mouse users */

static config g_cfg;   /* large: static storage */

static struct {
    HINSTANCE inst;
    HWND      hwnd;
    UINT      taskbar_created;
    int       uia_ok;

    /* controller */
    int       connected;
    unsigned  raw_buttons;   /* this tick, before masking */
    unsigned  ignore;        /* held at a mode change: hidden until released */
    pad_state pad;           /* this tick, masked */

    /* mapper */
    mapper         map;
    const profile *prof;
    unsigned       suppress; /* buttons whose DOWN we dropped: drop their UP/REPEAT too */
    int            releasing;
    run_mode       mode;
    pending_kind   pending;
    mouse_motion   mm[2];

    /* pause */
    int    user_paused, auto_paused, paused;
    HWND   override_hwnd;    /* auto pause lifted by the user for this window */
    double toggle_press_ms;
    int    toggle_fired;

    /* foreground */
    HWND   fg;
    char   exe[MAX_PATH];

    /* keyboard */
    flower   fl;
    predict *pred;
    char     pred_lang[8];
    int      words_dirty;
    char     word[PREDICT_WORD_MAX];
    int      word_len, word_bad, word_changed;
    char     sugg[SUGG_MAX][PREDICT_WORD_MAX];
    int      sugg_count, sugg_sel;
    int      password;

    /* radial */
    int radial_button, radial_sel;

    /* layer hint */
    int hint_on;

    /* window sizing by direction (d-pad): held directions, and the ones
     * pressed since the last placement, gathered for a moment so that a
     * diagonal pressed slightly unevenly still counts as a diagonal */
    unsigned snap_held, snap_new;
    double   snap_at;

    /* controls guide */
    unsigned guide_prev;
    double   guide_t0;

    /* tab and window feedback */
    HWINEVENTHOOK fg_hook;
    double  tab_watch_ms;        /* > 0: a tab key went out at this time */
    HWND    tab_hwnd;
    wchar_t tab_title[256];      /* window title before the tab key */

    /* switcher */
    unsigned sw_prev;
    int      sw_dx, sw_dy;
    double   sw_next_ms;

    /* element navigation */
    unsigned nav_id;
    int      glide;
    POINT    glide_from, glide_to;
    double   glide_t0;

    /* settings window: controller buttons go to it while it is in front */
    int    settings_route;
    double tray_dbl_ms;          /* last double click on the tray icon */

    /* housekeeping */
    double last_tick, next_profile, next_config, next_words;
    int    locked, in_tick, modal;
} g;

/* ---- Small helpers ---------------------------------------------------------- */

static void rumble(float low, float high, int ms)
{
    if (g_cfg.rumble)
        padx_rumble(low, high, ms, sys_now_ms());
}

static const char *keyboard_lang(void)
{
    if (strcmp(g_cfg.keyboard_lang, "tr") == 0) return "tr";
    if (strcmp(g_cfg.keyboard_lang, "en") == 0) return "en";
    return sys_ui_turkish() ? "tr" : "en";
}

static void tap_voice(void)
{
    static const unsigned short win_h[2] = { KEY_SUPER, KEY_H };
    inj_keys_tap(win_h, 2);
}

static void reset_mapper(void)
{
    mapper_init(&g.map, g.prof, &g_cfg.timing);
    g.suppress = 0;
    mouse_motion_reset(&g.mm[0]);
    mouse_motion_reset(&g.mm[1]);
}

static void update_tip(void)
{
    wchar_t tip[128], prof[PROFILE_NAME_MAX];
    if (!g.connected)
        _snwprintf(tip, 128, L"%s: No controller", APP_NAME_W);
    else if (g.user_paused)
        _snwprintf(tip, 128, L"%s: Paused", APP_NAME_W);
    else if (g.auto_paused)
        _snwprintf(tip, 128, L"%s: Paused (full screen or listed app)", APP_NAME_W);
    else {
        sys_utf8_to_wide(g.prof ? g.prof->name : "", prof, PROFILE_NAME_MAX);
        _snwprintf(tip, 128, L"%s: Active, profile: %s", APP_NAME_W, prof);
    }
    tip[127] = 0;
    tray_set_tip(tip);
}

/* ---- Word buffer (UTF-8) ---------------------------------------------------- */

static int u8_encode(unsigned cp, char *out)
{
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    if (cp <= 0x10FFFF) {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        return 4;
    }
    return 0;
}

static int u8_count(const char *s)
{
    int n = 0;
    for (; *s; s++)
        if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

static const char *u8_skip(const char *s, int count)
{
    while (*s && count > 0) {
        s++;
        while (((unsigned char)*s & 0xC0) == 0x80) s++;
        count--;
    }
    return s;
}

static int is_word_char(unsigned cp)
{
    return cp < 0x10000 && cp != 0 && IsCharAlphaNumericW((WCHAR)cp);
}

static void word_reset(void)
{
    g.word[0] = 0;
    g.word_len = 0;
    g.word_bad = 0;
    g.word_changed = 1;
}

static void word_append(unsigned cp)
{
    char buf[4];
    int n = u8_encode(cp, buf);
    if (g.word_bad) return;
    if (n == 0 || g.word_len + n >= PREDICT_WORD_MAX) {
        g.word_bad = 1;   /* too long to learn or complete */
    } else {
        memcpy(g.word + g.word_len, buf, (size_t)n);
        g.word_len += n;
        g.word[g.word_len] = 0;
    }
    g.word_changed = 1;
}

static void word_trim(void)
{
    if (g.word_bad || g.word_len == 0) {
        /* We no longer know what is left of an over-long word. */
        if (g.word_bad) word_reset();
        return;
    }
    do {
        g.word_len--;
    } while (g.word_len > 0 && ((unsigned char)g.word[g.word_len] & 0xC0) == 0x80);
    g.word[g.word_len] = 0;
    g.word_changed = 1;
}

static void learn(const char *w)
{
    if (!g.pred || !g_cfg.learn_words || g.password || !w[0]) return;
    predict_learn(g.pred, w);
    g.words_dirty = 1;
}

static void word_commit(void)
{
    if (g.word_len > 0 && !g.word_bad) learn(g.word);
    word_reset();
}

static void update_suggestions(void)
{
    g.sugg_count = 0;
    if (g.pred && !g.password && !g.word_bad && g.word_len > 0)
        g.sugg_count = predict_complete(g.pred, g.word, g.sugg, SUGG_MAX);
    if (g.sugg_count < 0) g.sugg_count = 0;
    g.sugg_sel = g.sugg_count > 0 ? 0 : -1;
    g.word_changed = 0;
}

static void open_predict(void)
{
    const char *lang = keyboard_lang();
    if (g.pred && strcmp(lang, g.pred_lang) == 0) return;
    if (g.pred) {
        if (g.words_dirty) sys_words_save(g.pred);
        predict_free(g.pred);
    }
    g.pred = predict_new(lang);
    strncpy_s(g.pred_lang, sizeof g.pred_lang, lang, _TRUNCATE);
    g.words_dirty = 0;
    if (g.pred) sys_words_load(g.pred);
}

static void save_words(void)
{
    if (g.pred && g.words_dirty && sys_words_save(g.pred))
        g.words_dirty = 0;
}

/* ---- Releasing ---------------------------------------------------------------- */

static void handle_event(const map_event *e);

static void release_events(const map_event *ev, int n)
{
    int i;
    g.releasing = 1;
    for (i = 0; i < n; i++) handle_event(&ev[i]);
    g.releasing = 0;
}

static void mapper_release(void)
{
    map_event ev[MAP_MAX_EVENTS];
    release_events(ev, mapper_release_all(&g.map, ev, MAP_MAX_EVENTS));
}

/* Lifts every key and button, closes every overlay, back to desktop mode.
 * Buttons still held stay hidden until they are released. */
static void release_everything(void)
{
    switch (g.mode) {
    case MODE_KEYBOARD: osk_hide(); break;
    case MODE_RADIAL:   radial_hide(); break;
    case MODE_SWITCHER: if (switcher_is_open()) switcher_cancel(); break;
    case MODE_GUIDE:    guide_hide(); break;
    default: break;
    }
    word_reset();
    mapper_release();
    inj_release_all();
    g.snap_held = g.snap_new = 0;
    g.snap_at = 0.0;
    g.mode = MODE_DESKTOP;
    g.pending = PEND_NONE;
    g.glide = 0;
    g.ignore = g.raw_buttons;
    reset_mapper();
}

static void back_to_desktop(void)
{
    g.mode = MODE_DESKTOP;
    g.ignore = g.raw_buttons;
    reset_mapper();
}

/* ---- Pause -------------------------------------------------------------------- */

static void update_pause(int by_user)
{
    int p = g.user_paused || g.auto_paused;
    if (p == g.paused) return;
    release_everything();
    g.paused = p;
    g.toggle_press_ms = -1.0;
    g.toggle_fired = 0;
    if (by_user) {
        rumble(p ? 0.6f : 0.3f, p ? 0.2f : 0.6f, 160);
        toast_show(p ? L"Paused" : L"Resumed", TOAST_MS);
    }
    update_tip();
}

static void set_user_paused(int on)
{
    g.user_paused = on ? 1 : 0;
    update_pause(1);
}

/* While paused only the toggle gesture of the default profile is watched. */
static void watch_toggle(const pad_state *s, double now)
{
    int is_hold = 1;
    int b = profile_toggle_button(&g_cfg.profiles[0], &is_hold);
    int fire = 0;
    if (b < 0) { b = PAD_START; is_hold = 1; }
    if (s->buttons & PAD_BIT(b)) {
        if (g.toggle_press_ms < 0.0) {
            g.toggle_press_ms = now;
            if (!is_hold) fire = 1;
        } else if (is_hold && !g.toggle_fired && now - g.toggle_press_ms >= g_cfg.timing.toggle_ms) {
            fire = 1;
        }
    } else {
        g.toggle_press_ms = -1.0;
        g.toggle_fired = 0;
    }
    if (!fire) return;
    g.toggle_fired = 1;
    /* One gesture always resumes. If an auto pause is also active, the user
     * takes over this window anyway (a full-screen video, for example)
     * until another window comes to the front. */
    g.user_paused = 0;
    if (g.auto_paused) {
        g.override_hwnd = g.fg;
        g.auto_paused = 0;
    }
    update_pause(1);
}

/* ---- Element navigation ------------------------------------------------------- */

static void nav_request(int dir)
{
    POINT p;
    if (!g.uia_ok) return;
    if (g.glide) p = g.glide_to;
    else if (!GetCursorPos(&p)) return;
    g.nav_id = uia_request_nav(dir, p);
}

static void on_uia_result(unsigned id, int found)
{
    POINT target;
    RECT bounds;
    if (id != g.nav_id || g.paused || g.mode != MODE_DESKTOP) return;
    if (found && uia_take_result(id, &target, &bounds)) {
        if (!GetCursorPos(&g.glide_from)) g.glide_from = target;
        g.glide_to = target;
        g.glide_t0 = sys_now_ms();
        g.glide = 1;
        nav_flash(&bounds);
    } else if (!found) {
        rumble(0.0f, 0.25f, 40);
    }
}

static void glide_step(double now)
{
    double t;
    int x, y;
    if (!g.glide) return;
    t = (now - g.glide_t0) / GLIDE_MS;
    if (t >= 1.0) {
        inj_mouse_to(g.glide_to.x, g.glide_to.y);
        g.glide = 0;
        return;
    }
    t = 1.0 - (1.0 - t) * (1.0 - t);   /* ease out */
    x = g.glide_from.x + (int)lround((g.glide_to.x - g.glide_from.x) * t);
    y = g.glide_from.y + (int)lround((g.glide_to.y - g.glide_from.y) * t);
    inj_mouse_to(x, y);
}

/* ---- Radial menu -------------------------------------------------------------- */

static int radial_pick(const pad_state *s)
{
    float ml = s->lx * s->lx + s->ly * s->ly;
    float mr = s->rx * s->rx + s->ry * s->ry;
    if (g_cfg.radial_count <= 0) return -1;
    if (ml >= mr) return stick_sector(s->lx, s->ly, g_cfg.radial_count, 0.5f);
    return stick_sector(s->rx, s->ry, g_cfg.radial_count, 0.5f);
}

static void do_action(const action *a, int kind, int button);

static void run_tap(const action *a)
{
    switch (a->type) {
    case ACT_KEYS:
        inj_keys_tap(a->keys, a->nkeys);
        break;
    case ACT_RADIAL:
    case ACT_NONE:
    case ACT_PRECISION:
        break;
    default:
        do_action(a, MAP_DOWN, -1);
        do_action(a, MAP_UP, -1);
        break;
    }
}

static void radial_finish(void)
{
    int sel = g.radial_sel;
    radial_hide();
    g.mode = MODE_DESKTOP;
    mouse_motion_reset(&g.mm[0]);
    mouse_motion_reset(&g.mm[1]);
    if (sel >= 0 && sel < g_cfg.radial_count)
        run_tap(&g_cfg.radial[sel].act);
}

/* ---- Mapper events -------------------------------------------------------------- */

/* ---- Controls guide ---------------------------------------------------------- */

static void guide_copy(char *dst, const char *src)
{
    size_t n = strlen(src);
    if (n >= GUIDE_LABEL_MAX) {   /* cut on a UTF-8 boundary */
        n = GUIDE_LABEL_MAX - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0u) == 0x80u) n--;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* What holding a layer button opens, for the guide's second line. */
static const char *layer_name(int b)
{
    switch (b) {
    case PAD_LT:   return "Hold: media";
    case PAD_RT:   return "Hold: tabs and pages";
    case PAD_LB:   return "Hold + d-pad: window size";
    case PAD_BACK: return "Hold: window tools";
    default:       return "Hold: more";
    }
}

/* One line per button, from the profile in use, so rebinding shows up. */
static int guide_items(const profile *p, guide_item *items)
{
    int b, n = 0;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        const binding *bd = &p->base[b];
        guide_item *it = &items[n];
        char tmp[64];
        int layer = 0, x;
        memset(it, 0, sizeof *it);
        it->button = (unsigned char)b;
        for (x = 0; x < PAD_BUTTON_COUNT; x++)
            if (p->layer[b][x].type != ACT_NONE) layer = 1;

        if (b == PAD_LSTICK || b == PAD_RSTICK) {
            int role = b == PAD_LSTICK ? p->left_stick : p->right_stick;
            guide_copy(it->main, role == STICK_MOUSE ? "Move the pointer"
                               : role == STICK_SCROLL ? "Scroll" : "");
            if (bd->tap.type != ACT_NONE) {
                action_label(&bd->tap, tmp, sizeof tmp);
                tmp[0] = (char)cu_lower((unsigned char)tmp[0]);
                strcpy(it->more, "Press: ");
                guide_copy(it->more + 7, tmp);
            }
        } else {
            if (bd->tap.type == ACT_NONE && bd->hold.type == ACT_NONE && !layer) continue;
            action_label(&bd->tap, tmp, sizeof tmp);
            if (bd->tap.type == ACT_MOUSE && bd->tap.arg == MOUSE_LEFT)
                strcpy(tmp, b == PAD_LB ? "Left click" : "Click");
            if (bd->tap.type == ACT_KEYS && bd->tap.nkeys == 1 && bd->tap.keys[0] == KEY_SUPER)
                strcpy(tmp, "Start menu");
            guide_copy(it->main, tmp);
            if (bd->tap.type == ACT_PRECISION) {
                guide_copy(it->more, "Pull to slow the pointer");
            } else if (bd->tap.type == ACT_RADIAL) {
                guide_copy(it->more, "Hold, aim, release");
            } else if (bd->hold.type == ACT_TOGGLE) {
                guide_copy(it->more, "Hold 1 s: pause");
            } else if (bd->hold.type != ACT_NONE) {
                action_label(&bd->hold, tmp, sizeof tmp);
                strcpy(it->more, "Hold: ");
                guide_copy(it->more + 6, tmp);
            } else if (layer) {
                guide_copy(it->more, layer_name(b));
            } else if (bd->tap.type == ACT_MOUSE && bd->tap.arg == MOUSE_LEFT) {
                guide_copy(it->more, "Hold to drag");
            }
        }
        n++;
    }
    return n;
}

/* A file beside the settings marks that the guide was shown once. */
static void guide_flag_path(wchar_t *out, int cap)
{
    const wchar_t *cfg = sys_config_path();
    const wchar_t *slash = cfg ? wcsrchr(cfg, L'\\') : NULL;
    int n = slash ? (int)(slash - cfg) + 1 : 0;
    out[0] = 0;
    if (!n || n + 16 >= cap) return;
    memcpy(out, cfg, (size_t)n * sizeof(wchar_t));
    wcscpy(out + n, L"guide-seen");
}

static int guide_seen(void)
{
    wchar_t path[MAX_PATH];
    guide_flag_path(path, MAX_PATH);
    return !path[0] || GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static void guide_mark_seen(void)
{
    wchar_t path[MAX_PATH];
    HANDLE h;
    guide_flag_path(path, MAX_PATH);
    if (!path[0]) return;
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

static void open_guide(void)
{
    guide_item items[PAD_BUTTON_COUNT];
    const profile *p = g.prof ? g.prof : &g_cfg.profiles[0];
    int n = guide_items(p, items);
    if (g.mode != MODE_DESKTOP) release_everything();
    mapper_release();
    g.mode = MODE_GUIDE;
    g.ignore = g.raw_buttons;     /* the buttons that opened it must not close it */
    g.guide_prev = g.raw_buttons;
    g.guide_t0 = sys_now_ms();
    g.glide = 0;
    guide_show(items, n);
    guide_mark_seen();
}

static void close_guide(void)
{
    guide_hide();
    back_to_desktop();           /* the closing press is hidden until released */
}

/* Any new button press closes the guide. */
static void guide_tick(const pad_state *s, double now)
{
    unsigned pressed = s->buttons & ~g.guide_prev;
    g.guide_prev = s->buttons;
    if (pressed || now - g.guide_t0 > GUIDE_AUTO_CLOSE_MS) close_guide();
}

/* ---- Tab and window feedback ------------------------------------------------- */

/* "Page title - Google Chrome" becomes "Page title": drops a short last
 * " - App" or " \u2014 App" part, the app name most programs append. */
static void clean_title(wchar_t *t)
{
    static const wchar_t *const seps[] = { L" - ", L" \x2014 ", L" \x2013 " };
    wchar_t *cut = NULL, *f;
    size_t i;
    for (i = 0; i < sizeof seps / sizeof seps[0]; i++)
        for (f = wcsstr(t, seps[i]); f; f = wcsstr(f + 1, seps[i]))
            if (!cut || f > cut) cut = f;
    if (cut && cut > t && wcslen(cut) <= 40) *cut = 0;
}

static void toast_window_title(HWND w)
{
    wchar_t t[256];
    if (!w || !GetWindowTextW(w, t, 256)) return;
    clean_title(t);
    if (t[0]) toast_show(t, TOAST_MS);
}

/* Keys that change the browser tab: Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+T,
 * Ctrl+W, Ctrl+Shift+T, Ctrl+Page Up / Down. */
static int is_tab_keys(const action *a)
{
    int i, ctrl = 0, alt = 0, sup = 0;
    unsigned short k;
    if (a->type != ACT_KEYS || a->nkeys < 2) return 0;
    for (i = 0; i < a->nkeys - 1; i++) {
        if (a->keys[i] == KEY_CTRL) ctrl = 1;
        if (a->keys[i] == KEY_ALT) alt = 1;
        if (a->keys[i] == KEY_SUPER) sup = 1;
    }
    k = a->keys[a->nkeys - 1];
    return ctrl && !alt && !sup &&
           (k == KEY_TAB || k == KEY_T || k == KEY_W || k == KEY_PAGE_UP || k == KEY_PAGE_DOWN);
}

/* Win+arrow and similar move the window: outline it while it moves. */
static int is_window_keys(const action *a)
{
    int i;
    if (a->type != ACT_KEYS) return 0;
    for (i = 0; i < a->nkeys; i++)
        if (a->keys[i] == KEY_SUPER || a->keys[i] == KEY_F11) return a->nkeys > 1 || a->keys[i] == KEY_F11;
    return 0;
}

static void tab_watch_start(void)
{
    HWND fg = GetForegroundWindow();
    g.tab_hwnd = fg ? GetAncestor(fg, GA_ROOTOWNER) : NULL;
    if (!g.tab_hwnd) return;
    g.tab_title[0] = 0;
    GetWindowTextW(g.tab_hwnd, g.tab_title, 256);
    g.tab_watch_ms = sys_now_ms();
}

/* The browser renames its window after the tab within a few frames: show
 * the new tab's title as soon as it changes (or after a short wait). */
static void tab_watch_update(double now)
{
    wchar_t t[256];
    if (g.tab_watch_ms <= 0.0) return;
    if (!g.tab_hwnd || !IsWindow(g.tab_hwnd)) { g.tab_watch_ms = 0.0; return; }
    t[0] = 0;
    GetWindowTextW(g.tab_hwnd, t, 256);
    if (wcscmp(t, g.tab_title) == 0 && now - g.tab_watch_ms < 400.0) return;
    g.tab_watch_ms = 0.0;
    focus_frame_show(g.tab_hwnd);
    clean_title(t);
    if (t[0]) toast_show(t, TOAST_MS);
}

static void CALLBACK on_foreground(HWINEVENTHOOK h, DWORD ev, HWND w, LONG obj, LONG child,
                                   DWORD thread, DWORD ms)
{
    (void)h; (void)ev; (void)obj; (void)child; (void)thread; (void)ms;
    /* Only while the controller is in use, so mouse users see nothing new. */
    if (g.connected && !g.paused && !g.locked && w) focus_frame_show(w);
}

#define SNAP_GATHER_MS 70.0

static void snap_update(double now)
{
    unsigned d;
    int h, v;
    HWND w;
    if (g.snap_at <= 0.0 || now < g.snap_at) return;
    g.snap_at = 0.0;
    d = g.snap_held | g.snap_new;
    g.snap_new = 0;
    v = ((d >> WIN_DOWN) & 1u) - ((d >> WIN_UP) & 1u);     /* both: they cancel */
    h = ((d >> WIN_RIGHT) & 1u) - ((d >> WIN_LEFT) & 1u);
    if (!h && !v) return;
    w = win_snap(h, v);
    if (w) focus_frame_show(w);
}

static void window_action(int what)
{
    HWND w;
    if (what >= WIN_UP && what <= WIN_LEFT) {
        g.snap_held |= 1u << what;
        g.snap_new |= 1u << what;
        if (g.snap_at <= 0.0) g.snap_at = sys_now_ms() + SNAP_GATHER_MS;
        return;
    }
    switch (what) {
    case WIN_PREV:
    case WIN_NEXT:
        w = win_switch(what == WIN_NEXT ? 1 : -1);
        if (w) { focus_frame_show(w); toast_window_title(w); }
        else toast_show(L"No other windows", TOAST_MS);
        break;
    case WIN_MAXIMIZE:
        w = win_toggle_maximize();
        if (w) focus_frame_show(w);
        break;
    case WIN_MINIMIZE:
        win_minimize();
        break;
    default:
        break;
    }
}

static void do_action(const action *a, int kind, int button)
{
    if (g.releasing) {
        if (kind != MAP_UP) return;
        if (a->type == ACT_MOUSE) inj_mouse_button(a->arg, 0);
        else if (a->type == ACT_KEYS) inj_keys_up(a->keys, a->nkeys);
        else if (a->type == ACT_WINDOW && a->arg >= WIN_UP && a->arg <= WIN_LEFT)
            g.snap_held &= ~(1u << a->arg);
        return;
    }
    switch (a->type) {
    case ACT_MOUSE:
        if (kind == MAP_DOWN) inj_mouse_button(a->arg, 1);
        else if (kind == MAP_UP) { inj_mouse_button(a->arg, 0); uia_invalidate(); }
        break;
    case ACT_KEYS:
        if (kind == MAP_DOWN) {
            inj_keys_down(a->keys, a->nkeys);
            uia_invalidate();
            if (is_tab_keys(a)) tab_watch_start();
            else if (is_window_keys(a)) focus_frame_show(GetForegroundWindow());
        }
        else if (kind == MAP_UP) inj_keys_up(a->keys, a->nkeys);
        else inj_keys_repeat(a->keys, a->nkeys);
        break;
    case ACT_KEYBOARD:
        if (kind == MAP_DOWN && g.mode == MODE_DESKTOP) g.pending = PEND_KEYBOARD;
        break;
    case ACT_SWITCHER:
        if (kind == MAP_DOWN && g.mode == MODE_DESKTOP) g.pending = PEND_SWITCHER;
        break;
    case ACT_TOGGLE:
        if (kind == MAP_DOWN) g.pending = PEND_PAUSE;
        break;
    case ACT_RADIAL:
        if (kind == MAP_DOWN && g.mode == MODE_DESKTOP && button >= 0 && g_cfg.radial_count > 0) {
            g.mode = MODE_RADIAL;
            g.radial_button = button;
            g.radial_sel = radial_pick(&g.pad);
            g.glide = 0;
            radial_show(g_cfg.radial, g_cfg.radial_count, g.radial_sel);
        } else if (kind == MAP_UP && g.mode == MODE_RADIAL && button == g.radial_button) {
            radial_finish();
        }
        break;
    case ACT_NAV:
        if ((kind == MAP_DOWN || kind == MAP_REPEAT) && g.mode == MODE_DESKTOP)
            nav_request(a->arg);
        break;
    case ACT_VOICE:
        if (kind == MAP_DOWN) tap_voice();
        break;
    case ACT_WINDOW:
        if (kind == MAP_DOWN && g.mode == MODE_DESKTOP) window_action(a->arg);
        else if (kind == MAP_UP && a->arg >= WIN_UP && a->arg <= WIN_LEFT)
            g.snap_held &= ~(1u << a->arg);
        break;
    case ACT_GUIDE:
        if (kind == MAP_DOWN && g.mode == MODE_DESKTOP) g.pending = PEND_GUIDE;
        break;
    default:
        break;
    }
}

static void handle_event(const map_event *e)
{
    unsigned bit = e->button < PAD_BUTTON_COUNT ? PAD_BIT(e->button) : 0;
    if (e->kind == MAP_DOWN) {
        if (!g.releasing && (g.mode != MODE_DESKTOP || g.pending != PEND_NONE)) {
            g.suppress |= bit;   /* a new press while a mode is open: drop it */
            return;
        }
        g.suppress &= ~bit;
    } else if (g.suppress & bit) {
        if (e->kind == MAP_UP) g.suppress &= ~bit;
        return;
    }
    do_action(&e->act, e->kind, e->button);
}

static void enter_keyboard(void)
{
    mapper_release();
    flower_init(&g.fl, keyboard_lang());
    word_reset();
    update_suggestions();
    g.mode = MODE_KEYBOARD;
    g.ignore = g.raw_buttons;   /* the button that opened it must not type */
    g.glide = 0;
}

static void enter_switcher(void)
{
    if (switcher_open() <= 0) {
        toast_show(L"No windows", TOAST_MS);
        return;
    }
    mapper_release();
    g.mode = MODE_SWITCHER;
    g.ignore = g.raw_buttons;
    g.sw_prev = 0;
    g.sw_dx = g.sw_dy = 0;
    g.glide = 0;
}

static void apply_pending(void)
{
    pending_kind p = g.pending;
    g.pending = PEND_NONE;
    switch (p) {
    case PEND_KEYBOARD: enter_keyboard(); break;
    case PEND_SWITCHER: enter_switcher(); break;
    case PEND_PAUSE:    set_user_paused(1); break;
    case PEND_GUIDE:    open_guide(); break;
    default: break;
    }
}

static void run_mapper(const pad_state *s, double now)
{
    map_event ev[MAP_MAX_EVENTS];
    int i, n = mapper_update(&g.map, s, now, ev, MAP_MAX_EVENTS);
    for (i = 0; i < n; i++) handle_event(&ev[i]);
    apply_pending();
}

/* ---- Sticks ------------------------------------------------------------------- */

#define IDLE_AFTER_MS 3000.0
static double s_active_ms;         /* last tick with the pad in use */

#define WHEEL_INTERVAL_MS 16.0
static int    s_wheel, s_hwheel;   /* wheel units not sent yet */
static double s_wheel_ms;          /* when the last wheel message went out */

/* ---- Pointer magnet ------------------------------------------------------------ */

#define MAG_REFRESH_MS   800.0   /* ask for a fresh target list this often while in use */
#define MAG_RETRY_MS     250.0   /* sooner when the list was emptied (click, scroll) */
#define MAG_SCROLL_QUIET 300.0   /* no rescans while the page is still scrolling */
#define MAG_RING_IDLE_MS 4000.0  /* the hover ring goes once the stick rests this long */
#define MAG_SETTLE_MS    300.0   /* settling only right after the stick was moving */

static mag_rect     s_mag[UIA_MAX_TARGETS];
static int          s_mag_n;
static HWND         s_mag_hwnd;
static unsigned     s_mag_serial;
static double       s_mag_req_ms, s_mag_move_ms = -1e9;
static int          s_mag_moving;
static int          s_mag_off;      /* switched off from the tray menu */
static magnet_state s_mag_state;

/* Takes the newest target list from the UIA worker and asks for a fresh
 * one now and then while the pointer is in use. */
static void magnet_sync(double now)
{
    static RECT tmp[UIA_MAX_TARGETS];
    unsigned serial;
    if (!g.uia_ok || s_mag_off || g_cfg.mouse.magnet <= 0.0f) {
        s_mag_n = 0;
        return;
    }
    serial = uia_targets_serial();
    if (serial != s_mag_serial) {
        int i, n = uia_copy_targets(tmp, UIA_MAX_TARGETS, &s_mag_hwnd, &s_mag_serial);
        for (i = 0; i < n; i++) {
            s_mag[i].left = tmp[i].left;   s_mag[i].top = tmp[i].top;
            s_mag[i].right = tmp[i].right; s_mag[i].bottom = tmp[i].bottom;
        }
        s_mag_n = n;
    }
    if (now - s_active_ms < IDLE_AFTER_MS && now - s_wheel_ms > MAG_SCROLL_QUIET &&
        now - s_mag_req_ms > (s_mag_n && s_mag_hwnd == g.fg ? MAG_REFRESH_MS : MAG_RETRY_MS)) {
        uia_request_targets();
        s_mag_req_ms = now;
    }
}

/* 1 if the magnet may act at the pointer *pt right now: targets for the
 * window in front, the pointer over that window (not over a menu or another
 * window), and no mouse button held, so drags and text selection stay free. */
static int magnet_ready(POINT *pt)
{
    HWND fg = GetForegroundWindow(), under;
    DWORD pid = 0;
    if (s_mag_n <= 0 || !fg || fg != s_mag_hwnd || g.mode != MODE_DESKTOP || g.paused) return 0;
    if ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) |
         GetAsyncKeyState(VK_MBUTTON)) & 0x8000) return 0;
    if (!GetCursorPos(pt)) return 0;
    under = WindowFromPoint(*pt);
    under = under ? GetAncestor(under, GA_ROOT) : NULL;
    if (under == fg) return 1;
    if (under) GetWindowThreadProcessId(under, &pid);
    return pid == GetCurrentProcessId();   /* our own overlays are see-through */
}

/* Settles the pointer on a target just missed when the stick comes to rest,
 * and keeps the hover ring on the target under the pointer. */
static void magnet_after(double now, int moving)
{
    POINT pt;
    int ok = magnet_ready(&pt), hit;
    if (moving) {
        s_mag_moving = 1;
        s_mag_move_ms = now;
    } else if (s_mag_moving) {
        int tx, ty;
        s_mag_moving = 0;
        if (ok && !g.glide && now - s_mag_move_ms <= MAG_SETTLE_MS &&
            magnet_settle(s_mag, s_mag_n, pt.x, pt.y, &tx, &ty) >= 0) {
            g.glide_from = pt;
            g.glide_to.x = tx;
            g.glide_to.y = ty;
            g.glide_t0 = now;
            g.glide = 1;
            pt.x = tx;
            pt.y = ty;   /* ring on the target straight away */
        }
    }
    if (!ok || now - s_mag_move_ms > MAG_RING_IDLE_MS) return;   /* the ring fades by itself */
    hit = magnet_hit(s_mag, s_mag_n, pt.x, pt.y);
    if (hit >= 0) {
        RECT r;
        r.left = s_mag[hit].left;   r.top = s_mag[hit].top;
        r.right = s_mag[hit].right; r.bottom = s_mag[hit].bottom;
        hover_ring_show(&r);
    }
}

static void sticks(const pad_state *s, float dt, int pointer, int scroll_right_only)
{
    int dx = 0, dy = 0, wheel = 0, hwheel = 0, i, moving = 0, mag_ok = 0;
    float prec = pointer ? mapper_precision(&g.map, s) : 0.0f;
    double now_ms = sys_now_ms();
    POINT pt = {0, 0};
    if (pointer) {
        magnet_sync(now_ms);
        mag_ok = magnet_ready(&pt);
    }
    for (i = 0; i < 2; i++) {
        const stick_shape *shape = i ? &g_cfg.right : &g_cfg.left;
        int role = scroll_right_only ? (i ? STICK_SCROLL : STICK_NONE)
                                     : (i ? g.prof->right_stick : g.prof->left_stick);
        float ox, oy;
        int a = 0, b = 0;
        if (role == STICK_NONE) continue;
        if (role == STICK_MOUSE && !pointer) continue;
        stick_shape_apply(shape, i ? s->rx : s->lx, i ? s->ry : s->ly, &ox, &oy);
        if (role == STICK_MOUSE) {
            int pa = 0, pb = 0;
            if (ox != 0.0f || oy != 0.0f) moving = 1;
            /* the precision trigger means "I am aiming myself" */
            if (mag_ok && prec < 0.1f)
                magnet_step(&s_mag_state, s_mag, s_mag_n, pt.x, pt.y, g_cfg.mouse.magnet,
                            dt, &ox, &oy, &pa, &pb);
            mouse_step(&g.mm[i], &g_cfg.mouse, ox, oy, prec, dt, &a, &b);
            dx += a + pa;
            dy += b + pb;
        } else if (role == STICK_SCROLL) {
            scroll_step(&g.mm[i], &g_cfg.mouse, ox, oy, dt, &a, &b);
            wheel += a;
            hwheel += b;
        }
    }
    if (dx || dy) {
        g.glide = 0;
        inj_mouse_move(dx, dy);
    }
    if (pointer) magnet_after(now_ms, moving);
    /* Many apps treat each wheel message as at least one step, so collect
     * the small smooth-scroll deltas and send them at most ~60 times a
     * second. */
    s_wheel += wheel;
    s_hwheel += hwheel;
    if (s_wheel || s_hwheel) {
        double now = sys_now_ms();
        if (now - s_wheel_ms >= WHEEL_INTERVAL_MS) {
            inj_wheel(s_wheel, s_hwheel);
            uia_invalidate();
            s_wheel = s_hwheel = 0;
            s_wheel_ms = now;
        }
    }
}

/* ---- Keyboard mode -------------------------------------------------------------- */

static void accept_suggestion(void)
{
    const char *s, *rest;
    if (g.password || g.sugg_count <= 0 || g.sugg_sel < 0 || g.sugg_sel >= g.sugg_count) return;
    s = g.sugg[g.sugg_sel];
    /* Case folding can change byte lengths (Turkish I and ı), so skip by
     * characters, not bytes. */
    rest = u8_skip(s, u8_count(g.word));
    inj_text_utf8(rest);
    inj_char(' ');
    learn(s);
    word_reset();
}

static void keyboard_tick(const pad_state *s, float dt, double now)
{
    flower_event ev[FLOWER_MAX_EVENTS];
    int i, n, pw = uia_focus_is_password() ? 1 : 0;
    if (pw != g.password) {
        g.password = pw;
        g.word_changed = 1;
    }
    n = flower_update(&g.fl, s, now, ev, FLOWER_MAX_EVENTS);
    for (i = 0; i < n && g.mode == MODE_KEYBOARD; i++) {
        unsigned code = ev[i].code;
        switch (ev[i].kind) {
        case FLE_TEXT:
            if (is_word_char(code)) {
                inj_char(code);
                word_append(code);
            } else {
                word_commit();
                inj_char(code);
            }
            break;
        case FLE_KEY:
            if (code == KEY_BACKSPACE) {
                inj_key_tap(KEY_BACKSPACE);
                word_trim();
            } else if (code == KEY_ENTER) {
                word_commit();
                inj_key_tap(KEY_ENTER);
            } else if (code > KEY_NONE && code < KEY_COUNT) {
                inj_key_tap((key_code)code);
                word_reset();
            }
            break;
        case FLE_ACCEPT:
            accept_suggestion();
            break;
        case FLE_NEXT_SUGGESTION:
            if (g.sugg_count > 0) g.sugg_sel = (g.sugg_sel + 1) % g.sugg_count;
            break;
        case FLE_PREV_SUGGESTION:
            if (g.sugg_count > 0) g.sugg_sel = (g.sugg_sel + g.sugg_count - 1) % g.sugg_count;
            break;
        case FLE_VOICE:
            tap_voice();
            break;
        case FLE_CLOSE:
            osk_hide();
            word_reset();
            back_to_desktop();
            break;
        default:
            break;
        }
    }
    if (g.mode != MODE_KEYBOARD) return;
    sticks(s, dt, 0, 1);
    if (g.word_changed) update_suggestions();
    {
        osk_view v;
        v.fl = &g.fl;
        v.sugg = g.sugg_count > 0 ? (const char (*)[PREDICT_WORD_MAX])g.sugg : NULL;
        v.sugg_count = g.sugg_count;
        v.sugg_sel = g.sugg_sel;
        v.password = g.password;
        osk_show(&v);
    }
}

/* ---- Switcher mode -------------------------------------------------------------- */

static void switcher_tick(const pad_state *s, double now)
{
    unsigned b = s->buttons, pressed = b & ~g.sw_prev;
    int dx = 0, dy = 0;
    float ax = fabsf(s->lx), ay = fabsf(s->ly);
    g.sw_prev = b;

    if (b & PAD_BIT(PAD_LEFT)) dx = -1;
    else if (b & PAD_BIT(PAD_RIGHT)) dx = 1;
    else if (b & PAD_BIT(PAD_UP)) dy = -1;
    else if (b & PAD_BIT(PAD_DOWN)) dy = 1;
    else {
        /* Stick: start past SW_THRESHOLD, keep the direction down to SW_KEEP. */
        float start = (g.sw_dx || g.sw_dy) ? SW_KEEP : SW_THRESHOLD;
        if (ax >= ay && ax > start) dx = s->lx > 0 ? 1 : -1;
        else if (ay > ax && ay > start) dy = s->ly > 0 ? -1 : 1;   /* +y is up; grid +dy is down */
    }
    if (dx || dy) {
        if (dx != g.sw_dx || dy != g.sw_dy) {
            switcher_move(dx, dy);
            g.sw_next_ms = now + g_cfg.timing.repeat_delay_ms;
        } else if (now >= g.sw_next_ms) {
            switcher_move(dx, dy);
            g.sw_next_ms = now + SW_REPEAT_MS;
        }
    }
    g.sw_dx = dx;
    g.sw_dy = dy;

    if (pressed & PAD_BIT(PAD_SOUTH)) switcher_activate();
    else if (pressed & PAD_BIT(PAD_WEST)) switcher_close_selected();
    else if (pressed & (PAD_BIT(PAD_EAST) | PAD_BIT(PAD_BACK))) switcher_cancel();

    if (!switcher_is_open()) back_to_desktop();
}

/* ---- Settings ----------------------------------------------------------------- */

static void toast_utf8(const char *s)
{
    wchar_t w[256];
    sys_utf8_to_wide(s, w, 256);
    toast_show(w, 3000);
}

static void show_config_result(int r, const char *msg)
{
    if (r < 0) {
        toast_show(L"Could not read the settings file", 3000);
    } else if (r > 0) {
        char line[200];
        size_t i = 0;
        while (msg[i] && msg[i] != '\n' && i < sizeof line - 1) { line[i] = msg[i]; i++; }
        line[i] = 0;
        toast_utf8(line[0] ? line : "Settings have problems");
    }
}

static void reload_config(void)
{
    static char msg[512];
    int r;
    release_everything();
    r = sys_config_load(&g_cfg, msg, sizeof msg, 1);
    g.prof = config_match(&g_cfg, g.exe);
    reset_mapper();
    open_predict();
    if (r == 0) toast_show(L"Settings reloaded", TOAST_MS);
    else show_config_result(r, msg);
    update_tip();
    settings_reload(&g_cfg);
}

/* New settings from the settings window: like reload_config after loading,
 * without the message. While the window takes the controller (or the
 * on-screen keyboard types into it) the mapper is idle, so nothing held is
 * touched; a slider held on the d-pad keeps moving. */
static void apply_new_config(const config *c)
{
    if (g.mode == MODE_RADIAL || g.mode == MODE_SWITCHER || g.mode == MODE_GUIDE) {
        release_everything();
    } else if (g.mode == MODE_DESKTOP && !g.settings_route) {
        mapper_release();
        g.ignore = g.raw_buttons;
    }
    if (c != &g_cfg) memcpy(&g_cfg, c, sizeof g_cfg);
    g.prof = config_match(&g_cfg, g.exe);
    reset_mapper();
    open_predict();
    update_tip();
}

/* Dialogs (UAC, confirmations) run their own message loops: keep ticking. */
static void modal_begin(void)
{
    g.modal++;
    SetTimer(g.hwnd, FALLBACK_TIMER, 15, NULL);
}

static void modal_end(void)
{
    if (--g.modal == 0) KillTimer(g.hwnd, FALLBACK_TIMER);
}

static int host_save(const config *c, char *err, size_t cap) { return sys_config_save(c, err, cap); }
static int host_installed_version(wchar_t *out, size_t cap) { return inst_installed_version(out, cap); }

static void host_install(HWND owner)
{
    int quit;
    modal_begin();
    quit = inst_interactive_install(owner);
    modal_end();
    if (quit) PostMessageW(g.hwnd, WM_CLOSE, 0, 0);   /* the installed copy waits for us */
}

static void host_uninstall(HWND owner)
{
    modal_begin();
    inst_interactive_uninstall(owner);
    modal_end();
}

static void open_settings(int page)
{
    settings_open(&g_cfg, page);
}

/* ---- Periodic checks ------------------------------------------------------------ */

static void change_profile(const profile *p)
{
    map_event ev[MAP_MAX_EVENTS];
    if (p == g.prof) return;
    if (g.mode == MODE_RADIAL) {
        radial_hide();
        g.mode = MODE_DESKTOP;
    }
    release_events(ev, mapper_set_profile(&g.map, p, ev, MAP_MAX_EVENTS));
    g.prof = p;
    mouse_motion_reset(&g.mm[0]);
    mouse_motion_reset(&g.mm[1]);
    update_tip();
}

static void periodic(double now)
{
    if (g.mode == MODE_GUIDE && (!g.connected || g.paused) && now - g.guide_t0 > GUIDE_AUTO_CLOSE_MS)
        close_guide();
    if (now >= g.next_config) {
        g.next_config = now + CONFIG_EVERY_MS;
        if (sys_config_changed()) reload_config();
    }
    if (now >= g.next_words) {
        g.next_words = now + WORDS_EVERY_MS;
        save_words();
    }
    if (g.connected && now >= g.next_profile) {
        int cond;
        g.next_profile = now + PROFILE_EVERY_MS;
        g.fg = sys_foreground_exe(g.exe, sizeof g.exe);
        change_profile(config_match(&g_cfg, g.exe));

        /* Full-screen video in a browser or player must stay controllable;
         * only other full-screen apps (games) pause. */
        cond = (g_cfg.pause_fullscreen && !config_exe_listed(g_cfg.fullscreen_apps, g.exe) &&
                sys_is_fullscreen()) ||
               (g.exe[0] && config_exe_listed(g_cfg.pause_apps, g.exe));
        if (!cond || g.fg != g.override_hwnd) g.override_hwnd = NULL;
        g.auto_paused = cond && !g.override_hwnd;
        update_pause(0);
        update_tip();   /* cheap: only touches the icon if the text changed */
    }
}

/* ---- Layer hint --------------------------------------------------------------- */

/* While a layer key is held long enough, show what each button does with it. */
static void hint_update(double now)
{
    hint_item items[PAD_BUTTON_COUNT];
    int held = -1, n = 0, b;
    if (g.connected && !g.paused && g.mode == MODE_DESKTOP && g.prof)
        held = mapper_held_layer(&g.map, now);
    if (held < 0) {
        if (g.hint_on) { hint_hide(); g.hint_on = 0; }
        return;
    }
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        const action *a = &g.prof->layer[held][b];
        const char *lab = g.prof->layer_label[held][b];
        if (a->type == ACT_NONE) continue;
        items[n].button = (unsigned char)b;
        if (lab[0]) {
            size_t k = strlen(lab);
            if (k >= HINT_LABEL_MAX) k = HINT_LABEL_MAX - 1;
            memcpy(items[n].label, lab, k);
            items[n].label[k] = '\0';
        } else {
            action_label(a, items[n].label, HINT_LABEL_MAX);
        }
        n++;
    }
    hint_show(held, items, n);
    g.hint_on = n > 0;
}

/* 1 if a stick that moves the pointer is pushed out of its dead zone. */
static int pointer_moving(const pad_state *s)
{
    const profile *p = g.prof;
    float dl = g_cfg.left.deadzone, dr = g_cfg.right.deadzone;
    if (!p) return 0;
    if (p->left_stick == STICK_MOUSE && s->lx * s->lx + s->ly * s->ly > dl * dl) return 1;
    if (p->right_stick == STICK_MOUSE && s->rx * s->rx + s->ry * s->ry > dr * dr) return 1;
    return 0;
}

/* ---- Tick --------------------------------------------------------------------- */

static void tick(double now)
{
    pad_state s;
    float dt;
    int connected;

    if (g.in_tick) return;
    g.in_tick = 1;
    dt = (float)((now - g.last_tick) / 1000.0);
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.05f) dt = 0.05f;
    g.last_tick = now;

    connected = padx_poll(&s, now);
    if (g.locked) connected = 0;

    if (!connected) {
        g.raw_buttons = 0;
        if (g.connected) {
            release_everything();
            g.connected = 0;
            update_tip();
        }
        periodic(now);
        hint_update(now);
        g.in_tick = 0;
        return;
    }
    g.raw_buttons = s.buttons;
    if (s.buttons || fabsf(s.lx) > 0.2f || fabsf(s.ly) > 0.2f || fabsf(s.rx) > 0.2f ||
        fabsf(s.ry) > 0.2f || s.lt > 0.1f || s.rt > 0.1f || g.glide || g.mode != MODE_DESKTOP)
        s_active_ms = now;
    if (!g.connected) {
        g.connected = 1;
        g.ignore = s.buttons;
        reset_mapper();
        g.next_profile = 0.0;
        update_tip();
    }
    g.ignore &= s.buttons;
    s.buttons &= ~g.ignore;
    g.pad = s;

    periodic(now);
    /* periodic() may have released everything (auto pause lifted, settings
     * reloaded), which adds held buttons to g.ignore: mask again so they
     * do not look like fresh presses. */
    s.buttons &= ~g.ignore;
    g.pad = s;

    if (g.paused) {
        watch_toggle(&s, now);
        hint_update(now);
        g.in_tick = 0;
        return;
    }

    switch (g.mode) {
    case MODE_DESKTOP: {
        /* The settings window in front takes the buttons; the sticks still
         * move the pointer and scroll. A button held while this changes
         * stays hidden until released, so no press counts twice. */
        int route = settings_is_foreground();
        if (route != g.settings_route) {
            g.settings_route = route;
            if (route) {
                mapper_release();
                settings_pad_reset();
            } else {
                reset_mapper();
            }
            g.ignore = g.raw_buttons;
            s.buttons &= ~g.ignore;
            g.pad = s;
        }
        if (route) {
            if (settings_pad(s.buttons, now) == SETTINGS_PAD_KEYBOARD && g.mode == MODE_DESKTOP)
                enter_keyboard();
            if (g.mode == MODE_DESKTOP) {
                sticks(&s, dt, 1, 0);
                glide_step(now);
            }
            break;
        }
        run_mapper(&s, now);
        /* lb waits to see whether the d-pad follows (window size); moving
         * the pointer means a drag: press it now, before the pointer moves,
         * so the drag starts where the user pressed. */
        if (g.mode == MODE_DESKTOP && pointer_moving(&s)) {
            map_event ev[MAP_MAX_EVENTS];
            int i, n = mapper_press_waiting_mouse(&g.map, now, ev, MAP_MAX_EVENTS);
            for (i = 0; i < n; i++) handle_event(&ev[i]);
        }
        if (g.mode == MODE_DESKTOP && !g.paused) {
            sticks(&s, dt, 1, 0);
            glide_step(now);
        }
        break;
    }
    case MODE_RADIAL:
        g.radial_sel = radial_pick(&s);
        run_mapper(&s, now);
        if (g.mode == MODE_RADIAL)
            radial_show(g_cfg.radial, g_cfg.radial_count, g.radial_sel);
        break;
    case MODE_KEYBOARD:
        keyboard_tick(&s, dt, now);
        break;
    case MODE_SWITCHER:
        switcher_tick(&s, now);
        break;
    case MODE_GUIDE:
        guide_tick(&s, now);
        break;
    }
    hint_update(now);
    tab_watch_update(now);
    snap_update(now);
    g.in_tick = 0;
}

static int tick_period(void)
{
    if (!g.connected || g.locked) return TICK_IDLE_MS;
    if (g.paused) return TICK_PAUSED_MS;
    /* Untouched for a few seconds: poll at 60 Hz instead of 250 Hz to save
     * power; the first press is at most one 16 ms tick late. */
    if (sys_now_ms() - s_active_ms > IDLE_AFTER_MS) return TICK_PAUSED_MS;
    return TICK_ACTIVE_MS;
}

/* ---- Tray menu ------------------------------------------------------------------ */

static void show_menu(void)
{
    tray_menu_state st;
    wchar_t prof[PROFILE_NAME_MAX];
    sys_utf8_to_wide(g.prof ? g.prof->name : "", prof, PROFILE_NAME_MAX);
    st.enabled = !g.user_paused;
    st.autostart = sys_autostart_get();
    st.magnet = !s_mag_off && g_cfg.mouse.magnet > 0.0f;
    st.profile = prof;
    /* Menus and message boxes run their own message loops; keep ticking
     * from WM_TIMER meanwhile so the controller still works in them. */
    modal_begin();
    switch (tray_menu(&st)) {
    case TRAY_CMD_ENABLED:       set_user_paused(!g.user_paused); break;
    case TRAY_CMD_SETTINGS:      open_settings(-1); break;
    case TRAY_CMD_RELOAD:        reload_config(); break;
    case TRAY_CMD_AUTOSTART:     sys_autostart_set(!st.autostart); break;
    case TRAY_CMD_MAGNET:
        if (g_cfg.mouse.magnet <= 0.0f) {
            toast_show(L"Pointer magnet is off in Settings (Pointer page)", TOAST_MS);
        } else {
            s_mag_off = !s_mag_off;
            if (s_mag_off) hover_ring_hide();
        }
        break;
    case TRAY_CMD_HELP:
        if (g.mode == MODE_GUIDE) close_guide(); else open_guide();
        break;
    case TRAY_CMD_ABOUT:         open_settings(SETTINGS_PAGE_ABOUT); break;
    case TRAY_CMD_QUIT:          PostMessageW(g.hwnd, WM_CLOSE, 0, 0); break;
    default: break;
    }
    modal_end();
}

/* ---- Window ------------------------------------------------------------------- */

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_APP_TRAY:
        switch (LOWORD(lp)) {
        case WM_CONTEXTMENU:
        case NIN_KEYSELECT:
            KillTimer(hwnd, MENU_TIMER);
            show_menu();
            break;
        case NIN_SELECT:
            /* A single click opens the menu once it is clear that no
             * second click follows; a double click opens Settings. */
            if (sys_now_ms() - g.tray_dbl_ms > (double)GetDoubleClickTime())
                SetTimer(hwnd, MENU_TIMER, GetDoubleClickTime(), NULL);
            break;
        case WM_LBUTTONDBLCLK:
            KillTimer(hwnd, MENU_TIMER);
            g.tray_dbl_ms = sys_now_ms();
            open_settings(-1);
            break;
        default:
            break;
        }
        return 0;
    case WM_APP_UIA:
        on_uia_result((unsigned)wp, lp != 0);
        return 0;
    case WM_APP_SECOND:
        toast_show(APP_NAME_W L" is already running", 2500);
        return 0;
    case WM_TIMER:
        /* Only matters while a modal loop (menu, message box) keeps the
         * main loop from running. */
        if (wp == FALLBACK_TIMER && g.modal) tick(sys_now_ms());
        if (wp == MENU_TIMER) {
            KillTimer(hwnd, MENU_TIMER);
            show_menu();
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        switch (wp) {
        case WTS_SESSION_LOCK:
        case WTS_CONSOLE_DISCONNECT:
        case WTS_REMOTE_DISCONNECT:
            g.locked = 1;
            release_everything();
            break;
        case WTS_SESSION_UNLOCK:
        case WTS_CONSOLE_CONNECT:
        case WTS_REMOTE_CONNECT:
            g.locked = 0;
            break;
        default:
            break;
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMSUSPEND) release_everything();
        return TRUE;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wp) {
            release_everything();
            if (g.pred && g.words_dirty) sys_words_save(g.pred);
            g.words_dirty = 0;
        }
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, FALLBACK_TIMER);
        KillTimer(hwnd, MENU_TIMER);
        WTSUnRegisterSessionNotification(hwnd);
        PostQuitMessage(0);
        return 0;
    default:
        if (msg == g.taskbar_created && msg != 0) {
            tray_readd();
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HANDLE make_timer(void)
{
    HANDLE t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!t) t = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
    return t;
}

static void arm_timer(HANDLE t, int ms)
{
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)ms * 10000;   /* relative, 100 ns units */
    SetWaitableTimer(t, &due, 0, NULL, NULL, FALSE);
}

static int run_loop(HANDLE timer)
{
    MSG m;
    if (timer) arm_timer(timer, tick_period());
    for (;;) {
        DWORD r = MsgWaitForMultipleObjectsEx(timer ? 1 : 0, timer ? &timer : NULL,
                                              timer ? INFINITE : TICK_ACTIVE_MS,
                                              QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (r == WAIT_OBJECT_0 && timer) {
            tick(sys_now_ms());
            arm_timer(timer, tick_period());
        } else if (r == WAIT_TIMEOUT) {
            tick(sys_now_ms());
        } else if (r == WAIT_FAILED) {
            Sleep(TICK_ACTIVE_MS);
            tick(sys_now_ms());
        }
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return (int)m.wParam;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show)
{
    static char msg[512];
    WNDCLASSEXW wc;
    HANDLE mutex, timer;
    int r, code;

    /* --install / --uninstall, then the "install or run without installing"
     * offer, both before the single-instance mutex is taken. */
    {
        int argc = 0, ec = 0;
        wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv && inst_handle_command_line(argc, argv, &ec)) { LocalFree(argv); return ec; }
        if (argv) LocalFree(argv);
    }
    inst_wait_for_previous();
    if (inst_startup_offer()) return 0;

    mutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(CLASS_NAME, NULL);
        if (other) PostMessageW(other, WM_APP_SECOND, 0, 0);
        CloseHandle(mutex);
        return 0;
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    g.inst = inst;
    g.toggle_press_ms = -1.0;

    if (!sys_init()) {
        MessageBoxW(NULL, L"Could not find a folder for the settings file.", APP_NAME_W, MB_OK | MB_ICONERROR);
        return 1;
    }
    r = sys_config_load(&g_cfg, msg, sizeof msg, 0);

    ZeroMemory(&wc, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = CLASS_NAME;
    if (!RegisterClassExW(&wc)) return 1;
    g.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, CLASS_NAME, APP_NAME_W, WS_POPUP,
                             0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (!g.hwnd) return 1;

    g.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    if (g.taskbar_created)
        ChangeWindowMessageFilterEx(g.hwnd, g.taskbar_created, MSGFLT_ALLOW, NULL);

    if (!ui_init(inst)) {
        MessageBoxW(NULL, L"Could not create the on-screen windows.", APP_NAME_W, MB_OK | MB_ICONERROR);
        DestroyWindow(g.hwnd);
        return 1;
    }
    {
        settings_host h;
        memset(&h, 0, sizeof h);
        h.apply = apply_new_config;
        h.save = host_save;
        h.autostart_get = sys_autostart_get;
        h.autostart_set = sys_autostart_set;
        h.config_path = sys_config_path;
        h.open_path = sys_open;
        h.running_installed = inst_running_installed;
        h.installed_version = host_installed_version;
        h.install = host_install;
        h.uninstall = host_uninstall;
        settings_set_host(&h);
    }
    tray_add(g.hwnd, WM_APP_TRAY, inst);
    g.uia_ok = uia_start(g.hwnd, WM_APP_UIA);
    g.fg_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, on_foreground,
                                0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    WTSRegisterSessionNotification(g.hwnd, NOTIFY_FOR_THIS_SESSION);

    open_predict();
    g.prof = config_match(&g_cfg, "");
    reset_mapper();
    g.user_paused = g_cfg.start_enabled ? 0 : 1;
    g.paused = g.user_paused;
    g.last_tick = sys_now_ms();
    g.next_words = g.last_tick + WORDS_EVERY_MS;
    g.next_config = g.last_tick + CONFIG_EVERY_MS;
    update_tip();

    if (r != 0) show_config_result(r, msg);
    else if (guide_seen()) toast_show(APP_NAME_W L" is running  \x00B7  back + start: controls", 3000);
    if (!guide_seen()) open_guide();   /* first start: show what every button does */

    timer = make_timer();
    code = run_loop(timer);

    /* Shutdown: nothing may stay pressed. */
    release_everything();
    padx_rumble_stop();
    if (timer) CloseHandle(timer);
    uia_stop();
    if (g.fg_hook) UnhookWinEvent(g.fg_hook);
    ui_shutdown();
    tray_remove();
    save_words();
    if (g.pred) predict_free(g.pred);
    if (IsWindow(g.hwnd)) DestroyWindow(g.hwnd);
    CoUninitialize();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return code;
}
