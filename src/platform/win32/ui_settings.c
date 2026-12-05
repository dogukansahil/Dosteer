/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Settings window. A normal top-level window (taskbar button, resizable,
 * dark title bar) whose client area is drawn on the overlay canvas and
 * copied to the window in one blit, so it never flickers.
 *
 * The drawing is immediate mode: one function walks the current page,
 * registers every control that can take focus (with its rectangle) and, when
 * given a graphics object, paints it. Focus, hover and the open dialog are
 * remembered by identity (kind, id, a, b), not by index, so they survive any
 * change in layout. Navigation with the d-pad or the arrow keys is spatial:
 * it moves to the nearest control in that direction.
 *
 * Every change goes to a copy of the settings, is handed to the program at
 * once (host apply) and saved after a short pause (host save). The host
 * functions are given by main.c, so this file links into the preview tool
 * without the rest of the program.
 *
 * Buttons are drawn and named by position only (south, east, lb, ...): the
 * four-dot diamond for the face buttons, a plus shape for the d-pad, a text
 * chip for the rest.
 */
#include "platform/win32/ui_internal.h"
#include "platform/win32/settings.h"
#include "platform/win32/rt_res.h"
#include "core/catalog.h"
#include "version.h"
#include <dwmapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* Not in ui_gdip.h; exported by every gdiplus.dll. */
__declspec(dllimport) GpStatus WINAPI GdipSetClipRect(GpGraphics *g, REAL x, REAL y, REAL w, REAL h, INT mode);
__declspec(dllimport) GpStatus WINAPI GdipResetClip(GpGraphics *g);
#define CLIP_REPLACE   0
#define CLIP_INTERSECT 1

#define SET_CLASS     L"DosteerSettings"
#define WM_SET_DEFER  (WM_APP + 40)   /* run a button's work outside the controller tick */

/* Design sizes in DIPs (scaled by the monitor's DPI). */
#define BASE_W       1200.0f
#define BASE_H        820.0f
#define MIN_W         980.0f
#define MIN_H         640.0f
#define SIDE_W        268.0f
#define FOOT_H         64.0f
#define PAD            40.0f
#define MAX_CONTENT  1000.0f
#define ROW_H          74.0f
#define ROW_H1         62.0f
#define ROW_GAP         6.0f
#define CTRL_H         44.0f
#define TITLE_PX       32.0f
#define LABEL_PX       19.0f
#define DESC_PX        15.0f
#define CTRL_PX        17.0f
#define SECTION_PX     16.0f
#define RADIUS         10.0f

#define SAVE_DELAY_MS 400
#define TIMER_SAVE      1
#define TIMER_ANIM      2
#define ANIM_MS        15

#define MAX_ITEMS     700
#define MAX_APPS       48
#define EDIT_MAX       64

/* Colours (RGB; alpha given per use). */
#define C_BG       0x0F1114u
#define C_SIDE     0x15171Bu
#define C_CARD     0x1B1E24u
#define C_CARD_HI  0x252931u
#define C_SUB      0x171A1Fu
#define C_FIELD    0x0C0E11u
#define C_CTRL     0x2A2E36u
#define C_CTRL_HI  0x353A44u
#define C_EDGE     0x3A3F48u
#define C_SIDE_TXT 0xC3C9D2u
#define C_SECTION  0xAEB6C2u
#define C_WARN     0xF0B44Cu
#define C_DANGER   0xEF6B62u
#define C_OK       0x6CCB8Bu

enum { IK_NONE, IK_PAGE, IK_TOGGLE, IK_SLIDER, IK_CHOICE, IK_BUTTON, IK_CHIP, IK_PROFILE, IK_ACTION,
       IK_TEXT, IK_M };
enum { Z_SIDE, Z_PAGE, Z_MODAL, Z_MLIST };
enum { MD_NONE, MD_ACTION, MD_KEYS, MD_APPS, MD_BUTTON, MD_CONFIRM };
enum { T_TAP, T_HOLD, T_LAYER, T_RADIAL };
enum { P_ADD_FS, P_ADD_PAUSE, P_ADD_MATCH, P_NEW_PROFILE };
enum { C_DEL_PROFILE, C_RESET_PROFILE, C_RESET_ALL };
enum { BS_SECONDARY, BS_PRIMARY, BS_DANGER };
enum { F_MS, F_PXS, F_SEC, F_X, F_PCT, F_NUM1, F_RATE };
enum { M_CTRL = 1, M_ALT = 2, M_SHIFT = 4, M_WIN = 8 };
#define F_DISABLED 1

enum {
    ID_NONE,
    /* toggles */
    ID_ENABLED, ID_AUTOSTART, ID_RUMBLE, ID_PAUSE_FS, ID_LEARN, ID_SMOOTH, ID_INVERT,
    /* sliders */
    ID_HOLD_MS, ID_TOGGLE_MS, ID_SPEED, ID_ACCEL_TIME, ID_ACCEL_BOOST, ID_PRECISION, ID_SCROLL,
    ID_LDZ, ID_LCURVE, ID_RDZ, ID_RCURVE,
    /* choices */
    ID_LAYOUT, ID_MAGNET, ID_LSTICK, ID_RSTICK,
    /* lists of program names */
    ID_LIST_FS, ID_LIST_PAUSE, ID_LIST_MATCH,
    /* buttons */
    ID_ADD_APP, ID_ADD_PROFILE, ID_DEL_PROFILE, ID_RESET_PROFILE, ID_ADD_LAYER, ID_DEL_LAYER,
    ID_INSTALL, ID_UNINSTALL, ID_WEBSITE, ID_OPEN_FOLDER, ID_OPEN_FILE, ID_RESET_ALL,
    /* text fields */
    ID_TXT_PROFILE, ID_TXT_LAYER, ID_TXT_RADIAL,
    /* action chips */
    ID_ACT_TAP, ID_ACT_HOLD, ID_ACT_LAYER, ID_ACT_RADIAL,
    /* dialogs */
    ID_M_GROUP, ID_M_ENTRY, ID_M_NOTHING, ID_M_KEYS, ID_M_MOD, ID_M_KEY, ID_M_USE, ID_M_CANCEL,
    ID_M_APP, ID_M_BUTTON, ID_M_YES
};

typedef struct { short kind, id, a, b; } skey;

typedef struct {
    short kind, id, a, b;
    unsigned char zone, flags;
    float x, y, w, h;      /* screen pixels */
    float top;             /* zone coordinates, for scrolling into view */
    float ax, aw;          /* slider track or choice segments */
} sitem;

typedef struct {
    HWND     hwnd;
    config   cfg;
    float    s;
    int      w, h;                 /* client pixels */
    int      page, prof;
    skey     focus, hover, ret_focus, ret_focus2;
    int      has_focus, has_hover, visible_focus;
    float    scroll, scroll_to, max_scroll, view_h;
    float    mscroll, mscroll_to, mmax_scroll, ml_y0, ml_y1;
    int      modal, m_purpose, m_group, m_mods, m_key, m_button;
    int      t_kind, t_btn, t_mod, t_slot;
    wchar_t  edit[EDIT_MAX];
    int      edit_len, caret, edit_on;
    skey     edit_key;
    wchar_t  pend_hi;
    wchar_t  edit_err[96];
    char     apps[MAX_APPS][64];
    int      napps;
    wchar_t  status[192];
    int      status_kind;          /* 0 muted, 1 ok, 2 error */
    int      dirty;
    int      autostart, installed, running_installed;
    wchar_t  inst_ver[32];
    unsigned pad_prev;
    int      rep_dir, rep_count;
    double   rep_next;
    int      drag;
    skey     drag_key;
    int      mx, my, tracking;
    int      debug;
    sitem    items[MAX_ITEMS];
    int      nitems;
} sstate;

static sstate        S;      /* the window */
static sstate        D;      /* debug renders */
static settings_host H;
static ui_canvas     win_cv;
static int           registered;

static const wchar_t *const page_side[SETTINGS_PAGE_COUNT] = {
    L"General", L"Pointer", L"Buttons", L"Command menu", L"About"
};

/* Buttons in the order the Buttons page lists them. */
static const int button_order[PAD_BUTTON_COUNT] = {
    PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
    PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_BACK, PAD_START, PAD_LSTICK, PAD_RSTICK
};

/* ---- Small helpers --------------------------------------------------------- */

static void txt(GpGraphics *g, const wchar_t *t, float x, float y, float w, float h, float px, int wt,
                DWORD rgb, int al)
{
    if (g && t && t[0] && w > 1.0f) ui_text(g, t, -1, x, y, w, h, px, wt, ui_argb(255, rgb), al, 0);
}

static void txt_wrap(GpGraphics *g, const wchar_t *t, float x, float y, float w, float h, float px, DWORD rgb)
{
    if (g && t && t[0] && w > 1.0f) ui_text(g, t, -1, x, y, w, h, px, UI_W_REGULAR, ui_argb(255, rgb), UI_AL_LEFT, 1);
}

static float tw(const wchar_t *t, float px, int wt)
{
    return ui_text_width(NULL, t, -1, px, wt);
}

static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }

static int key_eq(skey k, int kind, int id, int a, int b)
{
    return k.kind == kind && k.id == id && k.a == a && k.b == b;
}

static skey mkkey(int kind, int id, int a, int b)
{
    skey k;
    k.kind = (short)kind; k.id = (short)id; k.a = (short)a; k.b = (short)b;
    return k;
}

static skey item_key(const sitem *it) { return mkkey(it->kind, it->id, it->a, it->b); }

static void wcopy(wchar_t *dst, int cap, const wchar_t *src)
{
    if (cap <= 0) return;
    wcsncpy(dst, src ? src : L"", (size_t)cap - 1);
    dst[cap - 1] = 0;
}

/* Positional names only (never maker letters, colours or symbols). */
static const wchar_t *btn_name(int b)
{
    static const wchar_t *const n[PAD_BUTTON_COUNT] = {
        L"south", L"east", L"west", L"north", L"lb", L"rb", L"lt", L"rt", L"back", L"start",
        L"lstick", L"rstick", L"up", L"down", L"left", L"right"
    };
    return b >= 0 && b < PAD_BUTTON_COUNT ? n[b] : L"?";
}

/* Plain words for the buttons drawn as a name chip. */
static const wchar_t *btn_words(int b)
{
    switch (b) {
    case PAD_LB:     return L"Left shoulder";
    case PAD_RB:     return L"Right shoulder";
    case PAD_LT:     return L"Left trigger";
    case PAD_RT:     return L"Right trigger";
    case PAD_BACK:   return L"Back";
    case PAD_START:  return L"Start";
    case PAD_LSTICK: return L"Left stick";
    case PAD_RSTICK: return L"Right stick";
    default:         return btn_name(b);
    }
}

static int is_face(int b) { return b == PAD_SOUTH || b == PAD_EAST || b == PAD_WEST || b == PAD_NORTH; }
static int is_dpad(int b) { return b == PAD_UP || b == PAD_DOWN || b == PAD_LEFT || b == PAD_RIGHT; }

/* A small plus shape with one arm lit (dir: PAD_UP..PAD_RIGHT, or -1). */
static void dpad_plus(GpGraphics *g, float cx, float cy, float size, int dir, float s)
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

#define CHIP_PX 15.0f
#define CHIP_H  26.0f

static float name_chip_w(const wchar_t *name, float s)
{
    return tw(name, CHIP_PX * s, UI_W_SEMIBOLD) + 18.0f * s;
}

static void name_chip(GpGraphics *g, const wchar_t *name, float cx, float cy, float s, DWORD fill)
{
    float w = name_chip_w(name, s), h = CHIP_H * s;
    ui_fill_round(g, cx - w / 2, cy - h / 2, w, h, h / 2, ui_argb(255, fill));
    ui_stroke_round(g, cx - w / 2 + 0.5f, cy - h / 2 + 0.5f, w - 1, h - 1, h / 2, 1.0f, ui_argb(30, 0xFFFFFF));
    txt(g, name, cx - w / 2, cy - h / 2, w, h, CHIP_PX * s, UI_W_SEMIBOLD, UI_C_TEXT, UI_AL_CENTER);
}

/* Width a button glyph takes. */
static float btn_glyph_w(int b, float s)
{
    if (is_face(b) || is_dpad(b)) return 28.0f * s;
    return name_chip_w(btn_name(b), s);
}

static void btn_glyph(GpGraphics *g, int b, float cx, float cy, float s)
{
    if (is_face(b)) {
        int face = b == PAD_NORTH ? 0 : b == PAD_EAST ? 1 : b == PAD_SOUTH ? 2 : 3;
        ui_face_glyph(g, cx, cy, 13.0f * s, face, ui_argb(255, UI_C_ACCENT2), ui_argb(255, UI_C_FAINT));
    } else if (is_dpad(b)) {
        dpad_plus(g, cx, cy, 24.0f * s, b, s);
    } else {
        name_chip(g, btn_name(b), cx, cy, s, C_CTRL);
    }
}

static void check_mark(GpGraphics *g, float cx, float cy, float size, float s, ARGB c)
{
    GpPointF p[3];
    p[0].X = cx - size * 0.45f; p[0].Y = cy;
    p[1].X = cx - size * 0.12f; p[1].Y = cy + size * 0.32f;
    p[2].X = cx + size * 0.48f; p[2].Y = cy - size * 0.36f;
    ui_polyline(g, p, 3, 2.4f * s, c);
}

static void chevron(GpGraphics *g, float cx, float cy, float size, float s, ARGB c)
{
    GpPointF p[3];
    p[0].X = cx - size * 0.25f; p[0].Y = cy - size * 0.5f;
    p[1].X = cx + size * 0.25f; p[1].Y = cy;
    p[2].X = cx - size * 0.25f; p[2].Y = cy + size * 0.5f;
    ui_polyline(g, p, 3, 2.0f * s, c);
}

static void x_mark(GpGraphics *g, float cx, float cy, float size, float s, ARGB c)
{
    float h = size / 2;
    ui_line(g, cx - h, cy - h, cx + h, cy + h, 1.8f * s, c);
    ui_line(g, cx - h, cy + h, cx + h, cy - h, 1.8f * s, c);
}

static void plus_mark(GpGraphics *g, float cx, float cy, float size, float s, ARGB c)
{
    float h = size / 2;
    ui_line(g, cx - h, cy, cx + h, cy, 2.0f * s, c);
    ui_line(g, cx, cy - h, cx, cy + h, 2.0f * s, c);
}

/* The app mark, as in the program icon (tools/icon_art.h): a blue tile
 * with a ring and four dots, a stick and the face buttons. */
static void app_mark(GpGraphics *g, float x, float y, float size, float s)
{
    const ARGB white = ui_argb(255, 0xFFFFFF);
    float dx = x + size * 0.715f, dy = y + size * 0.5f, off = size * 0.135f, r = size * 0.062f;
    (void)s;
    ui_fill_round(g, x, y, size, size, size * 0.22f, ui_argb(255, 0x1A7DB8u));
    ui_stroke_circle(g, x + size * 0.29f, y + size * 0.5f, size * 0.14f, size * 0.08f, white);
    ui_fill_circle(g, dx, dy - off, r, white);
    ui_fill_circle(g, dx + off, dy, r, white);
    ui_fill_circle(g, dx, dy + off, r, white);
    ui_fill_circle(g, dx - off, dy, r, white);
}

/* ---- Settings access ------------------------------------------------------- */

typedef struct {
    int            id;
    const wchar_t *label, *desc;
    float          lo, hi, step;
    int            fmt;
} slider_def;

static const slider_def sliders[] = {
    { ID_HOLD_MS, L"Hold time", L"How long a press must last to count as a hold", 150, 1500, 25, F_MS },
    { ID_TOGGLE_MS, L"Pause hold time", L"How long to hold the pause button", 300, 3000, 100, F_MS },
    { ID_SPEED, L"Pointer speed", L"Speed with the stick pushed all the way", 200, 5000, 100, F_PXS },
    { ID_ACCEL_TIME, L"Acceleration time", L"Time at full push until the pointer is fastest", 0, 2, 0.1f, F_SEC },
    { ID_ACCEL_BOOST, L"Acceleration boost", L"How much faster it gets", 1, 4, 0.1f, F_X },
    { ID_PRECISION, L"Precision speed", L"Speed with the precision button held", 0.05f, 1, 0.05f, F_PCT },
    { ID_SCROLL, L"Scroll speed", L"Wheel steps per second at full push", 1, 60, 1, F_RATE },
    { ID_LDZ, L"Dead zone", L"Small movements near the centre are ignored", 0, 0.5f, 0.01f, F_PCT },
    { ID_LCURVE, L"Response curve", L"Higher is gentler near the centre", 1, 4, 0.1f, F_NUM1 },
    { ID_RDZ, L"Dead zone", L"Small movements near the centre are ignored", 0, 0.5f, 0.01f, F_PCT },
    { ID_RCURVE, L"Response curve", L"Higher is gentler near the centre", 1, 4, 0.1f, F_NUM1 },
};

static const slider_def *slider_find(int id)
{
    size_t i;
    for (i = 0; i < sizeof sliders / sizeof sliders[0]; i++)
        if (sliders[i].id == id) return &sliders[i];
    return NULL;
}

static float slider_get(const sstate *st, int id)
{
    const config *c = &st->cfg;
    switch (id) {
    case ID_HOLD_MS:     return (float)c->timing.hold_ms;
    case ID_TOGGLE_MS:   return (float)c->timing.toggle_ms;
    case ID_SPEED:       return c->mouse.speed;
    case ID_ACCEL_TIME:  return c->mouse.accel_time;
    case ID_ACCEL_BOOST: return c->mouse.accel_boost;
    case ID_PRECISION:   return c->mouse.precision;
    case ID_SCROLL:      return c->mouse.scroll_speed;
    case ID_LDZ:         return c->left.deadzone;
    case ID_LCURVE:      return c->left.curve;
    case ID_RDZ:         return c->right.deadzone;
    case ID_RCURVE:      return c->right.curve;
    default:             return 0;
    }
}

static void slider_set(sstate *st, int id, float v)
{
    config *c = &st->cfg;
    switch (id) {
    case ID_HOLD_MS:     c->timing.hold_ms = (int)lroundf(v); break;
    case ID_TOGGLE_MS:   c->timing.toggle_ms = (int)lroundf(v); break;
    case ID_SPEED:       c->mouse.speed = v; break;
    case ID_ACCEL_TIME:  c->mouse.accel_time = v; break;
    case ID_ACCEL_BOOST: c->mouse.accel_boost = v; break;
    case ID_PRECISION:   c->mouse.precision = v; break;
    case ID_SCROLL:      c->mouse.scroll_speed = v; break;
    case ID_LDZ:         c->left.deadzone = v; break;
    case ID_LCURVE:      c->left.curve = v; break;
    case ID_RDZ:         c->right.deadzone = v; break;
    case ID_RCURVE:      c->right.curve = v; break;
    default: break;
    }
}

static float snap_value(const slider_def *d, float v)
{
    v = d->lo + roundf((v - d->lo) / d->step) * d->step;
    if (v < d->lo) v = d->lo;
    if (v > d->hi) v = d->hi;
    /* keep tenths exact for display and for the file */
    if (d->step < 1.0f) v = roundf(v * 1000.0f) / 1000.0f;
    return v;
}

static void fmt_value(const slider_def *d, float v, wchar_t *out, int cap)
{
    switch (d->fmt) {
    case F_MS:   _snwprintf(out, (size_t)cap, L"%d ms", (int)lroundf(v)); break;
    case F_PXS:  _snwprintf(out, (size_t)cap, L"%d px/s", (int)lroundf(v)); break;
    case F_SEC:
        if (v < 0.001f) _snwprintf(out, (size_t)cap, L"Off");
        else _snwprintf(out, (size_t)cap, L"%.1f s", v);
        break;
    case F_X:    _snwprintf(out, (size_t)cap, L"%.1fx", v); break;
    case F_PCT:  _snwprintf(out, (size_t)cap, L"%d %%", (int)lroundf(v * 100.0f)); break;
    case F_NUM1: _snwprintf(out, (size_t)cap, L"%.1f", v); break;
    case F_RATE: _snwprintf(out, (size_t)cap, L"%d per s", (int)lroundf(v)); break;
    default:     out[0] = 0; break;
    }
    out[cap - 1] = 0;
}

static int toggle_get(const sstate *st, int id)
{
    const config *c = &st->cfg;
    switch (id) {
    case ID_ENABLED:   return c->start_enabled;
    case ID_AUTOSTART: return st->autostart;
    case ID_RUMBLE:    return c->rumble;
    case ID_PAUSE_FS:  return c->pause_fullscreen;
    case ID_LEARN:     return c->learn_words;
    case ID_SMOOTH:    return c->mouse.smooth_scroll;
    case ID_INVERT:    return c->mouse.scroll_invert;
    default:           return 0;
    }
}

/* ---- Choices ---- */

static const wchar_t *const layout_names[] = { L"Auto", L"English", L"Turkish" };
static const char *const layout_vals[] = { "auto", "en", "tr" };
static const wchar_t *const magnet_names[] = { L"Off", L"Normal", L"Strong" };
static const wchar_t *const stick_names[] = { L"Pointer", L"Scroll", L"Nothing" };
static const int stick_vals[] = { STICK_MOUSE, STICK_SCROLL, STICK_NONE };

static int choice_count(int id)
{
    (void)id;
    return 3;
}

static const wchar_t *choice_name(int id, int i)
{
    switch (id) {
    case ID_LAYOUT: return layout_names[i];
    case ID_MAGNET: return magnet_names[i];
    default:        return stick_names[i];
    }
}

static int choice_get(const sstate *st, int id)
{
    const config *c = &st->cfg;
    const profile *p = &c->profiles[st->prof];
    int i;
    switch (id) {
    case ID_LAYOUT:
        for (i = 0; i < 3; i++)
            if (!strcmp(c->keyboard_lang, layout_vals[i])) return i;
        return 0;
    case ID_MAGNET: {
        int m = (int)lroundf(c->mouse.magnet);
        return m < 0 ? 0 : m > 2 ? 2 : m;
    }
    case ID_LSTICK:
    case ID_RSTICK: {
        int role = id == ID_LSTICK ? p->left_stick : p->right_stick;
        for (i = 0; i < 3; i++)
            if (stick_vals[i] == role) return i;
        return 2;
    }
    default: return 0;
    }
}

static void choice_set(sstate *st, int id, int v)
{
    config *c = &st->cfg;
    profile *p = &c->profiles[st->prof];
    if (v < 0) v = 0;
    if (v > 2) v = 2;
    switch (id) {
    case ID_LAYOUT:
        memset(c->keyboard_lang, 0, sizeof c->keyboard_lang);
        strcpy(c->keyboard_lang, layout_vals[v]);
        break;
    case ID_MAGNET: c->mouse.magnet = (float)v; break;
    case ID_LSTICK: p->left_stick = (unsigned char)stick_vals[v]; break;
    case ID_RSTICK: p->right_stick = (unsigned char)stick_vals[v]; break;
    default: break;
    }
}

/* ---- Lists of program names (space separated, lowercase) ---- */

static char *list_buf(sstate *st, int id, size_t *cap)
{
    char *b;
    size_t n;
    switch (id) {
    case ID_LIST_FS:    b = st->cfg.fullscreen_apps; n = sizeof st->cfg.fullscreen_apps; break;
    case ID_LIST_PAUSE: b = st->cfg.pause_apps; n = sizeof st->cfg.pause_apps; break;
    default:            b = st->cfg.profiles[st->prof].match; n = sizeof st->cfg.profiles[0].match; break;
    }
    if (cap) *cap = n;
    return b;
}

/* i-th name into out; returns 0 if there is none. */
static int list_get(const char *list, int i, char *out, size_t cap)
{
    const char *p = list;
    while (*p) {
        const char *e;
        size_t n;
        while (*p == ' ') p++;
        if (!*p) break;
        e = p;
        while (*e && *e != ' ') e++;
        if (i == 0) {
            n = (size_t)(e - p);
            if (n >= cap) n = cap - 1;
            memcpy(out, p, n);
            out[n] = 0;
            return 1;
        }
        i--;
        p = e;
    }
    return 0;
}

static int list_count(const char *list)
{
    char tmp[64];
    int n = 0;
    while (list_get(list, n, tmp, sizeof tmp)) n++;
    return n;
}

static int list_has(const char *list, const char *name)
{
    char tmp[64];
    int i;
    for (i = 0; list_get(list, i, tmp, sizeof tmp); i++)
        if (!strcmp(tmp, name)) return 1;
    return 0;
}

static void list_remove(char *list, size_t cap, int idx)
{
    char out[512], tmp[64];
    size_t n = 0;
    int i;
    out[0] = 0;
    for (i = 0; list_get(list, i, tmp, sizeof tmp); i++) {
        size_t k = strlen(tmp);
        if (i == idx) continue;
        if (n + k + 2 > sizeof out) break;
        if (n) out[n++] = ' ';
        memcpy(out + n, tmp, k);
        n += k;
        out[n] = 0;
    }
    memset(list, 0, cap);
    if (n >= cap) n = cap - 1;
    memcpy(list, out, n);
}

/* Returns 0 if it does not fit. */
static int list_add(char *list, size_t cap, const char *name)
{
    size_t n = strlen(list), k = strlen(name);
    if (!k || list_has(list, name)) return 1;
    if (n + k + 2 > cap) return 0;
    if (n) list[n++] = ' ';
    memcpy(list + n, name, k);
    list[n + k] = 0;
    return 1;
}

/* ---- Actions ---- */

static profile *cur_prof(sstate *st) { return &st->cfg.profiles[st->prof]; }

static action *target_action(sstate *st, int kind, int btn, int mod, int slot)
{
    profile *p = cur_prof(st);
    switch (kind) {
    case T_TAP:    return &p->base[btn].tap;
    case T_HOLD:   return &p->base[btn].hold;
    case T_LAYER:  return &p->layer[mod][btn];
    default:       return &st->cfg.radial[slot].act;
    }
}

static action *cur_target(sstate *st)
{
    return target_action(st, st->t_kind, st->t_btn, st->t_mod, st->t_slot);
}

static void action_text(const action *a, wchar_t *out, int cap)
{
    char buf[96];
    int i;
    if (a->type == ACT_NONE) { wcopy(out, cap, L"Nothing"); return; }
    i = catalog_find(a);
    if (i >= 0) catalog_label(i, buf, sizeof buf);
    else action_label(a, buf, sizeof buf);
    ui_utf8_to_w(buf, out, cap);
}

/* A key with no Ctrl, Alt or Win types a character: a letter, a digit or a space. */
static int types_letter(const action *a)
{
    int i, k;
    if (a->type != ACT_KEYS || a->nkeys == 0) return 0;
    for (i = 0; i < a->nkeys - 1; i++)
        if (a->keys[i] == KEY_CTRL || a->keys[i] == KEY_ALT || a->keys[i] == KEY_SUPER) return 0;
    k = a->keys[a->nkeys - 1];
    return (k >= KEY_A && k <= KEY_9) || k == KEY_SPACE;
}

/* The default profile applies in every app: a face or d-pad button that
 * types a character there is almost always a surprise. */
static int letter_warning(sstate *st, int b)
{
    const profile *p = cur_prof(st);
    if (st->prof != 0 || !(is_face(b) || is_dpad(b))) return 0;
    return types_letter(&p->base[b].tap) || types_letter(&p->base[b].hold);
}

/* "Ctrl", "Page up", "F5", "Win": a key's name for people. */
static void key_text(int k, wchar_t *out, int cap)
{
    const char *n = key_name((key_code)k);
    int i = 0;
    if (k == KEY_SUPER) { wcopy(out, cap, L"Win"); return; }
    if (k == KEY_ESCAPE) { wcopy(out, cap, L"Esc"); return; }
    if (k == KEY_CONTEXT_MENU) { wcopy(out, cap, L"Menu key"); return; }
    for (; *n && i < cap - 1; n++, i++) {
        wchar_t c = (wchar_t)(*n == '_' ? ' ' : *n);
        if (i == 0 && c >= L'a' && c <= L'z') c = (wchar_t)(c - L'a' + L'A');
        out[i] = c;
    }
    out[i] = 0;
}

static const int mod_keys[4] = { KEY_CTRL, KEY_ALT, KEY_SHIFT, KEY_SUPER };
static const wchar_t *const mod_names[4] = { L"Ctrl", L"Alt", L"Shift", L"Win" };

static int builder_count(const sstate *st)
{
    int i, n = st->m_key ? 1 : 0;
    for (i = 0; i < 4; i++)
        if (st->m_mods & (1 << i)) n++;
    return n;
}

static int builder_action(const sstate *st, action *out)
{
    char text[128];
    int i, n = builder_count(st);
    if (n == 0 || n > ACTION_MAX_KEYS) return 0;
    strcpy(text, "keys ");
    n = 0;
    for (i = 0; i < 4; i++) {
        if (!(st->m_mods & (1 << i))) continue;
        if (n++) strcat(text, "+");
        strcat(text, key_name((key_code)mod_keys[i]));
    }
    if (st->m_key) {
        if (n) strcat(text, "+");
        strcat(text, key_name((key_code)st->m_key));
    }
    return action_parse(out, text) == 0;
}

static void builder_preview(const sstate *st, wchar_t *out, int cap)
{
    wchar_t k[32];
    int i, n = 0;
    out[0] = 0;
    for (i = 0; i < 4; i++) {
        if (!(st->m_mods & (1 << i))) continue;
        if (n++) wcsncat(out, L" + ", (size_t)cap - wcslen(out) - 1);
        wcsncat(out, mod_names[i], (size_t)cap - wcslen(out) - 1);
    }
    if (st->m_key) {
        key_text(st->m_key, k, 32);
        if (n) wcsncat(out, L" + ", (size_t)cap - wcslen(out) - 1);
        wcsncat(out, k, (size_t)cap - wcslen(out) - 1);
    }
}

/* Keys offered in the key grid: everything except the modifiers. */
static int grid_key(int i)
{
    int k, n = 0;
    for (k = KEY_A; k < KEY_COUNT; k++) {
        if (key_is_modifier((key_code)k)) continue;
        if (n++ == i) return k;
    }
    return 0;
}

static int grid_count(void)
{
    int k, n = 0;
    for (k = KEY_A; k < KEY_COUNT; k++)
        if (!key_is_modifier((key_code)k)) n++;
    return n;
}

/* ---- Text fields ---- */

static char *field_buf(sstate *st, int id, int a, int b, size_t *maxbytes)
{
    switch (id) {
    case ID_TXT_PROFILE:
        *maxbytes = PROFILE_NAME_MAX - 1;
        return cur_prof(st)->name;
    case ID_TXT_LAYER:
        *maxbytes = LAYER_LABEL_MAX - 1;
        return cur_prof(st)->layer_label[a][b];
    default:
        *maxbytes = RADIAL_LABEL_MAX - 1;
        return st->cfg.radial[a].label;
    }
}

static int field_rejects(int id, wchar_t c)
{
    if (c < 32 || c == 127) return 1;
    if (id == ID_TXT_PROFILE) return c == L']';
    return c == L'|' || c == L';';
}

/* ---- Item registry ---------------------------------------------------------- */

typedef struct {
    sstate     *st;
    GpGraphics *g;          /* NULL: layout only */
    float       s;
    float       x, w;       /* column */
    float       y;          /* running y in zone coordinates */
    float       off;        /* screen y = zone y + off */
    float       c0, c1;     /* visible screen y range */
    int         zone;
} lc;

static int add_item(lc *L, int kind, int id, int a, int b, float x, float y, float w, float h, int flags)
{
    sstate *st = L->st;
    sitem *it;
    if (st->nitems >= MAX_ITEMS) return -1;
    it = &st->items[st->nitems];
    memset(it, 0, sizeof *it);
    it->kind = (short)kind; it->id = (short)id; it->a = (short)a; it->b = (short)b;
    it->zone = (unsigned char)L->zone;
    it->flags = (unsigned char)flags;
    it->x = x; it->y = y + L->off; it->w = w; it->h = h;
    it->top = y;
    return st->nitems++;
}

static int vis(const lc *L, float y, float h)
{
    return L->g && y + L->off < L->c1 && y + h + L->off > L->c0;
}

static int is_focus(const sstate *st, int kind, int id, int a, int b)
{
    return st->has_focus && key_eq(st->focus, kind, id, a, b);
}

static int is_hover(const sstate *st, int kind, int id, int a, int b)
{
    return st->has_hover && key_eq(st->hover, kind, id, a, b);
}

/* Hover look: the item under the pointer, or the focused one while the
 * d-pad or keyboard is in use. */
static int is_lit(const sstate *st, int kind, int id, int a, int b)
{
    if (st->visible_focus) return is_focus(st, kind, id, a, b);
    return is_hover(st, kind, id, a, b);
}

static int in_layer(const sstate *st, const sitem *it)
{
    if (st->modal) return it->zone == Z_MODAL || it->zone == Z_MLIST;
    return it->zone == Z_SIDE || it->zone == Z_PAGE;
}

static int navigable(const sstate *st, const sitem *it)
{
    return it->kind != IK_NONE && !(it->flags & F_DISABLED) && in_layer(st, it);
}

static int find_key(const sstate *st, skey k)
{
    int i;
    for (i = 0; i < st->nitems; i++)
        if (key_eq(k, st->items[i].kind, st->items[i].id, st->items[i].a, st->items[i].b)) return i;
    return -1;
}

static int focus_index(const sstate *st)
{
    int i;
    if (!st->has_focus) return -1;
    i = find_key(st, st->focus);
    return i >= 0 && navigable(st, &st->items[i]) ? i : -1;
}

/* Screen point inside the visible part of an item's zone. */
static int zone_visible(const sstate *st, const sitem *it, float y)
{
    float foot = FOOT_H * st->s;
    if (it->zone == Z_PAGE) return y >= 0 && y < (float)st->h - foot;
    if (it->zone == Z_MLIST) return y >= st->ml_y0 && y < st->ml_y1;
    return 1;
}

static int hit(const sstate *st, int x, int y)
{
    int i;
    float fx = (float)x, fy = (float)y;
    for (i = st->nitems - 1; i >= 0; i--) {
        const sitem *it = &st->items[i];
        if (!navigable(st, it)) continue;
        if (fx >= it->x && fx < it->x + it->w && fy >= it->y && fy < it->y + it->h && zone_visible(st, it, fy))
            return i;
    }
    return -1;
}

/* ---- Painting primitives ---------------------------------------------------- */

static void focus_ring(GpGraphics *g, float x, float y, float w, float h, float r, float s)
{
    float o = 3.0f * s;
    ui_stroke_round(g, x - o, y - o, w + 2 * o, h + 2 * o, r + o, 2.6f * s, ui_argb(255, UI_C_ACCENT));
}

static void paint_switch(GpGraphics *g, float x, float cy, int on, float s)
{
    float w = 54.0f * s, h = 30.0f * s, kr = 10.0f * s;
    if (on) {
        ui_fill_round(g, x, cy - h / 2, w, h, h / 2, ui_argb(255, UI_C_ACCENT));
        ui_fill_circle(g, x + w - h / 2, cy, kr, ui_argb(255, 0xFFFFFF));
    } else {
        ui_fill_round(g, x, cy - h / 2, w, h, h / 2, ui_argb(255, C_CTRL));
        ui_stroke_round(g, x + 0.75f * s, cy - h / 2 + 0.75f * s, w - 1.5f * s, h - 1.5f * s, h / 2, 1.5f * s,
                        ui_argb(255, 0x6A717D));
        ui_fill_circle(g, x + h / 2, cy, kr - 1.5f * s, ui_argb(255, 0xC9CED6));
    }
}

static float button_w(const wchar_t *t, float s)
{
    return tw(t, CTRL_PX * s, UI_W_SEMIBOLD) + 44.0f * s;
}

/* A push button; returns its item index. */
static int button(lc *L, int id, int a, int b, float x, float y, float w, const wchar_t *t, int style, int disabled)
{
    sstate *st = L->st;
    float s = L->s, h = CTRL_H * s;
    int idx = add_item(L, IK_BUTTON, id, a, b, x, y, w, h, disabled ? F_DISABLED : 0);
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off;
        int lit = !disabled && is_lit(st, IK_BUTTON, id, a, b);
        DWORD fill, text;
        if (disabled) { fill = 0x1E2126; text = UI_C_FAINT; }
        else if (style == BS_PRIMARY) { fill = lit ? 0x5294EBu : UI_C_ACCENT; text = 0xFFFFFF; }
        else if (style == BS_DANGER) { fill = lit ? 0x4A2624u : 0x33201Fu; text = 0xFF8A82u; }
        else { fill = lit ? C_CTRL_HI : C_CTRL; text = UI_C_TEXT; }
        ui_fill_round(g, x, sy, w, h, RADIUS * s, ui_argb(255, fill));
        if (style != BS_PRIMARY || disabled)
            ui_stroke_round(g, x + 0.5f, sy + 0.5f, w - 1, h - 1, RADIUS * s, 1.0f, ui_argb(26, 0xFFFFFF));
        if (id == ID_ADD_LAYER || id == ID_ADD_APP || id == ID_ADD_PROFILE) {
            /* "+ text" */
            float tww = tw(t, CTRL_PX * s, UI_W_SEMIBOLD), gx;
            if (tww > w - 44.0f * s) tww = w - 44.0f * s;
            gx = x + (w - tww - 22.0f * s) / 2;
            if (t[0]) {
                plus_mark(g, gx + 6.0f * s, sy + h / 2, 12.0f * s, s, ui_argb(255, text));
                txt(g, t, gx + 20.0f * s, sy, tww + 4.0f * s, h, CTRL_PX * s, UI_W_SEMIBOLD, text, UI_AL_LEFT);
            } else {
                plus_mark(g, x + w / 2, sy + h / 2, 14.0f * s, s, ui_argb(255, text));
            }
        } else if (id == ID_DEL_LAYER && !t[0]) {
            x_mark(g, x + w / 2, sy + h / 2, 12.0f * s, s, ui_argb(255, UI_C_MUTED));
        } else {
            txt(g, t, x + 8.0f * s, sy, w - 16.0f * s, h, CTRL_PX * s, UI_W_SEMIBOLD, text, UI_AL_CENTER);
        }
    }
    return idx;
}

/* An action chip: what a button does; opens the picker. */
static void action_chip(lc *L, int id, int a, int b, float x, float y, float w, const action *act)
{
    sstate *st = L->st;
    float s = L->s, h = CTRL_H * s;
    add_item(L, IK_ACTION, id, a, b, x, y, w, h, 0);
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off;
        wchar_t t[96];
        int lit = is_lit(st, IK_ACTION, id, a, b);
        action_text(act, t, 96);
        ui_fill_round(g, x, sy, w, h, RADIUS * s, ui_argb(255, lit ? C_CTRL_HI : C_CTRL));
        ui_stroke_round(g, x + 0.5f, sy + 0.5f, w - 1, h - 1, RADIUS * s, 1.0f, ui_argb(26, 0xFFFFFF));
        txt(g, t, x + 16.0f * s, sy, w - 46.0f * s, h, CTRL_PX * s, UI_W_REGULAR,
            act->type == ACT_NONE ? UI_C_FAINT : UI_C_TEXT, UI_AL_LEFT);
        chevron(g, x + w - 20.0f * s, sy + h / 2, 12.0f * s, s, ui_argb(255, UI_C_MUTED));
    }
}

/* A one-line text field. Typing goes to it while it has focus. */
static void text_field(lc *L, int id, int a, int b, float x, float y, float w, const wchar_t *placeholder)
{
    sstate *st = L->st;
    float s = L->s, h = CTRL_H * s;
    add_item(L, IK_TEXT, id, a, b, x, y, w, h, 0);
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off, px = CTRL_PX * s, pad = 14.0f * s;
        int foc = is_focus(st, IK_TEXT, id, a, b);
        int editing = foc && st->edit_on && key_eq(st->edit_key, IK_TEXT, id, a, b);
        int lit = is_lit(st, IK_TEXT, id, a, b);
        wchar_t val[EDIT_MAX];
        size_t mb;
        if (editing) wcopy(val, EDIT_MAX, st->edit);
        else ui_utf8_to_w(field_buf(st, id, a, b, &mb), val, EDIT_MAX);
        ui_fill_round(g, x, sy, w, h, RADIUS * s, ui_argb(255, C_FIELD));
        if (editing)
            ui_stroke_round(g, x + 1.0f * s, sy + 1.0f * s, w - 2.0f * s, h - 2.0f * s, RADIUS * s, 2.0f * s,
                            ui_argb(255, UI_C_ACCENT));
        else
            ui_stroke_round(g, x + 0.5f, sy + 0.5f, w - 1, h - 1, RADIUS * s, 1.0f,
                            ui_argb(255, lit ? 0x5A616D : C_EDGE));
        if (!val[0]) {
            txt(g, placeholder, x + pad, sy, w - 2 * pad, h, px, UI_W_REGULAR, UI_C_FAINT, UI_AL_LEFT);
        }
        if (editing) {
            /* caret position; a trailing "|" keeps trailing spaces measured */
            wchar_t tmp[EDIT_MAX + 2];
            float cx, shift = 0, avail = w - 2 * pad;
            int n = st->caret;
            memcpy(tmp, st->edit, (size_t)n * sizeof(wchar_t));
            tmp[n] = L'|';
            tmp[n + 1] = 0;
            cx = tw(tmp, px, UI_W_REGULAR) - tw(L"|", px, UI_W_REGULAR);
            if (cx > avail - 4.0f * s) shift = cx - (avail - 4.0f * s);
            GdipSetClipRect(g, x + pad - 2.0f * s, sy, avail + 4.0f * s, h, CLIP_INTERSECT);
            if (val[0])
                ui_text(g, val, -1, x + pad - shift, sy, tw(val, px, UI_W_REGULAR) + 60.0f * s, h, px,
                        UI_W_REGULAR, ui_argb(255, UI_C_TEXT), UI_AL_LEFT, 0);
            ui_fill_round(g, x + pad + cx - shift, sy + 11.0f * s, 2.0f * s, h - 22.0f * s, 1.0f * s,
                          ui_argb(255, UI_C_ACCENT2));
            /* back to the zone's clip */
            if (L->zone == Z_PAGE || L->zone == Z_MLIST)
                GdipSetClipRect(g, 0, L->c0, (float)st->w, L->c1 - L->c0, CLIP_REPLACE);
            else
                GdipResetClip(g);
        } else if (val[0]) {
            txt(g, val, x + pad, sy, w - 2 * pad, h, px, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        }
    }
}

/* A card row with a label, an optional description and room for a
 * control of width right_w on the right. kind != IK_NONE registers the whole
 * row as one item. */
static void row_card(lc *L, float h, int kind, int id, const wchar_t *label, const wchar_t *desc, float right_w)
{
    sstate *st = L->st;
    float s = L->s;
    if (kind != IK_NONE) add_item(L, kind, id, 0, 0, L->x, L->y, L->w, h, 0);
    if (vis(L, L->y, h)) {
        GpGraphics *g = L->g;
        float y = L->y + L->off, lw = L->w - 48.0f * s - right_w;
        int lit = kind != IK_NONE && is_lit(st, kind, id, 0, 0);
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, lit ? C_CARD_HI : C_CARD));
        if (desc) {
            txt(g, label, L->x + 22.0f * s, y + h / 2 - 26.0f * s, lw, 28.0f * s, LABEL_PX * s, UI_W_REGULAR,
                UI_C_TEXT, UI_AL_LEFT);
            txt(g, desc, L->x + 22.0f * s, y + h / 2 + 1.0f * s, lw, 24.0f * s, DESC_PX * s, UI_W_REGULAR,
                UI_C_MUTED, UI_AL_LEFT);
        } else {
            txt(g, label, L->x + 22.0f * s, y, lw, h, LABEL_PX * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        }
    }
}

static void row_toggle(lc *L, int id, const wchar_t *label, const wchar_t *desc)
{
    float s = L->s, h = (desc ? ROW_H : ROW_H1) * s;
    int on = toggle_get(L->st, id);
    row_card(L, h, IK_TOGGLE, id, label, desc, 130.0f * s);
    if (vis(L, L->y, h)) {
        float y = L->y + L->off, sx = L->x + L->w - 22.0f * s - 54.0f * s;
        paint_switch(L->g, sx, y + h / 2, on, s);
        txt(L->g, on ? L"On" : L"Off", sx - 70.0f * s, y, 58.0f * s, h, CTRL_PX * s, UI_W_REGULAR,
            UI_C_MUTED, UI_AL_RIGHT);
    }
    L->y += h + ROW_GAP * s;
}

static void row_slider(lc *L, int id)
{
    sstate *st = L->st;
    const slider_def *d = slider_find(id);
    float s = L->s, h = ROW_H * s, valw = 118.0f * s;
    float trk = minf(300.0f * s, L->w * 0.34f), v, f;
    int idx;
    if (!d) return;
    v = slider_get(st, id);
    idx = st->nitems;
    row_card(L, h, IK_SLIDER, id, d->label, d->desc, trk + valw + 34.0f * s);
    if (idx < st->nitems) {
        st->items[idx].ax = L->x + L->w - 22.0f * s - valw - 18.0f * s - trk;
        st->items[idx].aw = trk;
    }
    if (vis(L, L->y, h)) {
        GpGraphics *g = L->g;
        float y = L->y + L->off, cy = y + h / 2;
        float tx = L->x + L->w - 22.0f * s - valw - 18.0f * s - trk;
        wchar_t vt[32];
        int lit = is_lit(st, IK_SLIDER, id, 0, 0);
        f = (v - d->lo) / (d->hi - d->lo);
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        ui_fill_round(g, tx, cy - 3.0f * s, trk, 6.0f * s, 3.0f * s, ui_argb(255, C_CTRL_HI));
        ui_fill_round(g, tx, cy - 3.0f * s, maxf(trk * f, 6.0f * s), 6.0f * s, 3.0f * s, ui_argb(255, UI_C_ACCENT));
        if (lit) ui_fill_circle(g, tx + trk * f, cy, 17.0f * s, ui_argb(60, UI_C_ACCENT));
        ui_fill_circle(g, tx + trk * f, cy, 11.0f * s, ui_argb(255, 0xFFFFFF));
        ui_stroke_circle(g, tx + trk * f, cy, 11.0f * s, 1.0f, ui_argb(60, 0x000000));
        fmt_value(d, v, vt, 32);
        txt(g, vt, L->x + L->w - 22.0f * s - valw, y, valw, h, CTRL_PX * s, UI_W_SEMIBOLD, UI_C_TEXT,
            UI_AL_RIGHT);
    }
    L->y += h + ROW_GAP * s;
}

static float choice_seg_w(int id, float s)
{
    int i, n = choice_count(id);
    float w = 92.0f * s;
    for (i = 0; i < n; i++) w = maxf(w, tw(choice_name(id, i), CTRL_PX * s, UI_W_SEMIBOLD) + 36.0f * s);
    return w;
}

static void row_choice(lc *L, int id, const wchar_t *label, const wchar_t *desc)
{
    sstate *st = L->st;
    float s = L->s, h = (desc ? ROW_H : ROW_H1) * s;
    int i, n = choice_count(id), cur = choice_get(st, id), idx = st->nitems;
    float sw = choice_seg_w(id, s), total = sw * (float)n + 8.0f * s;
    float sx = L->x + L->w - 22.0f * s - total;
    row_card(L, h, IK_CHOICE, id, label, desc, total);
    if (idx < st->nitems) {
        st->items[idx].ax = sx + 4.0f * s;
        st->items[idx].aw = sw;
    }
    if (vis(L, L->y, h)) {
        GpGraphics *g = L->g;
        float y = L->y + L->off, ch = 42.0f * s, cy = y + (h - ch) / 2;
        ui_fill_round(g, sx, cy, total, ch, ch / 2, ui_argb(255, C_FIELD));
        ui_stroke_round(g, sx + 0.5f, cy + 0.5f, total - 1, ch - 1, ch / 2, 1.0f, ui_argb(255, C_EDGE));
        for (i = 0; i < n; i++) {
            float x = sx + 4.0f * s + sw * (float)i;
            if (i == cur) ui_fill_round(g, x, cy + 4.0f * s, sw, ch - 8.0f * s, (ch - 8.0f * s) / 2,
                                        ui_argb(255, UI_C_ACCENT));
            txt(g, choice_name(id, i), x, cy, sw, ch, CTRL_PX * s, UI_W_SEMIBOLD,
                i == cur ? 0xFFFFFF : UI_C_MUTED, UI_AL_CENTER);
        }
    }
    L->y += h + ROW_GAP * s;
}

static void section(lc *L, const wchar_t *t)
{
    float s = L->s;
    L->y += 18.0f * s;
    if (vis(L, L->y, 30.0f * s))
        txt(L->g, t, L->x + 4.0f * s, L->y + L->off, L->w, 30.0f * s, SECTION_PX * s, UI_W_SEMIBOLD, C_SECTION,
            UI_AL_LEFT);
    L->y += 36.0f * s;
}

static void note(lc *L, const wchar_t *t, DWORD rgb)
{
    float s = L->s;
    if (vis(L, L->y, 28.0f * s))
        txt(L->g, t, L->x + 4.0f * s, L->y + L->off, L->w - 8.0f * s, 28.0f * s, DESC_PX * s, UI_W_REGULAR, rgb,
            UI_AL_LEFT);
    L->y += 30.0f * s;
}

static void page_head(lc *L, const wchar_t *title, const wchar_t *sub)
{
    float s = L->s;
    L->y += 30.0f * s;
    if (vis(L, L->y, 46.0f * s))
        txt(L->g, title, L->x, L->y + L->off, L->w, 46.0f * s, TITLE_PX * s, UI_W_BOLD, UI_C_TEXT, UI_AL_LEFT);
    L->y += 48.0f * s;
    if (sub) {
        if (vis(L, L->y, 28.0f * s))
            txt(L->g, sub, L->x, L->y + L->off, L->w, 28.0f * s, 17.0f * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
        L->y += 30.0f * s;
    }
    L->y += 4.0f * s;
}

/* Card with a label and the names in a list as removable chips, then an
 * "Add app" button. */
static void list_card(lc *L, int list_id, const wchar_t *label, const wchar_t *desc)
{
    sstate *st = L->st;
    float s = L->s, ix = L->x + 22.0f * s, iw = L->w - 44.0f * s, chh = 40.0f * s, gap = 10.0f * s;
    float head = (desc ? 70.0f : 50.0f) * s, cx = 0, cy = 0, h, y0;
    const char *list = list_buf(st, list_id, NULL);
    int i, n = list_count(list);
    float addw = button_w(L"Add app", s) + 16.0f * s;
    float pos[64][2], wid[64], addx = 0, addy = 0;
    char name[64];
    wchar_t wn[64];

    if (n > 64) n = 64;
    for (i = 0; i <= n; i++) {
        float w;
        if (i < n) {
            list_get(list, i, name, sizeof name);
            ui_utf8_to_w(name, wn, 64);
            w = tw(wn, 16.0f * s, UI_W_REGULAR) + 52.0f * s;
            if (w > iw) w = iw;
        } else {
            w = addw;
        }
        if (cx > 0 && cx + w > iw) { cx = 0; cy += chh + gap; }
        if (i < n) { pos[i][0] = cx; pos[i][1] = cy; wid[i] = w; }
        else { addx = cx; addy = cy; }
        cx += w + gap;
    }
    h = head + cy + chh + 22.0f * s;
    y0 = L->y;
    if (vis(L, y0, h)) {
        GpGraphics *g = L->g;
        float y = y0 + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        txt(g, label, ix, y + 14.0f * s, iw, 28.0f * s, LABEL_PX * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        if (desc) txt(g, desc, ix, y + 41.0f * s, iw, 24.0f * s, DESC_PX * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    }
    for (i = 0; i < n; i++) {
        float x = ix + pos[i][0], y = y0 + head + pos[i][1];
        add_item(L, IK_CHIP, list_id, i, 0, x, y, wid[i], chh, 0);
        if (vis(L, y, chh)) {
            GpGraphics *g = L->g;
            float sy = y + L->off;
            int lit = is_lit(st, IK_CHIP, list_id, i, 0);
            list_get(list, i, name, sizeof name);
            ui_utf8_to_w(name, wn, 64);
            ui_fill_round(g, x, sy, wid[i], chh, chh / 2, ui_argb(255, lit ? C_CTRL_HI : C_CTRL));
            txt(g, wn, x + 16.0f * s, sy, wid[i] - 48.0f * s, chh, 16.0f * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
            x_mark(g, x + wid[i] - 22.0f * s, sy + chh / 2, 9.0f * s, s,
                   ui_argb(255, lit ? UI_C_TEXT : UI_C_MUTED));
        }
    }
    {
        float x = ix + addx, y = y0 + head + addy + (chh - CTRL_H * s) / 2;
        button(L, ID_ADD_APP, list_id, 0, x, y, addw, L"Add app", BS_SECONDARY, 0);
    }
    L->y += h + ROW_GAP * s;
}

/* ---- Pages ------------------------------------------------------------------ */

static void page_general(lc *L)
{
    page_head(L, L"General", L"Changes apply at once and are saved for you");
    section(L, L"Start");
    row_toggle(L, ID_ENABLED, L"Enabled when it starts", L"Off: it starts paused until you resume it");
    row_toggle(L, ID_AUTOSTART, L"Start with Windows", L"Runs in the notification area after you sign in");
    section(L, L"Pausing");
    row_toggle(L, ID_PAUSE_FS, L"Pause in full-screen games", L"Steps aside while a game fills the screen");
    row_slider(L, ID_TOGGLE_MS);
    list_card(L, ID_LIST_FS, L"Apps that never pause", L"Full screen in these keeps the controller working, for videos");
    list_card(L, ID_LIST_PAUSE, L"Apps that always pause", L"The controller rests while one of these is in front");
    section(L, L"Keyboard");
    row_choice(L, ID_LAYOUT, L"Keyboard layout", L"Letters on the on-screen keyboard");
    row_toggle(L, ID_LEARN, L"Learn words", L"Suggest words you have typed before");
    section(L, L"Feel");
    row_toggle(L, ID_RUMBLE, L"Rumble", L"Short vibration on pause, resume and similar");
    row_slider(L, ID_HOLD_MS);
}

static void page_pointer(lc *L)
{
    page_head(L, L"Pointer and scrolling", L"Try a change right away: it applies as you move");
    section(L, L"Pointer");
    row_slider(L, ID_SPEED);
    row_slider(L, ID_ACCEL_TIME);
    row_slider(L, ID_ACCEL_BOOST);
    row_slider(L, ID_PRECISION);
    row_choice(L, ID_MAGNET, L"Pointer magnet", L"Helps the pointer land on buttons and links");
    section(L, L"Scrolling");
    row_slider(L, ID_SCROLL);
    row_toggle(L, ID_SMOOTH, L"Smooth scrolling", L"Small steps instead of whole wheel notches");
    row_toggle(L, ID_INVERT, L"Invert scrolling", L"Push up to scroll down");
    section(L, L"Left stick");
    row_slider(L, ID_LDZ);
    row_slider(L, ID_LCURVE);
    section(L, L"Right stick");
    row_slider(L, ID_RDZ);
    row_slider(L, ID_RCURVE);
    note(L, L"Which stick moves the pointer and which one scrolls is set per profile on the Buttons page.",
         UI_C_MUTED);
}

/* Column geometry of the Buttons page. */
typedef struct { float name_x, name_w, c1, c2, cw, add_x, add_w; int narrow; } bcols;

static void button_cols(const lc *L, bcols *c)
{
    float s = L->s, gap = 12.0f * s, inner = L->w - 44.0f * s;
    c->narrow = L->w < 780.0f * s;
    c->name_w = (c->narrow ? 160.0f : 200.0f) * s;
    c->add_w = c->narrow ? 52.0f * s : button_w(L"Combo", s) + 18.0f * s;
    c->cw = (inner - c->name_w - c->add_w - 3 * gap) / 2;
    c->name_x = L->x + 22.0f * s;
    c->c1 = c->name_x + c->name_w + gap;
    c->c2 = c->c1 + c->cw + gap;
    c->add_x = c->c2 + c->cw + gap;
}

static void profile_bar(lc *L)
{
    sstate *st = L->st;
    float s = L->s, ix = L->x + 22.0f * s, iw = L->w - 44.0f * s, chh = CTRL_H * s, gap = 10.0f * s;
    float cx = 0, cy = 0, pos[CONFIG_MAX_PROFILES + 1][2], wid[CONFIG_MAX_PROFILES + 1], head = 70.0f * s, h, y0;
    int i, n = st->cfg.profile_count;
    wchar_t nm[PROFILE_NAME_MAX];
    float addw = button_w(L"App profile", s) + 16.0f * s;
    for (i = 0; i <= n; i++) {
        float w;
        if (i < n) {
            if (i == 0) wcopy(nm, PROFILE_NAME_MAX, L"Default");
            else ui_utf8_to_w(st->cfg.profiles[i].name, nm, PROFILE_NAME_MAX);
            w = minf(tw(nm, CTRL_PX * s, UI_W_SEMIBOLD) + 40.0f * s, iw);
        } else {
            w = addw;
        }
        if (cx > 0 && cx + w > iw) { cx = 0; cy += chh + gap; }
        pos[i][0] = cx; pos[i][1] = cy; wid[i] = w;
        cx += w + gap;
    }
    h = head + cy + chh + 22.0f * s;
    y0 = L->y;
    if (vis(L, y0, h)) {
        GpGraphics *g = L->g;
        float y = y0 + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        txt(g, L"Profile to edit", ix, y + 14.0f * s, iw, 28.0f * s, LABEL_PX * s, UI_W_REGULAR, UI_C_TEXT,
            UI_AL_LEFT);
        txt(g, L"Default works in every app; an app profile takes over while its app is in front", ix,
            y + 41.0f * s, iw, 24.0f * s, DESC_PX * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    }
    for (i = 0; i < n; i++) {
        float x = ix + pos[i][0], y = y0 + head + pos[i][1];
        add_item(L, IK_PROFILE, 0, i, 0, x, y, wid[i], chh, 0);
        if (vis(L, y, chh)) {
            GpGraphics *g = L->g;
            float sy = y + L->off;
            int sel = i == st->prof, lit = is_lit(st, IK_PROFILE, 0, i, 0);
            if (i == 0) wcopy(nm, PROFILE_NAME_MAX, L"Default");
            else ui_utf8_to_w(st->cfg.profiles[i].name, nm, PROFILE_NAME_MAX);
            ui_fill_round(g, x, sy, wid[i], chh, chh / 2,
                          ui_argb(255, sel ? (lit ? 0x5294EBu : UI_C_ACCENT) : (lit ? C_CTRL_HI : C_CTRL)));
            txt(g, nm, x + 14.0f * s, sy, wid[i] - 28.0f * s, chh, CTRL_PX * s, UI_W_SEMIBOLD,
                sel ? 0xFFFFFF : UI_C_TEXT, UI_AL_CENTER);
        }
    }
    button(L, ID_ADD_PROFILE, 0, 0, ix + pos[n][0], y0 + head + pos[n][1], addw, L"App profile", BS_SECONDARY,
           n >= CONFIG_MAX_PROFILES);
    L->y += h + ROW_GAP * s;
}

static void button_row(lc *L, const bcols *c, int b)
{
    sstate *st = L->st;
    profile *p = cur_prof(st);
    float s = L->s, warn = letter_warning(st, b) ? 30.0f * s : 0, h = 64.0f * s + warn;
    float y = L->y, cy = (h - warn) / 2;
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off, gw = btn_glyph_w(b, s);
        ui_fill_round(g, L->x, sy, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        btn_glyph(g, b, c->name_x + gw / 2, sy + cy, s);
        if (is_face(b) || is_dpad(b))
            txt(g, btn_name(b), c->name_x + gw + 14.0f * s, sy, c->name_w - gw - 14.0f * s, h - warn,
                LABEL_PX * s, UI_W_SEMIBOLD, UI_C_TEXT, UI_AL_LEFT);
        else
            txt(g, btn_words(b), c->name_x + gw + 12.0f * s, sy, c->name_w - gw - 12.0f * s, h - warn,
                (c->narrow ? 15.0f : 17.0f) * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        if (warn > 0)
            txt(g, L"This types a letter in every app", c->c1, sy + h - warn - 6.0f * s, c->cw * 2 + 12.0f * s,
                28.0f * s, DESC_PX * s, UI_W_SEMIBOLD, C_WARN, UI_AL_LEFT);
    }
    action_chip(L, ID_ACT_TAP, b, 0, c->c1, y + cy - CTRL_H * s / 2, c->cw, &p->base[b].tap);
    action_chip(L, ID_ACT_HOLD, b, 0, c->c2, y + cy - CTRL_H * s / 2, c->cw, &p->base[b].hold);
    button(L, ID_ADD_LAYER, b, 0, c->add_x, y + cy - CTRL_H * s / 2, c->add_w, c->narrow ? L"" : L"Combo",
           BS_SECONDARY, 0);
    L->y += h + ROW_GAP * s;
}

static void layer_row(lc *L, const bcols *c, int m, int x, int first)
{
    sstate *st = L->st;
    profile *p = cur_prof(st);
    float s = L->s, h = 58.0f * s, y = L->y, ind = 26.0f * s;
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off, gx = c->name_x + ind, gw = btn_glyph_w(x, s);
        wchar_t t[48];
        ui_fill_round(g, L->x + ind - 10.0f * s, sy, L->w - ind + 10.0f * s, h, RADIUS * s, ui_argb(255, C_SUB));
        /* a thin rail ties the combinations to their button */
        ui_fill_round(g, L->x + ind - 4.0f * s, sy + 10.0f * s, 3.0f * s, h - 20.0f * s, 1.5f * s,
                      ui_argb(160, UI_C_ACCENT));
        _snwprintf(t, 48, L"%ls +", btn_name(m));
        t[47] = 0;
        {
            float tww = tw(t, 15.0f * s, UI_W_REGULAR);
            txt(g, t, gx, sy, tww + 4.0f * s, h, 15.0f * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
            gx += tww + 10.0f * s;
        }
        btn_glyph(g, x, gx + gw / 2, sy + h / 2, s);
        if (is_face(x) || is_dpad(x))
            txt(g, btn_name(x), gx + gw + 8.0f * s, sy, c->name_x + c->name_w - gx - gw - 8.0f * s, h,
                17.0f * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
    }
    (void)first;
    action_chip(L, ID_ACT_LAYER, m, x, c->c1, y + (h - CTRL_H * s) / 2, c->cw, &p->layer[m][x]);
    text_field(L, ID_TXT_LAYER, m, x, c->c2, y + (h - CTRL_H * s) / 2, c->cw, L"On-screen label");
    button(L, ID_DEL_LAYER, m, x, c->add_x, y + (h - CTRL_H * s) / 2, c->add_w, c->narrow ? L"" : L"Remove",
           BS_SECONDARY, 0);
    L->y += h + 4.0f * s;
}

static void page_buttons(lc *L)
{
    sstate *st = L->st;
    float s = L->s;
    bcols c;
    int i;
    page_head(L, L"Buttons", L"What every button does, for each profile");
    section(L, L"Profile");
    profile_bar(L);
    if (st->prof > 0) {
        float h = ROW_H1 * s, fw = minf(380.0f * s, L->w * 0.5f);
        row_card(L, h, IK_NONE, 0, L"Name", NULL, fw);
        text_field(L, ID_TXT_PROFILE, 0, 0, L->x + L->w - 22.0f * s - fw, L->y + (h - CTRL_H * s) / 2, fw,
                   L"Profile name");
        L->y += h + ROW_GAP * s;
        if (st->edit_err[0] && st->edit_on && st->edit_key.id == ID_TXT_PROFILE) note(L, st->edit_err, C_DANGER);
        list_card(L, ID_LIST_MATCH, L"Applies to", L"This profile is used while one of these apps is in front");
        {
            float bx = L->x, bw1 = button_w(L"Reset to default", s), bw2 = button_w(L"Delete profile", s);
            L->y += 4.0f * s;
            button(L, ID_RESET_PROFILE, 0, 0, bx, L->y, bw1, L"Reset to default", BS_SECONDARY, 0);
            button(L, ID_DEL_PROFILE, 0, 0, bx + bw1 + 12.0f * s, L->y, bw2, L"Delete profile", BS_DANGER, 0);
            L->y += CTRL_H * s + 8.0f * s;
            note(L, L"Reset makes this profile a copy of Default again.", UI_C_FAINT);
        }
    } else {
        float bw = button_w(L"Reset this profile to default", s);
        L->y += 4.0f * s;
        button(L, ID_RESET_PROFILE, 0, 0, L->x, L->y, bw, L"Reset this profile to default", BS_SECONDARY, 0);
        L->y += CTRL_H * s + 8.0f * s;
    }

    section(L, L"Sticks");
    row_choice(L, ID_LSTICK, L"Left stick", NULL);
    row_choice(L, ID_RSTICK, L"Right stick", NULL);

    section(L, L"Buttons");
    button_cols(L, &c);
    if (vis(L, L->y, 26.0f * s)) {
        float y = L->y + L->off;
        txt(L->g, L"Button", c.name_x, y, c.name_w, 26.0f * s, DESC_PX * s, UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_LEFT);
        txt(L->g, L"Press", c.c1, y, c.cw, 26.0f * s, DESC_PX * s, UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_LEFT);
        txt(L->g, L"Hold", c.c2, y, c.cw, 26.0f * s, DESC_PX * s, UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_LEFT);
        txt(L->g, L"Combination", c.add_x - 40.0f * s, y, c.add_w + 40.0f * s, 26.0f * s, DESC_PX * s,
            UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_RIGHT);
    }
    L->y += 30.0f * s;
    for (i = 0; i < PAD_BUTTON_COUNT; i++) {
        int b = button_order[i], x, first = 1;
        button_row(L, &c, b);
        for (x = 0; x < PAD_BUTTON_COUNT; x++) {
            int xb = button_order[x];
            if (cur_prof(st)->layer[b][xb].type == ACT_NONE) continue;
            layer_row(L, &c, b, xb, first);
            first = 0;
        }
        if (!first) L->y += 4.0f * s;
    }
    note(L, L"Combination: hold the button, then press a second one. A button with combinations does its own", UI_C_FAINT);
    L->y -= 6.0f * s;
    note(L, L"action when it is let go, so a short press still works.", UI_C_FAINT);
}

static const wchar_t *const dir8[8] = {
    L"Up", L"Up right", L"Right", L"Down right", L"Down", L"Down left", L"Left", L"Up left"
};

static void slot_glyph(GpGraphics *g, float cx, float cy, int slot, int count, float s)
{
    double a = 2.0 * 3.14159265358979 * slot / (count > 0 ? count : 8);
    float r = 15.0f * s;
    ui_stroke_circle(g, cx, cy, r, 1.5f * s, ui_argb(255, UI_C_FAINT));
    ui_fill_circle(g, cx + (float)sin(a) * (r - 1.0f * s), cy - (float)cos(a) * (r - 1.0f * s), 5.0f * s,
                   ui_argb(255, UI_C_ACCENT2));
}

static void page_radial(lc *L)
{
    sstate *st = L->st;
    float s = L->s, gap = 12.0f * s, inner = L->w - 44.0f * s, nw = 170.0f * s;
    float fw = (inner - nw - 2 * gap) * 0.42f, aw = inner - nw - 2 * gap - fw;
    float nx = L->x + 22.0f * s, fx = nx + nw + gap, axx = fx + fw + gap;
    int i, count = st->cfg.radial_count > 0 ? st->cfg.radial_count : RADIAL_MAX;
    page_head(L, L"Command menu", L"Hold the command menu button, point a stick at a slot and let go");
    section(L, L"Slots");
    if (vis(L, L->y, 26.0f * s)) {
        float y = L->y + L->off;
        txt(L->g, L"Direction", nx, y, nw, 26.0f * s, DESC_PX * s, UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_LEFT);
        txt(L->g, L"Label", fx, y, fw, 26.0f * s, DESC_PX * s, UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_LEFT);
        txt(L->g, L"Action", axx, y, aw, 26.0f * s, DESC_PX * s, UI_W_SEMIBOLD, UI_C_MUTED, UI_AL_LEFT);
    }
    L->y += 30.0f * s;
    for (i = 0; i < RADIAL_MAX; i++) {
        float h = 64.0f * s, y = L->y;
        int d = (int)lround((double)i * 8.0 / count) % 8;
        if (vis(L, y, h)) {
            GpGraphics *g = L->g;
            float sy = y + L->off;
            ui_fill_round(g, L->x, sy, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
            slot_glyph(g, nx + 16.0f * s, sy + h / 2, i, count, s);
            txt(g, i < count ? dir8[d] : L"Not used", nx + 44.0f * s, sy, nw - 44.0f * s, h, LABEL_PX * s,
                UI_W_REGULAR, i < count ? UI_C_TEXT : UI_C_FAINT, UI_AL_LEFT);
        }
        text_field(L, ID_TXT_RADIAL, i, 0, fx, y + (h - CTRL_H * s) / 2, fw, L"Label");
        action_chip(L, ID_ACT_RADIAL, i, 0, axx, y + (h - CTRL_H * s) / 2, aw, &st->cfg.radial[i].act);
        L->y += h + ROW_GAP * s;
    }
    note(L, L"The label is what the menu shows. Choosing an action fills it in; change it if you like.", UI_C_FAINT);
}

static void page_about(lc *L)
{
    sstate *st = L->st;
    float s = L->s, ix = L->x + 22.0f * s, iw = L->w - 44.0f * s, h, y;
    GpGraphics *g = L->g;
    wchar_t line[256];
    int inst_disabled, upd;

    L->y += 30.0f * s;
    h = 130.0f * s;
    if (vis(L, L->y, h)) {
        y = L->y + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        app_mark(g, ix, y + 30.0f * s, 70.0f * s, s);
        txt(g, APP_NAME_W, ix + 94.0f * s, y + 22.0f * s, iw - 94.0f * s, 44.0f * s, 30.0f * s, UI_W_BOLD,
            UI_C_TEXT, UI_AL_LEFT);
        txt(g, L"Version " APP_VERSION_W, ix + 94.0f * s, y + 64.0f * s, iw - 94.0f * s, 24.0f * s, 17.0f * s,
            UI_W_REGULAR, UI_C_ACCENT2, UI_AL_LEFT);
        txt(g, L"Use the whole PC from the couch with a game controller.", ix + 94.0f * s, y + 90.0f * s,
            iw - 94.0f * s, 24.0f * s, 16.0f * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    }
    L->y += h + ROW_GAP * s;

    section(L, L"Licence");
    h = 128.0f * s;
    if (vis(L, L->y, h)) {
        y = L->y + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        txt_wrap(g, L"Free software under the GNU General Public License, version 3 only (GPL-3.0-only). "
                    L"It comes with no warranty.", ix, y + 10.0f * s, iw, 54.0f * s, 17.0f * s, UI_C_TEXT);
        txt(g, APP_REPO_URL_W, ix + button_w(L"Open website", s) + 16.0f * s, y + 70.0f * s,
            iw - button_w(L"Open website", s) - 16.0f * s, CTRL_H * s, 15.0f * s, UI_W_REGULAR, UI_C_MUTED,
            UI_AL_LEFT);
    }
    button(L, ID_WEBSITE, 0, 0, ix, L->y + 70.0f * s, button_w(L"Open website", s), L"Open website", BS_SECONDARY, 0);
    L->y += h + ROW_GAP * s;

    section(L, L"Installation");
    if (st->running_installed)
        _snwprintf(line, 256, L"This is the installed copy (version %ls).", APP_VERSION_W);
    else if (st->installed)
        _snwprintf(line, 256, L"Installed version: %ls. This copy runs without installing.",
                   st->inst_ver[0] ? st->inst_ver : L"unknown");
    else
        _snwprintf(line, 256, L"Not installed. This copy runs without installing.");
    line[255] = 0;
    upd = !st->running_installed && st->installed && wcscmp(st->inst_ver, APP_VERSION_W) != 0;
    inst_disabled = st->running_installed || (st->installed && !upd);
    h = 128.0f * s;
    if (vis(L, L->y, h)) {
        y = L->y + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        txt(g, line, ix, y + 12.0f * s, iw, 30.0f * s, 17.0f * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        txt(g, L"Installing adds a Start menu entry and an entry in Installed apps. Settings are kept.", ix,
            y + 40.0f * s, iw, 24.0f * s, DESC_PX * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    }
    {
        const wchar_t *it = upd ? L"Update the installed copy" : L"Install";
        float b1 = button_w(it, s), b2 = button_w(L"Uninstall", s);
        button(L, ID_INSTALL, 0, 0, ix, L->y + 72.0f * s, b1, it, BS_PRIMARY, inst_disabled);
        button(L, ID_UNINSTALL, 0, 0, ix + b1 + 12.0f * s, L->y + 72.0f * s, b2, L"Uninstall", BS_SECONDARY,
               !st->installed && !st->running_installed);
    }
    L->y += h + ROW_GAP * s;

    section(L, L"Settings file");
    h = 128.0f * s;
    if (vis(L, L->y, h)) {
        const wchar_t *p = (!st->debug && H.config_path) ? H.config_path() : L"%APPDATA%\\" APP_DIR_W L"\\config.ini";
        y = L->y + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        txt(g, L"For advanced use: the same settings as a text file", ix, y + 12.0f * s, iw, 30.0f * s, 17.0f * s,
            UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        txt(g, p ? p : L"", ix, y + 40.0f * s, iw, 24.0f * s, DESC_PX * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    }
    {
        float b1 = button_w(L"Open settings folder", s), b2 = button_w(L"Open settings file", s);
        button(L, ID_OPEN_FOLDER, 0, 0, ix, L->y + 72.0f * s, b1, L"Open settings folder", BS_SECONDARY, 0);
        button(L, ID_OPEN_FILE, 0, 0, ix + b1 + 12.0f * s, L->y + 72.0f * s, b2, L"Open settings file",
               BS_SECONDARY, 0);
    }
    L->y += h + ROW_GAP * s;

    section(L, L"Reset");
    h = 128.0f * s;
    if (vis(L, L->y, h)) {
        y = L->y + L->off;
        ui_fill_round(g, L->x, y, L->w, h, RADIUS * s, ui_argb(255, C_CARD));
        txt(g, L"Every setting, profile and button back to how it was at first", ix, y + 12.0f * s, iw, 30.0f * s,
            17.0f * s, UI_W_REGULAR, UI_C_TEXT, UI_AL_LEFT);
        txt(g, L"Start with Windows and the learned words are not changed.", ix, y + 40.0f * s, iw, 24.0f * s,
            DESC_PX * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    }
    button(L, ID_RESET_ALL, 0, 0, ix, L->y + 72.0f * s, button_w(L"Reset everything to defaults", s),
           L"Reset everything to defaults", BS_DANGER, 0);
    L->y += h + ROW_GAP * s;
}

/* ---- Sidebar and footer ------------------------------------------------------ */

static void paint_sidebar(sstate *st, GpGraphics *g)
{
    float s = st->s, w = SIDE_W * s;
    int i;
    lc L;
    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_SIDE; L.c0 = 0; L.c1 = (float)st->h;
    if (g) {
        ui_fill_round(g, 0, 0, w, (float)st->h, 0, ui_argb(255, C_SIDE));
        ui_line(g, w - 0.5f, 0, w - 0.5f, (float)st->h, 1.0f, ui_argb(18, 0xFFFFFF));
        app_mark(g, 26.0f * s, 30.0f * s, 40.0f * s, s);
        txt(g, APP_NAME_W, 80.0f * s, 26.0f * s, w - 96.0f * s, 26.0f * s, 19.0f * s, UI_W_SEMIBOLD, UI_C_TEXT,
            UI_AL_LEFT);
        txt(g, L"Settings", 80.0f * s, 50.0f * s, w - 96.0f * s, 22.0f * s, 15.0f * s, UI_W_REGULAR, UI_C_MUTED,
            UI_AL_LEFT);
    }
    for (i = 0; i < SETTINGS_PAGE_COUNT; i++) {
        float x = 14.0f * s, y = 112.0f * s + (float)i * 60.0f * s, iw = w - 28.0f * s, ih = 54.0f * s;
        int sel = i == st->page;
        add_item(&L, IK_PAGE, 0, i, 0, x, y, iw, ih, 0);
        if (g) {
            int lit = is_lit(st, IK_PAGE, 0, i, 0);
            if (sel || lit)
                ui_fill_round(g, x, y, iw, ih, RADIUS * s, ui_argb(255, sel ? C_CARD_HI : 0x1D2025));
            if (sel) ui_fill_round(g, x + 6.0f * s, y + 15.0f * s, 4.0f * s, ih - 30.0f * s, 2.0f * s,
                                   ui_argb(255, UI_C_ACCENT));
            txt(g, page_side[i], x + 24.0f * s, y, iw - 32.0f * s, ih, LABEL_PX * s,
                sel ? UI_W_SEMIBOLD : UI_W_REGULAR, sel ? UI_C_TEXT : C_SIDE_TXT, UI_AL_LEFT);
        }
    }
    if (g)
        txt(g, L"Version " APP_VERSION_W, 28.0f * s, (float)st->h - 50.0f * s, w - 40.0f * s, 24.0f * s,
            14.0f * s, UI_W_REGULAR, UI_C_FAINT, UI_AL_LEFT);
}

enum { LG_DPAD, LG_FACE, LG_CHIP, LG_DPAD_LR };
typedef struct { int kind, btn; const wchar_t *chip2; const wchar_t *text; } legend;

static void paint_footer(sstate *st, GpGraphics *g)
{
    float s = st->s, x0 = SIDE_W * s, y = (float)st->h - FOOT_H * s, cy = y + FOOT_H * s / 2, x;
    legend lg[8];
    int n = 0, i, fi = focus_index(st);
    const sitem *f = fi >= 0 ? &st->items[fi] : NULL;
    if (!g) return;
    ui_fill_round(g, x0, y, (float)st->w - x0, FOOT_H * s, 0, ui_argb(255, C_SIDE));
    ui_line(g, x0, y + 0.5f, (float)st->w, y + 0.5f, 1.0f, ui_argb(18, 0xFFFFFF));

    lg[n].kind = LG_DPAD; lg[n].btn = -1; lg[n].chip2 = NULL; lg[n++].text = L"Move";
    if (f && (f->kind == IK_SLIDER || f->kind == IK_CHOICE)) {
        lg[n].kind = LG_DPAD_LR; lg[n].btn = -1; lg[n].chip2 = NULL; lg[n++].text = L"Change";
    }
    lg[n].kind = LG_FACE; lg[n].btn = PAD_SOUTH; lg[n].chip2 = NULL;
    lg[n++].text = f && f->kind == IK_TEXT ? L"Type" : L"Select";
    lg[n].kind = LG_FACE; lg[n].btn = PAD_EAST; lg[n].chip2 = NULL;
    lg[n++].text = st->modal ? L"Cancel" : (f && f->zone == Z_SIDE) ? L"Close" : L"Back";
    if (st->modal == MD_ACTION) {
        lg[n].kind = LG_CHIP; lg[n].btn = PAD_LB; lg[n].chip2 = L"rb"; lg[n++].text = L"Groups";
    } else if (!st->modal) {
        lg[n].kind = LG_CHIP; lg[n].btn = PAD_LB; lg[n].chip2 = L"rb"; lg[n++].text = L"Pages";
    }
    lg[n].kind = LG_FACE; lg[n].btn = PAD_NORTH; lg[n].chip2 = NULL; lg[n++].text = L"Keyboard";
    if (!st->modal) {
        lg[n].kind = LG_CHIP; lg[n].btn = PAD_START; lg[n].chip2 = NULL; lg[n++].text = L"Close";
    }

    /* Too narrow for all of it: leave out "Move", then "Keyboard". */
    for (;;) {
        float total = 0;
        for (i = 0; i < n; i++) {
            float gw = lg[i].kind == LG_CHIP ? name_chip_w(btn_name(lg[i].btn), s) +
                       (lg[i].chip2 ? 6.0f * s + name_chip_w(lg[i].chip2, s) : 0) : 26.0f * s;
            total += gw + 9.0f * s + tw(lg[i].text, 16.0f * s, UI_W_REGULAR) + 26.0f * s;
        }
        if (total <= (float)st->w - x0 - 60.0f * s || n <= 3) break;
        for (i = 0; i < n; i++)
            if (lg[i].kind == LG_DPAD || (lg[i].kind == LG_FACE && lg[i].btn == PAD_NORTH)) break;
        if (i >= n) break;
        memmove(&lg[i], &lg[i + 1], (size_t)(n - i - 1) * sizeof lg[0]);
        n--;
    }

    x = x0 + 30.0f * s;
    for (i = 0; i < n; i++) {
        float gw;
        switch (lg[i].kind) {
        case LG_DPAD:
            dpad_plus(g, x + 12.0f * s, cy, 24.0f * s, -1, s);
            gw = 24.0f * s;
            break;
        case LG_DPAD_LR:
            dpad_plus(g, x + 12.0f * s, cy, 24.0f * s, PAD_LEFT, s);
            ui_fill_round(g, x + 12.0f * s, cy - 4.0f * s, 12.0f * s, 8.0f * s, 2.5f * s, ui_argb(255, UI_C_ACCENT2));
            gw = 24.0f * s;
            break;
        case LG_FACE:
            btn_glyph(g, lg[i].btn, x + 13.0f * s, cy, s);
            gw = 26.0f * s;
            break;
        default: {
            float w1 = name_chip_w(btn_name(lg[i].btn), s);
            name_chip(g, btn_name(lg[i].btn), x + w1 / 2, cy, s, C_CTRL);
            gw = w1;
            if (lg[i].chip2) {
                float w2 = name_chip_w(lg[i].chip2, s);
                name_chip(g, lg[i].chip2, x + w1 + 6.0f * s + w2 / 2, cy, s, C_CTRL);
                gw += 6.0f * s + w2;
            }
            break;
        }
        }
        x += gw + 9.0f * s;
        txt(g, lg[i].text, x, y, 140.0f * s, FOOT_H * s, 16.0f * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
        x += tw(lg[i].text, 16.0f * s, UI_W_REGULAR) + 26.0f * s;
    }
    /* status on the right, if there is room */
    if (st->status[0]) {
        float sw = tw(st->status, 15.0f * s, UI_W_REGULAR) + 8.0f * s;
        float sx = (float)st->w - 28.0f * s - sw;
        DWORD c = st->status_kind == 2 ? C_DANGER : st->status_kind == 1 ? C_OK : UI_C_FAINT;
        if (sx > x - 10.0f * s) {
            if (st->status_kind == 1) check_mark(g, sx - 14.0f * s, cy, 14.0f * s, s, ui_argb(255, C_OK));
            txt(g, st->status, sx, y, sw, FOOT_H * s, 15.0f * s, UI_W_REGULAR, c, UI_AL_LEFT);
        }
    }
}

/* ---- Dialogs ----------------------------------------------------------------- */

static void modal_rect(const sstate *st, float *x, float *y, float *w, float *h)
{
    float s = st->s, W = (float)st->w, Hh = (float)st->h - FOOT_H * s;
    float mw, mh;
    switch (st->modal) {
    case MD_ACTION:  mw = 980; mh = 690; break;
    case MD_KEYS:    mw = 980; mh = 690; break;
    case MD_APPS:    mw = 640; mh = 620; break;
    case MD_BUTTON:  mw = 780; mh = 470; break;
    default:         mw = 600; mh = 236; break;
    }
    mw *= s; mh *= s;
    if (mw > W - 60.0f * s) mw = W - 60.0f * s;
    if (mh > Hh - 40.0f * s) mh = Hh - 40.0f * s;
    *w = mw; *h = mh;
    *x = (W - mw) / 2;
    *y = (Hh - mh) / 2;
}

static void target_desc(const sstate *st, wchar_t *out, int cap)
{
    switch (st->t_kind) {
    case T_TAP:   _snwprintf(out, (size_t)cap, L"%ls: press", btn_name(st->t_btn)); break;
    case T_HOLD:  _snwprintf(out, (size_t)cap, L"%ls: hold", btn_name(st->t_btn)); break;
    case T_LAYER: _snwprintf(out, (size_t)cap, L"Hold %ls, then press %ls", btn_name(st->t_mod), btn_name(st->t_btn)); break;
    default: {
        int count = st->cfg.radial_count > 0 ? st->cfg.radial_count : RADIAL_MAX;
        _snwprintf(out, (size_t)cap, L"Command menu slot %d (%ls)", st->t_slot + 1,
                   dir8[(int)lround((double)st->t_slot * 8.0 / count) % 8]);
        break;
    }
    }
    out[cap - 1] = 0;
}

/* Left column item in a dialog (group, special choice). */
static void side_entry(lc *L, int id, int a, float x, float y, float w, float h, const wchar_t *t, int sel, int mark)
{
    sstate *st = L->st;
    float s = L->s;
    add_item(L, IK_M, id, a, 0, x, y, w, h, 0);
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off;
        int lit = is_lit(st, IK_M, id, a, 0);
        if (sel || lit) ui_fill_round(g, x, sy, w, h, RADIUS * s, ui_argb(255, sel ? C_CARD_HI : 0x22252B));
        if (sel) ui_fill_round(g, x + 5.0f * s, sy + 13.0f * s, 4.0f * s, h - 26.0f * s, 2.0f * s,
                               ui_argb(255, UI_C_ACCENT));
        txt(g, t, x + 20.0f * s, sy, w - 50.0f * s, h, 18.0f * s, sel ? UI_W_SEMIBOLD : UI_W_REGULAR,
            sel ? UI_C_TEXT : C_SIDE_TXT, UI_AL_LEFT);
        if (mark) check_mark(g, x + w - 22.0f * s, sy + h / 2, 14.0f * s, s, ui_argb(255, UI_C_ACCENT2));
    }
}

/* Row in a dialog's scrolling list. */
static void list_entry(lc *L, int id, int a, float x, float y, float w, float h, const wchar_t *t, int cur)
{
    sstate *st = L->st;
    float s = L->s;
    add_item(L, IK_M, id, a, 0, x, y, w, h, 0);
    if (vis(L, y, h)) {
        GpGraphics *g = L->g;
        float sy = y + L->off;
        int lit = is_lit(st, IK_M, id, a, 0);
        ui_fill_round(g, x, sy, w, h, RADIUS * s, ui_argb(255, lit ? C_CARD_HI : C_CARD));
        txt(g, t, x + 20.0f * s, sy, w - 64.0f * s, h, CTRL_PX * s, cur ? UI_W_SEMIBOLD : UI_W_REGULAR,
            cur ? UI_C_ACCENT2 : UI_C_TEXT, UI_AL_LEFT);
        if (cur) check_mark(g, x + w - 28.0f * s, sy + h / 2, 16.0f * s, s, ui_argb(255, UI_C_ACCENT2));
    }
}

static void modal_head(GpGraphics *g, float x, float y, float w, const wchar_t *title, const wchar_t *sub, float s)
{
    txt(g, title, x, y, w, 40.0f * s, 26.0f * s, UI_W_BOLD, UI_C_TEXT, UI_AL_LEFT);
    if (sub) txt(g, sub, x, y + 40.0f * s, w, 26.0f * s, 16.0f * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
}

/* Starts the scrolling list region of a dialog: [y0, y1) on screen. */
static void mlist_begin(sstate *st, lc *M, GpGraphics *g, float y0, float y1)
{
    st->ml_y0 = y0;
    st->ml_y1 = y1;
    memset(M, 0, sizeof *M);
    M->st = st; M->g = g; M->s = st->s; M->zone = Z_MLIST;
    M->off = y0 - st->mscroll; M->c0 = y0; M->c1 = y1;
    M->y = 0;
    if (g) GdipSetClipRect(g, 0, y0, (float)st->w, y1 - y0, CLIP_REPLACE);
}

static void mlist_end(sstate *st, lc *M, GpGraphics *g, float x, float w)
{
    float s = st->s, vh = st->ml_y1 - st->ml_y0;
    st->mmax_scroll = maxf(0, M->y - vh);
    if (g) {
        GdipResetClip(g);
        if (st->mmax_scroll > 0) {
            float th = vh * vh / M->y, ty = st->ml_y0 + (vh - th) * (st->mscroll / st->mmax_scroll);
            ui_fill_round(g, x + w + 8.0f * s, ty, 4.0f * s, th, 2.0f * s, ui_argb(90, 0xFFFFFF));
        }
    }
}

static void modal_picker(sstate *st, GpGraphics *g, float px, float py, float pw, float ph)
{
    float s = st->s, pad = 32.0f * s, gx = px + pad, gw = 250.0f * s, gy = py + 104.0f * s, gh = 50.0f * s;
    float lx = gx + gw + 24.0f * s, lw = px + pw - pad - lx - 12.0f * s;
    const action *cur = cur_target(st);
    int cur_idx = catalog_find(cur), i, k;
    wchar_t desc[200], t[96];
    lc L, M;
    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_MODAL; L.c0 = 0; L.c1 = (float)st->h;
    target_desc(st, desc, 96);
    {
        wchar_t now[96];
        size_t dl = wcslen(desc);
        action_text(cur, now, 96);
        _snwprintf(desc + dl, 200 - dl, L"  \u00B7  now: %ls", now);
        desc[199] = 0;
    }
    if (g) modal_head(g, gx, py + 26.0f * s, pw - 2 * pad, L"Choose an action", desc, s);
    for (i = 0; i < CAT_COUNT; i++) {
        int mark = cur_idx >= 0 && catalog_get(cur_idx)->group == i && cur->type != ACT_NONE;
        ui_utf8_to_w(catalog_group_name(i), t, 96);
        side_entry(&L, ID_M_GROUP, i, gx, gy + (float)i * (gh + 4.0f * s), gw, gh, t, i == st->m_group, mark);
    }
    k = CAT_COUNT;
    if (g) ui_line(g, gx + 10.0f * s, gy + (float)k * (gh + 4.0f * s) + 6.0f * s, gx + gw - 10.0f * s,
                   gy + (float)k * (gh + 4.0f * s) + 6.0f * s, 1.0f, ui_argb(26, 0xFFFFFF));
    side_entry(&L, ID_M_KEYS, 0, gx, gy + (float)k * (gh + 4.0f * s) + 14.0f * s, gw, gh, L"Key combination...", 0,
               cur->type == ACT_KEYS && cur_idx < 0);
    side_entry(&L, ID_M_NOTHING, 0, gx, gy + (float)(k + 1) * (gh + 4.0f * s) + 14.0f * s, gw, gh, L"Nothing", 0,
               cur->type == ACT_NONE);

    mlist_begin(st, &M, g, gy, py + ph - pad);
    for (i = 0; i < catalog_count(); i++) {
        const catalog_entry *e = catalog_get(i);
        char lab[96];
        if (e->group != st->m_group || !strcmp(e->text, "none")) continue;
        catalog_label(i, lab, sizeof lab);
        ui_utf8_to_w(lab, t, 96);
        list_entry(&M, ID_M_ENTRY, i, lx, M.y, lw, 52.0f * s, t, i == cur_idx);
        M.y += 56.0f * s;
    }
    mlist_end(st, &M, g, lx, lw);
}

static void modal_keys(sstate *st, GpGraphics *g, float px, float py, float pw, float ph)
{
    float s = st->s, pad = 32.0f * s, x = px + pad, w = pw - 2 * pad, y = py + 26.0f * s;
    wchar_t prev[96], t[32];
    action tmp;
    int i, n = builder_count(st), ok = builder_action(st, &tmp);
    float cell_w = 136.0f * s, cell_h = 46.0f * s, gap = 8.0f * s, bw;
    int cols, nk = grid_count();
    lc L, M;
    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_MODAL; L.c0 = 0; L.c1 = (float)st->h;
    if (g) {
        modal_head(g, x, y, w, L"Key combination", L"Choose the keys below, or press them on a keyboard", s);
        builder_preview(st, prev, 96);
        ui_fill_round(g, x, y + 78.0f * s, w, 64.0f * s, RADIUS * s, ui_argb(255, C_FIELD));
        ui_stroke_round(g, x + 0.5f, y + 78.0f * s + 0.5f, w - 1, 64.0f * s - 1, RADIUS * s, 1.0f, ui_argb(255, C_EDGE));
        txt(g, prev[0] ? prev : L"No keys yet", x + 22.0f * s, y + 78.0f * s, w - 44.0f * s, 64.0f * s, 26.0f * s,
            UI_W_SEMIBOLD, prev[0] ? UI_C_TEXT : UI_C_FAINT, UI_AL_LEFT);
        if (n > ACTION_MAX_KEYS)
            txt(g, L"Up to 4 keys", x + w - 220.0f * s, y + 78.0f * s, 200.0f * s, 64.0f * s, 16.0f * s,
                UI_W_SEMIBOLD, C_DANGER, UI_AL_RIGHT);
    }
    y += 160.0f * s;
    for (i = 0; i < 4; i++) {
        float bx = x + (float)i * (118.0f * s);
        int on = (st->m_mods >> i) & 1;
        add_item(&L, IK_M, ID_M_MOD, i, 0, bx, y, 108.0f * s, CTRL_H * s, 0);
        if (g) {
            int lit = is_lit(st, IK_M, ID_M_MOD, i, 0);
            ui_fill_round(g, bx, y, 108.0f * s, CTRL_H * s, CTRL_H * s / 2,
                          ui_argb(255, on ? (lit ? 0x5294EBu : UI_C_ACCENT) : (lit ? C_CTRL_HI : C_CTRL)));
            txt(g, mod_names[i], bx, y, 108.0f * s, CTRL_H * s, CTRL_PX * s, UI_W_SEMIBOLD, on ? 0xFFFFFF : UI_C_TEXT,
                UI_AL_CENTER);
        }
    }
    y += CTRL_H * s + 18.0f * s;

    cols = (int)((w - 12.0f * s + gap) / (cell_w + gap));
    if (cols < 1) cols = 1;
    cell_w = (w - 12.0f * s + gap) / (float)cols - gap;
    mlist_begin(st, &M, g, y, py + ph - pad - CTRL_H * s - 18.0f * s);
    for (i = 0; i < nk; i++) {
        int k = grid_key(i), r = i / cols, c = i % cols, sel = k == st->m_key;
        float cx = x + (float)c * (cell_w + gap), cy = (float)r * (cell_h + gap);
        add_item(&M, IK_M, ID_M_KEY, k, 0, cx, cy, cell_w, cell_h, 0);
        if (vis(&M, cy, cell_h)) {
            int lit = is_lit(st, IK_M, ID_M_KEY, k, 0);
            key_text(k, t, 32);
            ui_fill_round(g, cx, cy + M.off, cell_w, cell_h, 8.0f * s,
                          ui_argb(255, sel ? (lit ? 0x5294EBu : UI_C_ACCENT) : (lit ? C_CTRL_HI : C_CARD)));
            txt(g, t, cx + 6.0f * s, cy + M.off, cell_w - 12.0f * s, cell_h, 16.0f * s, UI_W_REGULAR,
                sel ? 0xFFFFFF : UI_C_TEXT, UI_AL_CENTER);
        }
    }
    M.y = (float)((nk + cols - 1) / cols) * (cell_h + gap);
    mlist_end(st, &M, g, x + w - 12.0f * s, 0);

    bw = button_w(L"Cancel", s);
    {
        float by = py + ph - pad - CTRL_H * s, uw = button_w(L"Use these keys", s);
        button(&L, ID_M_CANCEL, 0, 0, x + w - bw, by, bw, L"Cancel", BS_SECONDARY, 0);
        button(&L, ID_M_USE, 0, 0, x + w - bw - 12.0f * s - uw, by, uw, L"Use these keys", BS_PRIMARY, !ok);
    }
}

static void modal_apps(sstate *st, GpGraphics *g, float px, float py, float pw, float ph)
{
    float s = st->s, pad = 32.0f * s, x = px + pad, w = pw - 2 * pad;
    const wchar_t *title = st->m_purpose == P_NEW_PROFILE ? L"New app profile" : L"Add an app";
    const wchar_t *sub = st->m_purpose == P_NEW_PROFILE ? L"Choose an open app; the profile starts as a copy of Default"
                                                        : L"Choose one of the apps that are open now";
    int i;
    float bw = button_w(L"Cancel", s);
    wchar_t t[64];
    lc L, M;
    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_MODAL; L.c0 = 0; L.c1 = (float)st->h;
    if (g) modal_head(g, x, py + 26.0f * s, w, title, sub, s);
    mlist_begin(st, &M, g, py + 104.0f * s, py + ph - pad - CTRL_H * s - 18.0f * s);
    for (i = 0; i < st->napps; i++) {
        ui_utf8_to_w(st->apps[i], t, 64);
        list_entry(&M, ID_M_APP, i, x, M.y, w - 12.0f * s, 52.0f * s, t, 0);
        M.y += 56.0f * s;
    }
    if (!st->napps && g)
        txt(g, L"No other apps are open. Open the app first, then come back.", x, py + 104.0f * s, w, 40.0f * s,
            17.0f * s, UI_W_REGULAR, UI_C_MUTED, UI_AL_LEFT);
    mlist_end(st, &M, g, x + w - 12.0f * s, 0);
    button(&L, ID_M_CANCEL, 0, 0, x + w - bw, py + ph - pad - CTRL_H * s, bw, L"Cancel", BS_SECONDARY, 0);
}

static void modal_button(sstate *st, GpGraphics *g, float px, float py, float pw, float ph)
{
    float s = st->s, pad = 32.0f * s, x = px + pad, w = pw - 2 * pad, cw, chh = 60.0f * s, gap = 10.0f * s;
    float y0 = py + 104.0f * s, bw = button_w(L"Cancel", s);
    const profile *p = cur_prof(st);
    wchar_t title[96];
    int i, n = 0, cols = 4;
    lc L;
    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_MODAL; L.c0 = 0; L.c1 = (float)st->h;
    _snwprintf(title, 96, L"Hold %ls, then press...", btn_name(st->m_button));
    title[95] = 0;
    if (g) modal_head(g, x, py + 26.0f * s, w, title, L"Choose the second button of the combination", s);
    cw = (w - gap * (float)(cols - 1)) / (float)cols;
    for (i = 0; i < PAD_BUTTON_COUNT; i++) {
        int b = button_order[i], used;
        float bx, by;
        if (b == st->m_button) continue;
        bx = x + (float)(n % cols) * (cw + gap);
        by = y0 + (float)(n / cols) * (chh + gap);
        n++;
        used = p->layer[st->m_button][b].type != ACT_NONE;
        add_item(&L, IK_M, ID_M_BUTTON, b, 0, bx, by, cw, chh, 0);
        if (g) {
            int lit = is_lit(st, IK_M, ID_M_BUTTON, b, 0);
            float gw = btn_glyph_w(b, s);
            ui_fill_round(g, bx, by, cw, chh, RADIUS * s, ui_argb(255, lit ? C_CARD_HI : C_CARD));
            btn_glyph(g, b, bx + 18.0f * s + gw / 2, by + chh / 2, s);
            if (is_face(b) || is_dpad(b))
                txt(g, btn_name(b), bx + 28.0f * s + gw, by, cw - gw - 36.0f * s, chh, 17.0f * s, UI_W_REGULAR,
                    UI_C_TEXT, UI_AL_LEFT);
            if (used) check_mark(g, bx + cw - 22.0f * s, by + chh / 2, 14.0f * s, s, ui_argb(255, UI_C_ACCENT2));
        }
    }
    if (g) txt(g, L"A check mark means the combination is already set; choosing it edits it.", x,
               py + ph - pad - CTRL_H * s, w - bw - 20.0f * s, CTRL_H * s, 15.0f * s, UI_W_REGULAR, UI_C_FAINT,
               UI_AL_LEFT);
    button(&L, ID_M_CANCEL, 0, 0, x + w - bw, py + ph - pad - CTRL_H * s, bw, L"Cancel", BS_SECONDARY, 0);
}

static void modal_confirm(sstate *st, GpGraphics *g, float px, float py, float pw, float ph)
{
    float s = st->s, pad = 32.0f * s, x = px + pad, w = pw - 2 * pad;
    const wchar_t *title, *msg, *yes;
    float bw = button_w(L"Cancel", s), yw;
    lc L;
    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_MODAL; L.c0 = 0; L.c1 = (float)st->h;
    switch (st->m_purpose) {
    case C_DEL_PROFILE:
        title = L"Delete this profile?"; msg = L"Its app goes back to the Default profile."; yes = L"Delete";
        break;
    case C_RESET_PROFILE:
        title = L"Reset this profile?";
        msg = st->prof ? L"It becomes a copy of the Default profile again." : L"Every button goes back to how it was at first.";
        yes = L"Reset";
        break;
    default:
        title = L"Reset everything?"; msg = L"Every setting, profile and button goes back to how it was at first.";
        yes = L"Reset everything";
        break;
    }
    if (g) {
        txt(g, title, x, py + 26.0f * s, w, 40.0f * s, 26.0f * s, UI_W_BOLD, UI_C_TEXT, UI_AL_LEFT);
        txt_wrap(g, msg, x, py + 72.0f * s, w, 56.0f * s, 17.0f * s, UI_C_MUTED);
    }
    yw = button_w(yes, s);
    button(&L, ID_M_CANCEL, 0, 0, x + w - bw, py + ph - pad - CTRL_H * s, bw, L"Cancel", BS_SECONDARY, 0);
    button(&L, ID_M_YES, 0, 0, x + w - bw - 12.0f * s - yw, py + ph - pad - CTRL_H * s, yw, yes, BS_DANGER, 0);
}

static void paint_modal(sstate *st, GpGraphics *g)
{
    float x, y, w, h, s = st->s;
    if (!st->modal) return;
    modal_rect(st, &x, &y, &w, &h);
    if (g) {
        ui_fill_round(g, 0, 0, (float)st->w, (float)st->h, 0, ui_argb(165, 0x000000));
        ui_fill_round(g, x, y, w, h, 16.0f * s, ui_argb(255, 0x181B20));
        ui_stroke_round(g, x + 0.5f, y + 0.5f, w - 1, h - 1, 16.0f * s, 1.0f, ui_argb(40, 0xFFFFFF));
    }
    switch (st->modal) {
    case MD_ACTION:  modal_picker(st, g, x, y, w, h); break;
    case MD_KEYS:    modal_keys(st, g, x, y, w, h); break;
    case MD_APPS:    modal_apps(st, g, x, y, w, h); break;
    case MD_BUTTON:  modal_button(st, g, x, y, w, h); break;
    default:         modal_confirm(st, g, x, y, w, h); break;
    }
}

/* ---- Whole window ------------------------------------------------------------ */

static void draw_ring(sstate *st, GpGraphics *g, int zone_a, int zone_b)
{
    int fi = focus_index(st);
    const sitem *it;
    float r;
    if (!g || fi < 0 || !st->visible_focus) return;
    it = &st->items[fi];
    if (it->zone != zone_a && it->zone != zone_b) return;
    r = (it->kind == IK_CHIP || it->kind == IK_PROFILE || (it->kind == IK_M && it->id == ID_M_MOD))
            ? it->h / 2 : RADIUS * st->s;
    focus_ring(g, it->x, it->y, it->w, it->h, r, st->s);
}

/* Builds the item list and, with g, paints the window. */
static void layout(sstate *st, GpGraphics *g)
{
    float s = st->s, W = (float)st->w, Hh = (float)st->h, side = SIDE_W * s, foot = FOOT_H * s;
    float content_h;
    lc L;
    st->nitems = 0;
    if (g) GdipGraphicsClear(g, ui_argb(255, C_BG));
    paint_sidebar(st, g);
    draw_ring(st, g, Z_SIDE, Z_SIDE);

    memset(&L, 0, sizeof L);
    L.st = st; L.g = g; L.s = s; L.zone = Z_PAGE;
    L.x = side + PAD * s;
    L.w = W - L.x - PAD * s;
    if (L.w > MAX_CONTENT * s) L.w = MAX_CONTENT * s;
    if (L.w < 300.0f * s) L.w = 300.0f * s;
    L.y = 0;
    L.off = -st->scroll;
    L.c0 = 0;
    L.c1 = Hh - foot;
    if (g) GdipSetClipRect(g, side, 0, W - side, Hh - foot, CLIP_REPLACE);
    switch (st->page) {
    case SETTINGS_PAGE_GENERAL: page_general(&L); break;
    case SETTINGS_PAGE_POINTER: page_pointer(&L); break;
    case SETTINGS_PAGE_BUTTONS: page_buttons(&L); break;
    case SETTINGS_PAGE_RADIAL:  page_radial(&L); break;
    default:                    page_about(&L); break;
    }
    content_h = L.y + PAD * s;
    st->view_h = Hh - foot;
    st->max_scroll = maxf(0, content_h - st->view_h);
    draw_ring(st, g, Z_PAGE, Z_PAGE);
    if (g) {
        GdipResetClip(g);
        if (st->max_scroll > 0) {
            float vh = st->view_h, th = maxf(vh * vh / content_h, 40.0f * s);
            float ty = (vh - th) * (st->scroll / st->max_scroll);
            ui_fill_round(g, W - 10.0f * s, ty + 4.0f * s, 5.0f * s, th - 8.0f * s, 2.5f * s, ui_argb(70, 0xFFFFFF));
        }
    }
    paint_modal(st, g);
    if (st->modal && g) {
        GdipSetClipRect(g, 0, st->ml_y0 - 4.0f * s, W, st->ml_y1 - st->ml_y0 + 8.0f * s, CLIP_REPLACE);
        draw_ring(st, g, Z_MLIST, Z_MLIST);
        GdipResetClip(g);
        draw_ring(st, g, Z_MODAL, Z_MODAL);
    }
    paint_footer(st, g);   /* above the dimming: the legend stays readable */
}

static void relayout(sstate *st) { layout(st, NULL); }

static void invalidate(sstate *st)
{
    if (st->hwnd) InvalidateRect(st->hwnd, NULL, FALSE);
}

/* ---- Focus and scrolling ------------------------------------------------------ */

static void start_anim(sstate *st)
{
    if (st->debug || !st->hwnd) {
        st->scroll = st->scroll_to;
        st->mscroll = st->mscroll_to;
        return;
    }
    SetTimer(st->hwnd, TIMER_ANIM, ANIM_MS, NULL);
}

static void clamp_scroll(sstate *st)
{
    if (st->scroll_to > st->max_scroll) st->scroll_to = st->max_scroll;
    if (st->scroll_to < 0) st->scroll_to = 0;
    if (st->mscroll_to > st->mmax_scroll) st->mscroll_to = st->mmax_scroll;
    if (st->mscroll_to < 0) st->mscroll_to = 0;
}

static void ensure_visible(sstate *st, int idx)
{
    const sitem *it;
    float s = st->s, m = 28.0f * s;
    if (idx < 0) return;
    it = &st->items[idx];
    if (it->zone == Z_PAGE) {
        float vh = st->view_h;
        if (it->top < 220.0f * s) st->scroll_to = 0;
        else if (it->top - m < st->scroll_to) st->scroll_to = it->top - m;
        else if (it->top + it->h + m > st->scroll_to + vh) st->scroll_to = it->top + it->h + m - vh;
    } else if (it->zone == Z_MLIST) {
        float vh = st->ml_y1 - st->ml_y0;
        if (it->top - 8.0f * s < st->mscroll_to) st->mscroll_to = it->top - 8.0f * s;
        else if (it->top + it->h + 8.0f * s > st->mscroll_to + vh) st->mscroll_to = it->top + it->h + 8.0f * s - vh;
    }
    clamp_scroll(st);
    start_anim(st);
}

static void load_edit(sstate *st, const sitem *it)
{
    size_t mb;
    ui_utf8_to_w(field_buf(st, it->id, it->a, it->b, &mb), st->edit, EDIT_MAX);
    st->edit_len = (int)wcslen(st->edit);
    st->caret = st->edit_len;
    st->edit_key = item_key(it);
    st->edit_on = 1;
    st->edit_err[0] = 0;
    st->pend_hi = 0;
}

static void set_focus(sstate *st, int idx)
{
    sitem *it;
    if (idx < 0 || idx >= st->nitems) return;
    it = &st->items[idx];
    st->focus = item_key(it);
    st->has_focus = 1;
    if (it->kind == IK_TEXT) {
        if (!st->edit_on || !key_eq(st->edit_key, it->kind, it->id, it->a, it->b)) load_edit(st, it);
    } else {
        st->edit_on = 0;
        st->edit_err[0] = 0;
    }
    if (it->kind == IK_PAGE && it->a != st->page) {
        st->page = it->a;
        st->scroll = st->scroll_to = 0;
        relayout(st);
        return;
    }
    if (it->kind == IK_M && it->id == ID_M_GROUP && it->a != st->m_group) {
        st->m_group = it->a;
        st->mscroll = st->mscroll_to = 0;
        relayout(st);
        return;
    }
    ensure_visible(st, idx);
}

static int first_in_zone(const sstate *st, int zone)
{
    int i;
    for (i = 0; i < st->nitems; i++)
        if (st->items[i].zone == zone && navigable(st, &st->items[i])) return i;
    return -1;
}

/* Focus on something sensible if the focused item went away. */
static void fix_focus(sstate *st)
{
    int i;
    if (focus_index(st) >= 0) return;
    if (st->modal) {
        i = first_in_zone(st, Z_MLIST);
        if (i < 0) i = first_in_zone(st, Z_MODAL);
    } else {
        i = find_key(st, mkkey(IK_PAGE, 0, st->page, 0));
    }
    if (i >= 0) set_focus(st, i);
}

static float range_dist(float a0, float aw, float b0, float bw)
{
    if (b0 + bw <= a0) return a0 - (b0 + bw);
    if (b0 >= a0 + aw) return b0 - (a0 + aw);
    return 0;
}

/* Nearest item in direction dir (0 up, 1 right, 2 down, 3 left), or -1. */
static int nav_find(const sstate *st, int from, int dir)
{
    const sitem *c = &st->items[from];
    float cx = c->x + c->w / 2, cy = c->y + c->h / 2, best = 1e30f;
    int i, bi = -1, vertical = dir == 0 || dir == 2;
    for (i = 0; i < st->nitems; i++) {
        const sitem *t = &st->items[i];
        float tx = t->x + t->w / 2, ty = t->y + t->h / 2, prim, orth, score;
        if (i == from || !navigable(st, t)) continue;
        if (vertical && (!st->modal || st->modal == MD_ACTION) && t->zone != c->zone) continue;
        if (!vertical && t->zone != c->zone && t->zone == Z_PAGE && !zone_visible(st, t, ty)) continue;
        switch (dir) {
        case 0:  if (ty >= cy - 1.0f) continue; prim = c->y - (t->y + t->h); orth = range_dist(c->x, c->w, t->x, t->w); break;
        case 2:  if (ty <= cy + 1.0f) continue; prim = t->y - (c->y + c->h); orth = range_dist(c->x, c->w, t->x, t->w); break;
        case 1:  if (tx <= cx + 1.0f) continue; prim = t->x - (c->x + c->w); orth = range_dist(c->y, c->h, t->y, t->h); break;
        default: if (tx >= cx - 1.0f) continue; prim = c->x - (t->x + t->w); orth = range_dist(c->y, c->h, t->y, t->h); break;
        }
        if (prim < 0) prim = 0;
        score = prim + orth * 2.0f;
        if (score < best) { best = score; bi = i; }
    }
    /* Left out of the page goes to the page's entry in the sidebar. */
    if (bi >= 0 && c->zone == Z_PAGE && st->items[bi].zone == Z_SIDE) {
        int k = find_key(st, mkkey(IK_PAGE, 0, st->page, 0));
        if (k >= 0) bi = k;
    }
    return bi;
}

static void changed(sstate *st);

static void adjust(sstate *st, const sitem *it, int dir, int mult)
{
    if (it->kind == IK_SLIDER) {
        const slider_def *d = slider_find(it->id);
        float v;
        if (!d) return;
        v = snap_value(d, slider_get(st, it->id) + (float)(dir * mult) * d->step);
        if (v != slider_get(st, it->id)) { slider_set(st, it->id, v); changed(st); }
    } else if (it->kind == IK_CHOICE) {
        int v = choice_get(st, it->id) + dir;
        if (v >= 0 && v < choice_count(it->id) && v != choice_get(st, it->id)) {
            choice_set(st, it->id, v);
            changed(st);
        }
    }
}

static void nav(sstate *st, int dir, int mult)
{
    int fi, j;
    relayout(st);
    fix_focus(st);
    fi = focus_index(st);
    if (!st->visible_focus) {
        st->visible_focus = 1;
        if (fi >= 0) { ensure_visible(st, fi); invalidate(st); return; }
    }
    if (fi < 0) { invalidate(st); return; }
    if ((dir == 1 || dir == 3) &&
        (st->items[fi].kind == IK_SLIDER || st->items[fi].kind == IK_CHOICE)) {
        adjust(st, &st->items[fi], dir == 1 ? 1 : -1, mult);
        invalidate(st);
        return;
    }
    j = nav_find(st, fi, dir);
    if (j >= 0) set_focus(st, j);
    invalidate(st);
}

static void tab_step(sstate *st, int d)
{
    int fi, i, n;
    relayout(st);
    fix_focus(st);
    st->visible_focus = 1;
    fi = focus_index(st);
    n = st->nitems;
    for (i = 1; i <= n && fi >= 0; i++) {
        int k = ((fi + d * i) % n + n) % n;
        if (navigable(st, &st->items[k])) { set_focus(st, k); break; }
    }
    invalidate(st);
}

static void page_step(sstate *st, int d)
{
    int fi, in_side;
    relayout(st);
    fi = focus_index(st);
    if (st->modal == MD_ACTION) {
        int g = (st->m_group + d + CAT_COUNT) % CAT_COUNT;
        int k = find_key(st, mkkey(IK_M, ID_M_GROUP, g, 0));
        if (k >= 0) set_focus(st, k);
        invalidate(st);
        return;
    }
    if (st->modal) return;
    in_side = fi < 0 || st->items[fi].zone == Z_SIDE;
    st->page = (st->page + d + SETTINGS_PAGE_COUNT) % SETTINGS_PAGE_COUNT;
    st->scroll = st->scroll_to = 0;
    st->edit_on = 0;
    relayout(st);
    if (in_side) {
        st->focus = mkkey(IK_PAGE, 0, st->page, 0);
        st->has_focus = 1;
    } else {
        int k = first_in_zone(st, Z_PAGE);
        if (k >= 0) set_focus(st, k);
    }
    invalidate(st);
}

/* ---- Saving ---------------------------------------------------------------- */

static void set_status(sstate *st, const wchar_t *t, int kind)
{
    wcopy(st->status, 192, t);
    st->status_kind = kind;
}

static void changed(sstate *st)
{
    if (st->debug) return;
    st->dirty = 1;
    if (H.apply) H.apply(&st->cfg);
    if (st->hwnd) SetTimer(st->hwnd, TIMER_SAVE, SAVE_DELAY_MS, NULL);
    invalidate(st);
}

static void flush_save(sstate *st)
{
    char err[200];
    if (st->hwnd) KillTimer(st->hwnd, TIMER_SAVE);
    if (!st->dirty || st->debug) return;
    st->dirty = 0;
    err[0] = 0;
    if (!H.save) return;
    if (H.save(&st->cfg, err, sizeof err)) {
        set_status(st, L"Saved", 1);
    } else {
        wchar_t w[160], line[192];
        ui_utf8_to_w(err[0] ? err : "unknown error", w, 160);
        _snwprintf(line, 192, L"Not saved: %ls", w);
        line[191] = 0;
        set_status(st, line, 2);
    }
    invalidate(st);
}

/* ---- Text editing ------------------------------------------------------------- */

static int editing(const sstate *st)
{
    return st->edit_on && st->has_focus && st->focus.kind == IK_TEXT && key_eq(st->edit_key, st->focus.kind,
                                                                                 st->focus.id, st->focus.a,
                                                                                 st->focus.b);
}

static int ci_eq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return *a == *b;
}

/* Copies the edit buffer into the settings if it is valid. */
static void commit_edit(sstate *st)
{
    char u[256], *p, *e;
    size_t mb, n;
    char *dst;
    skey k = st->edit_key;
    int i;
    n = (size_t)WideCharToMultiByte(CP_UTF8, 0, st->edit, st->edit_len, u, (int)sizeof u - 1, NULL, NULL);
    u[n] = 0;
    p = u;
    while (*p == ' ') p++;
    e = p + strlen(p);
    while (e > p && e[-1] == ' ') *--e = 0;
    dst = field_buf(st, k.id, k.a, k.b, &mb);
    st->edit_err[0] = 0;
    if (k.id == ID_TXT_PROFILE) {
        if (!*p) { wcopy(st->edit_err, 96, L"A profile needs a name"); return; }
        if (ci_eq(p, "default")) { wcopy(st->edit_err, 96, L"\"default\" is taken by the Default profile"); return; }
        for (i = 1; i < st->cfg.profile_count; i++)
            if (i != st->prof && ci_eq(st->cfg.profiles[i].name, p)) {
                wcopy(st->edit_err, 96, L"Another profile has this name");
                return;
            }
    }
    if (strlen(p) > mb) return;
    if (!strcmp(dst, p)) return;
    memset(dst, 0, mb + 1);
    memcpy(dst, p, strlen(p));
    changed(st);
}

static int edit_fits(const sstate *st, const wchar_t *buf, int len)
{
    size_t mb;
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, len, NULL, 0, NULL, NULL);
    field_buf((sstate *)st, st->edit_key.id, st->edit_key.a, st->edit_key.b, &mb);
    return len < EDIT_MAX - 1 && n >= 0 && (size_t)n <= mb;
}

static void edit_insert(sstate *st, const wchar_t *chars, int k)
{
    wchar_t tmp[EDIT_MAX + 4];
    int i;
    if (st->edit_len + k >= EDIT_MAX - 1) return;
    for (i = 0; i < k; i++)
        if (field_rejects(st->edit_key.id, chars[i])) return;
    memcpy(tmp, st->edit, (size_t)st->caret * sizeof(wchar_t));
    memcpy(tmp + st->caret, chars, (size_t)k * sizeof(wchar_t));
    memcpy(tmp + st->caret + k, st->edit + st->caret, (size_t)(st->edit_len - st->caret) * sizeof(wchar_t));
    if (!edit_fits(st, tmp, st->edit_len + k)) { MessageBeep(MB_OK); return; }
    memcpy(st->edit, tmp, (size_t)(st->edit_len + k) * sizeof(wchar_t));
    st->edit_len += k;
    st->edit[st->edit_len] = 0;
    st->caret += k;
    commit_edit(st);
    invalidate(st);
}

static void edit_delete(sstate *st, int back)
{
    int from, to;
    if (back) {
        if (st->caret == 0) return;
        to = st->caret;
        from = to - 1;
        if (from > 0 && IS_LOW_SURROGATE(st->edit[from]) && IS_HIGH_SURROGATE(st->edit[from - 1])) from--;
    } else {
        if (st->caret >= st->edit_len) return;
        from = st->caret;
        to = from + 1;
        if (to < st->edit_len && IS_HIGH_SURROGATE(st->edit[from]) && IS_LOW_SURROGATE(st->edit[to])) to++;
    }
    memmove(st->edit + from, st->edit + to, (size_t)(st->edit_len - to + 1) * sizeof(wchar_t));
    st->edit_len -= to - from;
    st->caret = from;
    commit_edit(st);
    invalidate(st);
}

static void edit_char(sstate *st, wchar_t c)
{
    wchar_t two[2];
    if (!editing(st)) return;
    if (IS_HIGH_SURROGATE(c)) { st->pend_hi = c; return; }
    if (IS_LOW_SURROGATE(c)) {
        if (!st->pend_hi) return;
        two[0] = st->pend_hi; two[1] = c;
        st->pend_hi = 0;
        edit_insert(st, two, 2);
        return;
    }
    st->pend_hi = 0;
    edit_insert(st, &c, 1);
}

/* ---- Apps that are open now ----------------------------------------------- */

static BOOL CALLBACK enum_app(HWND w, LPARAM lp)
{
    sstate *st = (sstate *)lp;
    DWORD pid = 0, n = MAX_PATH;
    HANDLE h;
    wchar_t path[MAX_PATH], *base;
    char name[64];
    int i, len;
    if (st->napps >= MAX_APPS || !ui_is_app_window(w)) return TRUE;
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return TRUE;
    h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return TRUE;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) {
        base = wcsrchr(path, L'\\');
        base = base ? base + 1 : path;
        CharLowerW(base);
        len = WideCharToMultiByte(CP_UTF8, 0, base, -1, name, (int)sizeof name, NULL, NULL);
        if (len > 1 && !strchr(name, ' ') && strcmp(name, "applicationframehost.exe") != 0) {
            for (i = 0; i < st->napps; i++)
                if (!strcmp(st->apps[i], name)) break;
            if (i == st->napps) strcpy(st->apps[st->napps++], name);
        }
    }
    CloseHandle(h);
    return TRUE;
}

static int cmp_app(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static void refresh_apps(sstate *st, int purpose)
{
    int i, k = 0;
    const char *skip = NULL;
    st->napps = 0;
    if (st->debug) {
        static const char *const fake[] = { "chrome.exe", "code.exe", "explorer.exe", "notepad.exe", "spotify.exe",
                                            "vlc.exe", "windowsterminal.exe" };
        for (i = 0; i < 7; i++) strcpy(st->apps[st->napps++], fake[i]);
    } else {
        EnumWindows(enum_app, (LPARAM)st);
        qsort(st->apps, (size_t)st->napps, sizeof st->apps[0], cmp_app);
    }
    if (purpose == P_ADD_FS) skip = st->cfg.fullscreen_apps;
    else if (purpose == P_ADD_PAUSE) skip = st->cfg.pause_apps;
    else if (purpose == P_ADD_MATCH) skip = cur_prof(st)->match;
    for (i = 0; i < st->napps; i++) {
        int drop = skip && list_has(skip, st->apps[i]);
        if (purpose == P_NEW_PROFILE) {
            int p;
            for (p = 1; p < st->cfg.profile_count; p++)
                if (list_has(st->cfg.profiles[p].match, st->apps[i])) drop = 1;
        }
        if (!drop) {
            if (k != i) strcpy(st->apps[k], st->apps[i]);
            k++;
        }
    }
    st->napps = k;
}

/* ---- Dialog open and close -------------------------------------------------- */

static void open_modal(sstate *st, int modal)
{
    if (!st->modal) {
        st->ret_focus = st->focus;
        st->ret_focus2 = st->focus;
    }
    st->modal = modal;
    st->mscroll = st->mscroll_to = 0;
    st->edit_on = 0;
    st->has_focus = 0;
}

static void close_modal(sstate *st)
{
    int i;
    st->modal = MD_NONE;
    st->focus = st->ret_focus2;
    st->has_focus = 1;
    relayout(st);
    i = find_key(st, st->ret_focus2);
    if (i < 0) {
        st->focus = st->ret_focus;
        i = find_key(st, st->ret_focus);
    }
    if (i >= 0) set_focus(st, i);
    else fix_focus(st);
    invalidate(st);
}

static void open_picker(sstate *st, int kind, int btn, int mod, int slot)
{
    const action *a;
    int ci, i;
    open_modal(st, MD_ACTION);
    st->t_kind = kind; st->t_btn = btn; st->t_mod = mod; st->t_slot = slot;
    a = cur_target(st);
    ci = catalog_find(a);
    st->m_group = ci >= 0 && a->type != ACT_NONE ? catalog_get(ci)->group : 0;
    relayout(st);
    if (a->type == ACT_NONE) i = find_key(st, mkkey(IK_M, ID_M_NOTHING, 0, 0));
    else if (ci >= 0) i = find_key(st, mkkey(IK_M, ID_M_ENTRY, ci, 0));
    else if (a->type == ACT_KEYS) i = find_key(st, mkkey(IK_M, ID_M_KEYS, 0, 0));
    else i = -1;
    if (i < 0) i = find_key(st, mkkey(IK_M, ID_M_GROUP, st->m_group, 0));
    if (i >= 0) set_focus(st, i);
    invalidate(st);
}

static void open_keys(sstate *st)
{
    const action *a = cur_target(st);
    int i, k;
    st->m_mods = 0;
    st->m_key = 0;
    if (a->type == ACT_KEYS && a->nkeys > 0) {
        for (i = 0; i < a->nkeys; i++) {
            int key = a->keys[i], m;
            for (m = 0; m < 4; m++)
                if (key == mod_keys[m]) break;
            if (m < 4) st->m_mods |= 1 << m;
            else st->m_key = key;
        }
    }
    st->modal = MD_KEYS;
    st->mscroll = st->mscroll_to = 0;
    relayout(st);
    k = st->m_key ? find_key(st, mkkey(IK_M, ID_M_KEY, st->m_key, 0)) : -1;
    if (k < 0) k = find_key(st, mkkey(IK_M, ID_M_MOD, 0, 0));
    if (k >= 0) set_focus(st, k);
    invalidate(st);
}

static void set_target(sstate *st, const action *a)
{
    action *t = cur_target(st);
    if (!memcmp(t, a, sizeof *a)) return;
    if (st->t_kind == T_RADIAL) {
        /* The menu shows only the label: keep it in step with the action
         * unless the user wrote one of their own. */
        char *lab = st->cfg.radial[st->t_slot].label, old[96], neu[96];
        wchar_t w[96];
        size_t n;
        action_text(t, w, 96);
        WideCharToMultiByte(CP_UTF8, 0, w, -1, old, (int)sizeof old, NULL, NULL);
        if (!lab[0] || !strcmp(lab, old) || t->type == ACT_NONE) {
            action_text(a, w, 96);
            WideCharToMultiByte(CP_UTF8, 0, a->type == ACT_NONE ? L"" : w, -1, neu, (int)sizeof neu, NULL, NULL);
            n = strlen(neu);
            if (n >= RADIAL_LABEL_MAX) {
                n = RADIAL_LABEL_MAX - 1;
                while (n > 0 && ((unsigned char)neu[n] & 0xC0u) == 0x80u) n--;
            }
            while (n > 0 && neu[n - 1] == ' ') n--;
            memset(lab, 0, RADIAL_LABEL_MAX);
            memcpy(lab, neu, n);
            for (n = 0; lab[n]; n++)
                if (lab[n] == '|' || lab[n] == ';') lab[n] = '/';
        }
    }
    *t = *a;
    if (st->t_kind == T_LAYER && a->type == ACT_NONE)
        memset(cur_prof(st)->layer_label[st->t_mod][st->t_btn], 0, LAYER_LABEL_MAX);
    if (st->t_kind == T_LAYER && a->type != ACT_NONE)
        st->ret_focus2 = mkkey(IK_ACTION, ID_ACT_LAYER, st->t_mod, st->t_btn);
    changed(st);
    if (st->prof == 0 && (st->t_kind == T_TAP || st->t_kind == T_HOLD) && types_letter(a) &&
        (is_face(st->t_btn) || is_dpad(st->t_btn)))
        set_status(st, L"Careful: this button now types a letter in every app", 2);
}

static void open_apps(sstate *st, int purpose)
{
    open_modal(st, MD_APPS);
    st->m_purpose = purpose;
    refresh_apps(st, purpose);
    relayout(st);
    fix_focus(st);
    invalidate(st);
}

static void open_confirm(sstate *st, int purpose)
{
    int k;
    open_modal(st, MD_CONFIRM);
    st->m_purpose = purpose;
    relayout(st);
    k = find_key(st, mkkey(IK_M, ID_M_CANCEL, 0, 0));
    if (k >= 0) set_focus(st, k);
    invalidate(st);
}

static void add_app_chosen(sstate *st, const char *exe)
{
    if (st->m_purpose == P_NEW_PROFILE) {
        profile *np;
        char name[PROFILE_NAME_MAX];
        size_t n = strlen(exe);
        int i, tries;
        if (st->cfg.profile_count >= CONFIG_MAX_PROFILES) {
            set_status(st, L"There can be up to 16 profiles", 2);
            return;
        }
        if (n > 4 && !strcmp(exe + n - 4, ".exe")) n -= 4;
        if (n > PROFILE_NAME_MAX - 4) n = PROFILE_NAME_MAX - 4;
        memcpy(name, exe, n);
        name[n] = 0;
        for (i = 0; name[i]; i++)
            if (name[i] == ']') name[i] = '_';
        for (tries = 2; tries < 10; tries++) {
            int clash = ci_eq(name, "default");
            for (i = 1; i < st->cfg.profile_count; i++)
                if (ci_eq(st->cfg.profiles[i].name, name)) clash = 1;
            if (!clash) break;
            name[n] = 0;
            sprintf(name + n, "%d", tries);
        }
        np = &st->cfg.profiles[st->cfg.profile_count];
        memcpy(np, &st->cfg.profiles[0], sizeof *np);
        memset(np->name, 0, sizeof np->name);
        memset(np->match, 0, sizeof np->match);
        strcpy(np->name, name);
        list_add(np->match, sizeof np->match, exe);
        st->prof = st->cfg.profile_count++;
        st->ret_focus2 = mkkey(IK_PROFILE, 0, st->prof, 0);
        changed(st);
    } else {
        size_t cap;
        int id = st->m_purpose == P_ADD_FS ? ID_LIST_FS : st->m_purpose == P_ADD_PAUSE ? ID_LIST_PAUSE : ID_LIST_MATCH;
        char *b = list_buf(st, id, &cap);
        if (!list_add(b, cap, exe)) set_status(st, L"The list is full", 2);
        else changed(st);
    }
}

static void confirm_yes(sstate *st)
{
    static config d;   /* large */
    switch (st->m_purpose) {
    case C_DEL_PROFILE:
        if (st->prof > 0 && st->prof < st->cfg.profile_count) {
            int i;
            for (i = st->prof; i < st->cfg.profile_count - 1; i++)
                memcpy(&st->cfg.profiles[i], &st->cfg.profiles[i + 1], sizeof st->cfg.profiles[i]);
            st->cfg.profile_count--;
            memset(&st->cfg.profiles[st->cfg.profile_count], 0, sizeof st->cfg.profiles[0]);
            st->prof = 0;
            st->ret_focus2 = mkkey(IK_PROFILE, 0, 0, 0);
            changed(st);
        }
        break;
    case C_RESET_PROFILE:
        if (st->prof == 0) {
            config_defaults(&d);
            memcpy(&st->cfg.profiles[0], &d.profiles[0], sizeof d.profiles[0]);
        } else {
            profile *p = cur_prof(st);
            char name[PROFILE_NAME_MAX], match[PROFILE_MATCH_MAX];
            memcpy(name, p->name, sizeof name);
            memcpy(match, p->match, sizeof match);
            memcpy(p, &st->cfg.profiles[0], sizeof *p);
            memcpy(p->name, name, sizeof name);
            memcpy(p->match, match, sizeof match);
        }
        changed(st);
        break;
    default:
        config_defaults(&d);
        memcpy(&st->cfg, &d, sizeof d);
        st->prof = 0;
        changed(st);
        set_status(st, L"Everything is back to the defaults", 1);
        break;
    }
}

/* Work that may show dialogs or start programs runs from the window's own
 * message, not inside the controller tick. */
static void defer(sstate *st, int id)
{
    if (st->debug || !st->hwnd) return;
    PostMessageW(st->hwnd, WM_SET_DEFER, (WPARAM)id, 0);
}

static void refresh_about(sstate *st)
{
    if (st->debug) return;
    st->autostart = H.autostart_get ? H.autostart_get() : 0;
    st->running_installed = H.running_installed ? H.running_installed() : 0;
    st->inst_ver[0] = 0;
    st->installed = H.installed_version ? H.installed_version(st->inst_ver, 32) : 0;
}

static void run_deferred(sstate *st, int id)
{
    const wchar_t *cfg = H.config_path ? H.config_path() : NULL;
    switch (id) {
    case ID_INSTALL:
        flush_save(st);
        if (H.install) H.install(st->hwnd);
        refresh_about(st);
        break;
    case ID_UNINSTALL:
        flush_save(st);
        if (H.uninstall) H.uninstall(st->hwnd);
        refresh_about(st);
        break;
    case ID_WEBSITE:
        if (H.open_path) H.open_path(APP_REPO_URL_W);
        break;
    case ID_OPEN_FILE:
        flush_save(st);
        if (H.open_path && cfg) H.open_path(cfg);
        break;
    case ID_OPEN_FOLDER:
        if (H.open_path && cfg) {
            wchar_t dir[MAX_PATH], *sl;
            wcopy(dir, MAX_PATH, cfg);
            sl = wcsrchr(dir, L'\\');
            if (sl) *sl = 0;
            H.open_path(dir);
        }
        break;
    default:
        break;
    }
    invalidate(st);
}

/* ---- Activation --------------------------------------------------------------- */

/* from_pad: the controller's south; mx: pointer x for a click, < 0 otherwise. */
static int activate(sstate *st, int idx, int from_pad, int mx)
{
    sitem it;
    if (idx < 0 || idx >= st->nitems) return SETTINGS_PAD_NONE;
    it = st->items[idx];
    if (it.flags & F_DISABLED) return SETTINGS_PAD_NONE;
    switch (it.kind) {
    case IK_PAGE:
        set_focus(st, idx);
        if (from_pad || mx < 0) {
            int k;
            relayout(st);
            k = first_in_zone(st, Z_PAGE);
            if (k >= 0) set_focus(st, k);
        }
        break;
    case IK_TOGGLE:
        set_focus(st, idx);
        if (it.id == ID_AUTOSTART) {
            if (!st->debug && H.autostart_set) H.autostart_set(!st->autostart);
            st->autostart = H.autostart_get && !st->debug ? H.autostart_get() : !st->autostart;
        } else {
            config *c = &st->cfg;
            switch (it.id) {
            case ID_ENABLED:  c->start_enabled = !c->start_enabled; break;
            case ID_RUMBLE:   c->rumble = !c->rumble; break;
            case ID_PAUSE_FS: c->pause_fullscreen = !c->pause_fullscreen; break;
            case ID_LEARN:    c->learn_words = !c->learn_words; break;
            case ID_SMOOTH:   c->mouse.smooth_scroll = !c->mouse.smooth_scroll; break;
            case ID_INVERT:   c->mouse.scroll_invert = !c->mouse.scroll_invert; break;
            default: break;
            }
            changed(st);
        }
        break;
    case IK_SLIDER:
        set_focus(st, idx);
        if (mx >= 0 && it.aw > 0) {
            const slider_def *d = slider_find(it.id);
            float f = ((float)mx - it.ax) / it.aw;
            if (d && f >= -0.05f && f <= 1.05f) {
                float v = snap_value(d, d->lo + (f < 0 ? 0 : f > 1 ? 1 : f) * (d->hi - d->lo));
                if (v != slider_get(st, it.id)) { slider_set(st, it.id, v); changed(st); }
                st->drag = 1;
                st->drag_key = item_key(&it);
            }
        }
        break;
    case IK_CHOICE:
        set_focus(st, idx);
        if (mx >= 0 && it.aw > 0) {
            int seg = (int)floorf(((float)mx - it.ax) / it.aw);
            if (seg >= 0 && seg < choice_count(it.id) && seg != choice_get(st, it.id)) {
                choice_set(st, it.id, seg);
                changed(st);
            }
        } else {
            choice_set(st, it.id, (choice_get(st, it.id) + 1) % choice_count(it.id));
            changed(st);
        }
        break;
    case IK_CHIP: {
        size_t cap;
        char *b = list_buf(st, it.id, &cap);
        list_remove(b, cap, it.a);
        changed(st);
        relayout(st);
        if (find_key(st, item_key(&it)) < 0) {
            int k = find_key(st, mkkey(IK_CHIP, it.id, it.a - 1, 0));
            if (k < 0) k = find_key(st, mkkey(IK_BUTTON, ID_ADD_APP, it.id, 0));
            if (k >= 0) set_focus(st, k);
        }
        break;
    }
    case IK_PROFILE:
        set_focus(st, idx);
        if (st->prof != it.a) {
            st->prof = it.a;
            st->edit_on = 0;
        }
        break;
    case IK_ACTION:
        set_focus(st, idx);
        switch (it.id) {
        case ID_ACT_TAP:   open_picker(st, T_TAP, it.a, 0, 0); break;
        case ID_ACT_HOLD:  open_picker(st, T_HOLD, it.a, 0, 0); break;
        case ID_ACT_LAYER: open_picker(st, T_LAYER, it.b, it.a, 0); break;
        default:           open_picker(st, T_RADIAL, 0, 0, it.a); break;
        }
        break;
    case IK_TEXT:
        set_focus(st, idx);
        if (from_pad) return SETTINGS_PAD_KEYBOARD;
        break;
    case IK_BUTTON:
        set_focus(st, idx);
        switch (it.id) {
        case ID_ADD_APP:
            open_apps(st, it.a == ID_LIST_FS ? P_ADD_FS : it.a == ID_LIST_PAUSE ? P_ADD_PAUSE : P_ADD_MATCH);
            break;
        case ID_ADD_PROFILE:   open_apps(st, P_NEW_PROFILE); break;
        case ID_DEL_PROFILE:   open_confirm(st, C_DEL_PROFILE); break;
        case ID_RESET_PROFILE: open_confirm(st, C_RESET_PROFILE); break;
        case ID_RESET_ALL:     open_confirm(st, C_RESET_ALL); break;
        case ID_ADD_LAYER: {
            int k;
            open_modal(st, MD_BUTTON);
            st->m_button = it.a;
            relayout(st);
            k = first_in_zone(st, Z_MODAL);
            if (k >= 0) set_focus(st, k);
            break;
        }
        case ID_DEL_LAYER:
            memset(&cur_prof(st)->layer[it.a][it.b], 0, sizeof(action));
            memset(cur_prof(st)->layer_label[it.a][it.b], 0, LAYER_LABEL_MAX);
            changed(st);
            relayout(st);
            {
                int k = find_key(st, mkkey(IK_BUTTON, ID_ADD_LAYER, it.a, 0));
                if (k >= 0) set_focus(st, k);
            }
            break;
        default:
            defer(st, it.id);
            break;
        }
        break;
    case IK_M:
        switch (it.id) {
        case ID_M_GROUP:
            set_focus(st, idx);
            if (from_pad || mx < 0) {
                int k;
                relayout(st);
                k = first_in_zone(st, Z_MLIST);
                if (k >= 0) set_focus(st, k);
            }
            break;
        case ID_M_ENTRY: {
            action a;
            const catalog_entry *e = catalog_get(it.a);
            if (e && action_parse(&a, e->text) == 0) set_target(st, &a);
            close_modal(st);
            break;
        }
        case ID_M_NOTHING: {
            action a;
            memset(&a, 0, sizeof a);
            set_target(st, &a);
            close_modal(st);
            break;
        }
        case ID_M_KEYS:   open_keys(st); break;
        case ID_M_MOD:
            set_focus(st, idx);
            st->m_mods ^= 1 << it.a;
            break;
        case ID_M_KEY:
            set_focus(st, idx);
            st->m_key = st->m_key == it.a ? 0 : it.a;
            break;
        case ID_M_USE: {
            action a;
            if (builder_action(st, &a)) set_target(st, &a);
            close_modal(st);
            break;
        }
        case ID_M_APP:
            if (it.a < st->napps) add_app_chosen(st, st->apps[it.a]);
            close_modal(st);
            break;
        case ID_M_BUTTON: {
            int m = st->m_button;
            st->ret_focus2 = mkkey(IK_BUTTON, ID_ADD_LAYER, m, 0);
            open_picker(st, T_LAYER, it.a, m, 0);   /* keeps the focus to return to */
            break;
        }
        case ID_M_YES:
            confirm_yes(st);
            close_modal(st);
            break;
        default:
            close_modal(st);
            break;
        }
        break;
    default:
        break;
    }
    invalidate(st);
    return SETTINGS_PAD_NONE;
}

static void go_back(sstate *st)
{
    int fi;
    relayout(st);
    fi = focus_index(st);
    if (st->modal) {
        close_modal(st);
        return;
    }
    if (fi >= 0 && st->items[fi].zone == Z_PAGE) {
        int k = find_key(st, mkkey(IK_PAGE, 0, st->page, 0));
        st->visible_focus = 1;
        if (k >= 0) set_focus(st, k);
        invalidate(st);
        return;
    }
    settings_close();
}

/* ---- Keyboard ----------------------------------------------------------------- */

static int vk_to_key(UINT vk)
{
    if (vk >= 'A' && vk <= 'Z') return KEY_A + (int)(vk - 'A');
    if (vk >= '0' && vk <= '9') return KEY_0 + (int)(vk - '0');
    if (vk >= VK_F1 && vk <= VK_F12) return KEY_F1 + (int)(vk - VK_F1);
    switch (vk) {
    case VK_RETURN: return KEY_ENTER;
    case VK_ESCAPE: return KEY_ESCAPE;
    case VK_BACK: return KEY_BACKSPACE;
    case VK_TAB: return KEY_TAB;
    case VK_SPACE: return KEY_SPACE;
    case VK_INSERT: return KEY_INSERT;
    case VK_DELETE: return KEY_DELETE;
    case VK_HOME: return KEY_HOME;
    case VK_END: return KEY_END;
    case VK_PRIOR: return KEY_PAGE_UP;
    case VK_NEXT: return KEY_PAGE_DOWN;
    case VK_LEFT: return KEY_LEFT;
    case VK_RIGHT: return KEY_RIGHT;
    case VK_UP: return KEY_UP;
    case VK_DOWN: return KEY_DOWN;
    case VK_CAPITAL: return KEY_CAPS_LOCK;
    case VK_SNAPSHOT: return KEY_PRINT_SCREEN;
    case VK_APPS: return KEY_CONTEXT_MENU;
    case VK_VOLUME_UP: return KEY_VOLUME_UP;
    case VK_VOLUME_DOWN: return KEY_VOLUME_DOWN;
    case VK_VOLUME_MUTE: return KEY_VOLUME_MUTE;
    case VK_MEDIA_PLAY_PAUSE: return KEY_MEDIA_PLAY_PAUSE;
    case VK_MEDIA_NEXT_TRACK: return KEY_MEDIA_NEXT;
    case VK_MEDIA_PREV_TRACK: return KEY_MEDIA_PREV;
    case VK_MEDIA_STOP: return KEY_MEDIA_STOP;
    case VK_BROWSER_BACK: return KEY_BROWSER_BACK;
    case VK_BROWSER_FORWARD: return KEY_BROWSER_FORWARD;
    case VK_BROWSER_REFRESH: return KEY_BROWSER_REFRESH;
    case VK_BROWSER_HOME: return KEY_BROWSER_HOME;
    default: return 0;
    }
}

static int down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

/* A chord pressed on a real keyboard while the key builder is open. Plain
 * Tab, Enter, Escape, Space and arrows keep their usual meaning there. */
static int builder_key(sstate *st, UINT vk)
{
    int k = vk_to_key(vk), mods = 0;
    if (!k) return 0;
    if (down(VK_CONTROL)) mods |= M_CTRL;
    if (down(VK_MENU)) mods |= M_ALT;
    if (down(VK_SHIFT)) mods |= M_SHIFT;
    if (down(VK_LWIN) || down(VK_RWIN)) mods |= M_WIN;
    if (!(mods & (M_CTRL | M_ALT | M_WIN)) &&
        (vk == VK_TAB || vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_SPACE || vk == VK_UP || vk == VK_DOWN ||
         vk == VK_LEFT || vk == VK_RIGHT))
        return 0;
    st->m_mods = mods;
    st->m_key = k;
    relayout(st);
    {
        int i = find_key(st, mkkey(IK_M, ID_M_KEY, k, 0));
        if (i >= 0) set_focus(st, i);
    }
    invalidate(st);
    return 1;
}

static void on_key(sstate *st, UINT vk)
{
    int ed = editing(st), fi;
    if (st->modal == MD_KEYS && builder_key(st, vk)) return;
    switch (vk) {
    case VK_UP:    nav(st, 0, 1); break;
    case VK_DOWN:  nav(st, 2, 1); break;
    case VK_LEFT:
    case VK_RIGHT:
        if (ed) {
            if (vk == VK_LEFT && st->caret > 0) {
                st->caret--;
                if (st->caret > 0 && IS_LOW_SURROGATE(st->edit[st->caret])) st->caret--;
            } else if (vk == VK_RIGHT && st->caret < st->edit_len) {
                st->caret++;
                if (st->caret < st->edit_len && IS_LOW_SURROGATE(st->edit[st->caret])) st->caret++;
            }
            invalidate(st);
        } else {
            nav(st, vk == VK_LEFT ? 3 : 1, 1);
        }
        break;
    case VK_HOME: if (ed) { st->caret = 0; invalidate(st); } break;
    case VK_END:  if (ed) { st->caret = st->edit_len; invalidate(st); } break;
    case VK_TAB:
        if (down(VK_CONTROL)) page_step(st, down(VK_SHIFT) ? -1 : 1);
        else tab_step(st, down(VK_SHIFT) ? -1 : 1);
        break;
    case VK_BACK:   if (ed) edit_delete(st, 1); break;
    case VK_DELETE: if (ed) edit_delete(st, 0); break;
    case VK_ESCAPE: go_back(st); break;
    case VK_RETURN:
    case VK_SPACE:
        if (ed) break;
        relayout(st);
        fix_focus(st);
        st->visible_focus = 1;
        fi = focus_index(st);
        if (fi >= 0) activate(st, fi, 0, -1);
        break;
    case VK_PRIOR:
    case VK_NEXT:
        if (st->modal) st->mscroll_to += (vk == VK_NEXT ? 1.0f : -1.0f) * (st->ml_y1 - st->ml_y0) * 0.8f;
        else st->scroll_to += (vk == VK_NEXT ? 1.0f : -1.0f) * st->view_h * 0.8f;
        clamp_scroll(st);
        start_anim(st);
        break;
    default:
        break;
    }
}

/* ---- Controller ---------------------------------------------------------------- */

void settings_pad_reset(void)
{
    S.pad_prev = 0;
    S.rep_dir = -1;
    S.rep_count = 0;
}

int settings_pad(unsigned b, double now)
{
    sstate *st = &S;
    unsigned pressed = b & ~st->pad_prev;
    int dir = -1, r = SETTINGS_PAD_NONE;
    st->pad_prev = b;
    if (!st->hwnd) return r;

    if (pressed & PAD_BIT(PAD_START)) { settings_close(); return r; }
    if (pressed & PAD_BIT(PAD_NORTH)) r = SETTINGS_PAD_KEYBOARD;
    if (pressed & PAD_BIT(PAD_SOUTH)) {
        int fi;
        relayout(st);
        /* After pointing with the stick, south acts on what is under the pointer. */
        if (!st->visible_focus && st->has_hover) {
            int h = find_key(st, st->hover);
            if (h >= 0 && navigable(st, &st->items[h])) set_focus(st, h);
        }
        fix_focus(st);
        fi = focus_index(st);
        if (fi >= 0 && activate(st, fi, 1, -1) == SETTINGS_PAD_KEYBOARD) r = SETTINGS_PAD_KEYBOARD;
    }
    if (!st->hwnd) return r;
    if (pressed & PAD_BIT(PAD_EAST)) { go_back(st); if (!st->hwnd) return r; }
    if (pressed & (PAD_BIT(PAD_LB) | PAD_BIT(PAD_LT))) page_step(st, -1);
    if (pressed & (PAD_BIT(PAD_RB) | PAD_BIT(PAD_RT))) page_step(st, 1);

    if (b & PAD_BIT(PAD_UP)) dir = 0;
    else if (b & PAD_BIT(PAD_DOWN)) dir = 2;
    else if (b & PAD_BIT(PAD_LEFT)) dir = 3;
    else if (b & PAD_BIT(PAD_RIGHT)) dir = 1;
    if (dir != st->rep_dir) {
        st->rep_dir = dir;
        st->rep_count = 0;
        if (dir >= 0) {
            nav(st, dir, 1);
            st->rep_next = now + 380.0;
        }
    } else if (dir >= 0 && now >= st->rep_next) {
        int fi, mult = 1;
        st->rep_count++;
        relayout(st);
        fi = focus_index(st);
        /* Held on a slider: faster after a while. */
        if (fi >= 0 && st->items[fi].kind == IK_SLIDER && st->rep_count > 10) {
            const slider_def *d = slider_find(st->items[fi].id);
            int steps = d ? (int)((d->hi - d->lo) / d->step) : 1;
            mult = steps / 25;
            if (mult < 1) mult = 1;
        }
        nav(st, dir, mult);
        st->rep_next = now + (st->rep_count > 6 ? 45.0 : 90.0);
    }
    return r;
}

/* ---- Window --------------------------------------------------------------------- */

static void paint_window(sstate *st, HDC dc)
{
    if (!ui_canvas_init(&win_cv, st->w, st->h)) return;
    relayout(st);
    if (focus_index(st) < 0) fix_focus(st);
    layout(st, win_cv.g);
    GdipFlush(win_cv.g, 1);
    GdiFlush();
    BitBlt(dc, 0, 0, st->w, st->h, win_cv.dc, 0, 0, SRCCOPY);
}

static void update_hover(sstate *st, int x, int y)
{
    int i = hit(st, x, y);
    skey k;
    if (i >= 0) {
        k = item_key(&st->items[i]);
        if (st->has_hover && key_eq(st->hover, k.kind, k.id, k.a, k.b)) return;
        st->hover = k;
        st->has_hover = 1;
    } else {
        if (!st->has_hover) return;
        st->has_hover = 0;
    }
    invalidate(st);
}

static void drag_to(sstate *st, int x)
{
    int i = find_key(st, st->drag_key);
    const sitem *it;
    const slider_def *d;
    float f, v;
    if (i < 0) return;
    it = &st->items[i];
    d = slider_find(it->id);
    if (!d || it->aw <= 0) return;
    f = ((float)x - it->ax) / it->aw;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    v = snap_value(d, d->lo + f * (d->hi - d->lo));
    if (v != slider_get(st, it->id)) {
        slider_set(st, it->id, v);
        changed(st);
    }
}

static void apply_dark_frame(HWND h)
{
    BOOL dark = TRUE;
    int backdrop = 2;   /* DWMSBT_MAINWINDOW: Mica on Windows 11; ignored elsewhere */
    DwmSetWindowAttribute(h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    DwmSetWindowAttribute(h, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &backdrop, sizeof backdrop);
}

static LRESULT CALLBACK set_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    sstate *st = &S;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint_window(st, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        st->w = LOWORD(lp);
        st->h = HIWORD(lp);
        relayout(st);
        clamp_scroll(st);
        st->scroll = minf(st->scroll, st->max_scroll);
        invalidate(st);
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        st->s = (float)HIWORD(wp) / 96.0f;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        invalidate(st);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mi = (MINMAXINFO *)lp;
        RECT r = { 0, 0, 0, 0 };
        UINT dpi = GetDpiForWindow(h);
        if (!dpi) dpi = 96;
        r.right = (LONG)(MIN_W * (float)dpi / 96.0f);
        r.bottom = (LONG)(MIN_H * (float)dpi / 96.0f);
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        mi->ptMinTrackSize.x = r.right - r.left;
        mi->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            int i = hit(st, st->mx, st->my);
            SetCursor(LoadCursorW(NULL, (LPCWSTR)(i >= 0 && st->items[i].kind == IK_TEXT ? IDC_IBEAM : IDC_ARROW)));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (!st->tracking) {
            TRACKMOUSEEVENT t;
            t.cbSize = sizeof t;
            t.dwFlags = TME_LEAVE;
            t.hwndTrack = h;
            t.dwHoverTime = 0;
            st->tracking = TrackMouseEvent(&t) ? 1 : 0;
        }
        if (x != st->mx || y != st->my) {
            st->mx = x;
            st->my = y;
            if (st->visible_focus) { st->visible_focus = 0; invalidate(st); }
            if (st->drag && (wp & MK_LBUTTON)) drag_to(st, x);
            update_hover(st, x, y);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        st->tracking = 0;
        if (st->has_hover) { st->has_hover = 0; invalidate(st); }
        return 0;
    case WM_LBUTTONDOWN: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp), i;
        SetFocus(h);
        st->mx = x;
        st->my = y;
        st->visible_focus = 0;
        i = hit(st, x, y);
        if (i < 0 && st->modal) {
            float mx, my, mw, mh;
            modal_rect(st, &mx, &my, &mw, &mh);
            if ((float)x < mx || (float)x > mx + mw || (float)y < my || (float)y > my + mh) close_modal(st);
            return 0;
        }
        if (i >= 0) {
            SetCapture(h);
            activate(st, i, 0, x);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        st->drag = 0;
        if (GetCapture() == h) ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL: {
        float d = -(float)GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * 110.0f * st->s;
        POINT pt;
        pt.x = (short)LOWORD(lp);
        pt.y = (short)HIWORD(lp);
        ScreenToClient(h, &pt);
        if (st->modal) st->mscroll_to += d;
        else if ((float)pt.x >= SIDE_W * st->s) st->scroll_to += d;
        clamp_scroll(st);
        start_anim(st);
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (m == WM_SYSKEYDOWN && wp == VK_F4) break;   /* Alt+F4 closes as usual */
        if (m == WM_SYSKEYDOWN && st->modal != MD_KEYS) break;
        on_key(st, (UINT)wp);
        return 0;
    case WM_SYSCHAR:
        if (st->modal == MD_KEYS) return 0;   /* no beep for Alt chords */
        break;
    case WM_CHAR:
        if (st->modal != MD_KEYS) edit_char(st, (wchar_t)wp);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_SAVE) {
            flush_save(st);
        } else if (wp == TIMER_ANIM) {
            float d1 = st->scroll_to - st->scroll, d2 = st->mscroll_to - st->mscroll;
            st->scroll += d1 * 0.32f;
            st->mscroll += d2 * 0.32f;
            if (fabsf(d1) < 0.75f) st->scroll = st->scroll_to;
            if (fabsf(d2) < 0.75f) st->mscroll = st->mscroll_to;
            if (st->scroll == st->scroll_to && st->mscroll == st->mscroll_to) KillTimer(h, TIMER_ANIM);
            invalidate(st);
            /* the pointer did not move, but what is under it did */
            if (!st->visible_focus) update_hover(st, st->mx, st->my);
        }
        return 0;
    case WM_SET_DEFER:
        run_deferred(st, (int)wp);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { refresh_about(st); invalidate(st); }
        break;
    case WM_CLOSE:
        settings_close();
        return 0;
    case WM_DESTROY:
        KillTimer(h, TIMER_SAVE);
        KillTimer(h, TIMER_ANIM);
        st->hwnd = NULL;
        ui_canvas_free(&win_cv);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* ---- Public API ------------------------------------------------------------------ */

void settings_set_host(const settings_host *h)
{
    if (h) H = *h;
    else memset(&H, 0, sizeof H);
}

int settings_is_open(void) { return S.hwnd != NULL; }

int settings_is_foreground(void)
{
    return S.hwnd && GetForegroundWindow() == S.hwnd && !IsIconic(S.hwnd);
}

void settings_open(const config *cur, int page)
{
    HMONITOR mon;
    RECT wa, r;
    POINT pt;
    UINT dpi;
    int w, h;
    float s;
    if (S.hwnd) {
        if (page >= 0 && page < SETTINGS_PAGE_COUNT && page != S.page && !S.modal) {
            S.page = page;
            S.scroll = S.scroll_to = 0;
            S.focus = mkkey(IK_PAGE, 0, page, 0);
            S.has_focus = 1;
            invalidate(&S);
        }
        if (IsIconic(S.hwnd)) ShowWindow(S.hwnd, SW_RESTORE);
        SetForegroundWindow(S.hwnd);
        return;
    }
    if (!registered || !cur) return;
    {
        int keep = S.page;
        memset(&S, 0, sizeof S);
        S.page = page >= 0 && page < SETTINGS_PAGE_COUNT ? page : keep;
    }
    memcpy(&S.cfg, cur, sizeof S.cfg);
    S.focus = mkkey(IK_PAGE, 0, S.page, 0);
    S.has_focus = 1;
    S.visible_focus = 1;
    S.rep_dir = -1;
    set_status(&S, L"Changes apply at once", 0);
    refresh_about(&S);

    GetCursorPos(&pt);
    mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    ui_work_area(mon, &wa);
    s = ui_monitor_scale(mon);
    dpi = (UINT)lroundf(s * 96.0f);
    S.s = s;
    r.left = 0; r.top = 0;
    r.right = (LONG)(BASE_W * s);
    r.bottom = (LONG)(BASE_H * s);
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    w = r.right - r.left;
    h = r.bottom - r.top;
    if (w > (wa.right - wa.left) - 40) w = (wa.right - wa.left) - 40;
    if (h > (wa.bottom - wa.top) - 40) h = (wa.bottom - wa.top) - 40;
    S.hwnd = CreateWindowExW(0, SET_CLASS, APP_NAME_W L" settings", WS_OVERLAPPEDWINDOW,
                             wa.left + ((wa.right - wa.left) - w) / 2, wa.top + ((wa.bottom - wa.top) - h) / 2,
                             w, h, NULL, NULL, ui_inst, NULL);
    if (!S.hwnd) return;
    apply_dark_frame(S.hwnd);
    {
        UINT wd = GetDpiForWindow(S.hwnd);
        RECT cr;
        if (wd) S.s = (float)wd / 96.0f;
        GetClientRect(S.hwnd, &cr);
        S.w = cr.right;
        S.h = cr.bottom;
    }
    {
        HICON big = (HICON)LoadImageW(ui_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                      GetSystemMetrics(SM_CYICON), 0);
        HICON sm = (HICON)LoadImageW(ui_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        if (big) SendMessageW(S.hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
        if (sm) SendMessageW(S.hwnd, WM_SETICON, ICON_SMALL, (LPARAM)sm);
    }
    ShowWindow(S.hwnd, SW_SHOW);
    SetForegroundWindow(S.hwnd);
    UpdateWindow(S.hwnd);
}

void settings_close(void)
{
    HWND h = S.hwnd;
    if (!h) return;
    flush_save(&S);
    S.modal = MD_NONE;
    DestroyWindow(h);   /* WM_DESTROY clears S.hwnd */
    S.hwnd = NULL;
}

void settings_reload(const config *c)
{
    if (!S.hwnd || !c || S.dirty) return;
    memcpy(&S.cfg, c, sizeof S.cfg);
    if (S.prof >= S.cfg.profile_count) S.prof = 0;
    S.edit_on = 0;
    if (S.modal) S.modal = MD_NONE;
    set_status(&S, L"Loaded the changed settings file", 0);
    invalidate(&S);
}

int ui_settings_init(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = set_proc;
    wc.hInstance = ui_inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(ui_inst, MAKEINTRESOURCEW(IDI_APP));
    wc.lpszClassName = SET_CLASS;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;
    registered = 1;
    return 1;
}

void ui_settings_shutdown(void)
{
    settings_close();
    ui_canvas_free(&win_cv);
}

/* ---- Debug render ------------------------------------------------------------------ */

void settings_debug_size(const ui_debug_settings *d, float s, int *w, int *h)
{
    *w = (int)ceilf((d && d->w > 0 ? (float)d->w : BASE_W) * s);
    *h = (int)ceilf((d && d->h > 0 ? (float)d->h : BASE_H) * s);
}

void settings_debug_paint(ui_canvas *c, const ui_debug_settings *d, float s)
{
    sstate *st = &D;
    int n = 0, i, want;
    memset(st, 0, sizeof *st);
    st->debug = 1;
    if (d->cfg) memcpy(&st->cfg, d->cfg, sizeof st->cfg);
    else config_defaults(&st->cfg);
    st->s = s;
    st->w = c->w;
    st->h = c->h;
    st->page = d->page >= 0 && d->page < SETTINGS_PAGE_COUNT ? d->page : 0;
    st->prof = d->profile >= 0 && d->profile < st->cfg.profile_count ? d->profile : 0;
    st->visible_focus = 1;
    st->autostart = 1;
    st->installed = 1;
    wcopy(st->inst_ver, 32, L"0.9.0");
    st->rep_dir = -1;
    set_status(st, L"Saved", 1);
    st->focus = mkkey(IK_PAGE, 0, st->page, 0);
    st->has_focus = 1;

    switch (d->modal) {
    case UI_DSET_PICKER:
        open_picker(st, T_TAP, PAD_WEST, 0, 0);
        if (d->group >= 0 && d->group < CAT_COUNT) {
            st->m_group = d->group;
            relayout(st);
        }
        break;
    case UI_DSET_KEYS:
        open_picker(st, T_TAP, PAD_WEST, 0, 0);
        st->m_mods = M_CTRL | M_SHIFT;
        st->m_key = KEY_T;
        st->modal = MD_KEYS;
        break;
    case UI_DSET_APPS:
        open_apps(st, P_NEW_PROFILE);
        break;
    case UI_DSET_BUTTON:
        open_modal(st, MD_BUTTON);
        st->m_button = PAD_LB;
        break;
    case UI_DSET_CONFIRM:
        open_confirm(st, C_RESET_ALL);
        break;
    default:
        break;
    }
    relayout(st);
    want = d->focus;
    if (want >= 0) {
        for (i = 0; i < st->nitems; i++) {
            if (!navigable(st, &st->items[i])) continue;
            if (n++ == want) {
                set_focus(st, i);
                break;
            }
        }
    }
    relayout(st);
    st->scroll = st->scroll_to;
    st->mscroll = st->mscroll_to;
    layout(st, c->g);
    GdipFlush(c->g, 1);
}
