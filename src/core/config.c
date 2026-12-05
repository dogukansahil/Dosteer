/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "utf8.h"

/* ---- default text (also the documentation of the file format) ---- */

/* In parts: C99 compilers need only support string literals up to 4095
 * bytes. */
static const char *const g_default_parts[] = {
    "; Dosteer settings. Lines starting with ; or # are comments.\n"
    "; Buttons: south east west north lb rb lt rt back start lstick rstick up down left right\n"
    "\n",
    "[general]\n"
    "enabled = yes                ; start enabled\n"
    "rumble = yes                 ; short vibration on pause / resume and similar\n"
    "pause_in_fullscreen = yes    ; full-screen games; not the apps below\n"
    "fullscreen_apps = chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe vlc.exe mpv.exe mpc-hc64.exe mpc-be64.exe potplayermini64.exe wmplayer.exe microsoft.media.player.exe\n"
    "pause_apps =                 ; e.g. game.exe other.exe\n"
    "toggle_hold_ms = 1000\n"
    "\n",
    "[mouse]\n"
    "speed = 1600                 ; pixels per second at full stick\n"
    "accel_time = 0.6             ; seconds at full stick before full boost (0 = off)\n"
    "accel_boost = 1.8\n"
    "precision = 0.25             ; speed factor with the precision trigger fully pulled\n"
    "scroll_speed = 14            ; wheel notches per second at full stick\n"
    "smooth_scroll = yes\n"
    "scroll_invert = no\n"
    "magnet = 1.0                 ; help aiming at buttons and links: 0 = off, 1 = normal, 2 = strong\n"
    "\n",
    "[sticks]\n"
    "left_deadzone = 0.15\n"
    "left_outer = 0.95\n"
    "left_curve = 2.0\n"
    "right_deadzone = 0.15\n"
    "right_outer = 0.95\n"
    "right_curve = 1.6\n"
    "\n",
    "[timing]\n"
    "hold_ms = 450\n"
    "repeat_delay_ms = 400\n"
    "repeat_ms = 55\n"
    "\n",
    "[keyboard]\n"
    "layout = auto                ; auto, en or tr\n"
    "learn_words = yes\n"
    "\n",
    "[radial]\n"
    "; slot = Label | action      (slot 1 is up, then clockwise)\n"
    "1 = Copy | keys ctrl+c\n"
    "2 = Paste | keys ctrl+v\n"
    "3 = Undo | keys ctrl+z\n"
    "4 = Redo | keys ctrl+y\n"
    "5 = Close window | keys alt+f4\n"
    "6 = Screenshot | keys super+shift+s\n"
    "7 = Task view | keys super+tab\n"
    "8 = Show desktop | keys super+d\n"
    "\n",
    "; Actions: none, mouse left|right|middle|x1|x2, keys a+b+c (modifiers first),\n"
    "; keyboard, radial, switcher, precision, toggle, voice, guide, nav up|down|left|right,\n"
    "; window prev|next|maximize|minimize|up|right|down|left\n"
    "; button = tap action, button.hold = hold action,\n"
    "; modifier+button = [Label |] layer action\n"
    "[profile default]\n"
    "left_stick = mouse           ; mouse, scroll or none\n"
    "right_stick = scroll\n"
    "lb = mouse left             ; left shoulder = left mouse button (hold to drag)\n"
    "rb = mouse right            ; right shoulder = right mouse button\n"
    "lt = keys ctrl+shift+tab    ; left trigger = previous tab\n"
    "rt = keys ctrl+tab          ; right trigger = next tab\n"
    "south = mouse left\n"
    "east = keys escape\n"
    "west = radial               ; command menu: copy, paste, undo...\n"
    "north = keyboard\n"
    "back = switcher\n"
    "start = keys super\n"
    "start.hold = toggle\n"
    "lstick = mouse middle\n"
    "rstick = voice\n"
    "up = keys up                ; d-pad = arrow keys: lists, menus, files, video seek\n"
    "down = keys down\n"
    "left = keys left\n"
    "right = keys right\n"
    "; Layers: hold the first button, press the second. lt = media, rt = tabs and pages,\n"
    "; back = windows. Optional label before | is shown on screen while the layer is held.\n"
    "lt+up = Volume up | keys volume_up\n"
    "lt+down = Volume down | keys volume_down\n"
    "lt+left = Previous track | keys media_prev\n"
    "lt+right = Next track | keys media_next\n"
    "lt+south = Play / pause | keys media_play_pause\n"
    "lt+north = Mute | keys volume_mute\n"
    "rt+up = Page up | keys page_up\n"
    "rt+down = Page down | keys page_down\n"
    "rt+left = Back | keys alt+left\n"
    "rt+right = Forward | keys alt+right\n"
    "rt+south = New tab | keys ctrl+t\n"
    "rt+east = Close tab | keys ctrl+w\n"
    "rt+west = Reopen tab | keys ctrl+shift+t\n"
    "rt+north = Reload | keys f5\n"
    "; lb + d-pad sizes the window: up full, down normal, left / right half,\n"
    "; two directions together a quarter (lb + down + left: bottom left).\n"
    "; lb alone still clicks; moving the pointer with lb held drags.\n"
    "lb+up = Full size | window up\n"
    "lb+down = Normal size | window down\n"
    "lb+left = Left half | window left\n"
    "lb+right = Right half | window right\n"
    "back+lb = Previous window | window prev\n"
    "back+rb = Next window | window next\n"
    "back+south = Full screen | keys f11\n"
    "back+east = Close window | keys alt+f4\n"
    "back+west = Show desktop | keys super+d\n"
    "back+north = Task view | keys super+tab\n"
    "back+lt = To left monitor | keys super+shift+left\n"
    "back+rt = To right monitor | keys super+shift+right\n"
    "back+start = Show controls | guide\n"
    "\n",
    "; Other profiles start as a copy of the default one; list only the differences.\n"
    "[profile browser]\n"
    "match = chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe\n"
    "east = keys alt+left\n"
    "north.hold = keys ctrl+l\n"
    "lt+west = Video full screen | keys f\n"
};

size_t config_default_text(char *buf, size_t cap)
{
    size_t i, n = 0, at = 0;
    const size_t parts = sizeof g_default_parts / sizeof g_default_parts[0];
    for (i = 0; i < parts; i++) n += strlen(g_default_parts[i]);
    if (!buf || cap <= n) return n;
    for (i = 0; i < parts; i++) {
        size_t len = strlen(g_default_parts[i]);
        memcpy(buf + at, g_default_parts[i], len);
        at += len;
    }
    buf[at] = 0;
    return n;
}

/* ---- small parsing helpers ---- */

static int is_ws(char c) { return c == ' ' || c == '\t'; }

/* Trims in place; returns the start. */
static char *trim(char *s)
{
    size_t n;
    while (is_ws(*s)) s++;
    n = strlen(s);
    while (n > 0 && (is_ws(s[n - 1]) || s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = '\0';
    return s;
}

/* Cuts an inline comment: ';' at the start or after whitespace. */
static void cut_comment(char *s)
{
    size_t i;
    for (i = 0; s[i]; i++) {
        if (s[i] == ';' && (i == 0 || is_ws(s[i - 1]))) { s[i] = '\0'; return; }
    }
}

static void lower_inplace(char *s)
{
    for (; *s; s++) *s = (char)cu_lower((unsigned char)*s);
}

static int parse_bool(const char *s, int *out)
{
    if (cu_ieq(s, "yes") || cu_ieq(s, "true") || cu_ieq(s, "1") || cu_ieq(s, "on")) { *out = 1; return 1; }
    if (cu_ieq(s, "no") || cu_ieq(s, "false") || cu_ieq(s, "0") || cu_ieq(s, "off")) { *out = 0; return 1; }
    return 0;
}

static int parse_float(const char *s, float *out)
{
    double v = 0.0, scale = 0.1;
    int neg = 0, digits = 0, exp = 0, eneg = 0;
    if (*s == '+' || *s == '-') { neg = *s == '-'; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10.0 + (*s - '0'); s++; digits++; }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') { v += (*s - '0') * scale; scale *= 0.1; s++; digits++; }
    }
    if (!digits) return 0;
    if (*s == 'e' || *s == 'E') {
        s++;
        if (*s == '+' || *s == '-') { eneg = *s == '-'; s++; }
        if (!(*s >= '0' && *s <= '9')) return 0;
        while (*s >= '0' && *s <= '9') { if (exp < 100) exp = exp * 10 + (*s - '0'); s++; }
        while (exp-- > 0) v = eneg ? v / 10.0 : v * 10.0;
    }
    if (*s) return 0;
    *out = (float)(neg ? -v : v);
    return 1;
}

static int parse_int(const char *s, int *out)
{
    float f;
    if (!parse_float(s, &f)) return 0;
    if (f > 1.0e9f) f = 1.0e9f;
    if (f < -1.0e9f) f = -1.0e9f;
    *out = (int)f;
    return 1;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Copies a whitespace/comma separated list of exe names, lowercased, joined
 * by single spaces. */
static void normalize_list(char *dst, size_t cap, const char *src)
{
    size_t n = 0;
    memset(dst, 0, cap);
    while (*src) {
        char tok[64];
        size_t t = 0;
        while (*src && (is_ws(*src) || *src == ',')) src++;
        while (*src && !is_ws(*src) && *src != ',') {
            if (t + 1 < sizeof tok) tok[t++] = (char)cu_lower((unsigned char)*src);
            src++;
        }
        tok[t] = '\0';
        if (!t) continue;
        if (n + t + (n ? 1u : 0u) + 1u > cap) break;
        if (n) dst[n++] = ' ';
        memcpy(dst + n, tok, t);
        n += t;
    }
}

/* ---- problem reporting ---- */

typedef struct {
    char *msg;
    size_t cap, len;
    int count, shown;
} problems;

static void put_int(char *dst, size_t *n, size_t cap, int v)
{
    char tmp[12];
    int k = 0;
    if (v < 0) v = 0;
    do { tmp[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (k > 0 && *n + 1 < cap) dst[(*n)++] = tmp[--k];
}

static void put_str(char *dst, size_t *n, size_t cap, const char *s)
{
    while (*s && *n + 1 < cap) dst[(*n)++] = *s++;
}

static void problem(problems *pr, int line, const char *what, const char *arg)
{
    char tmp[256];
    size_t n = 0;
    pr->count++;
    if (!pr->msg || pr->cap == 0 || pr->shown >= 20) return;
    put_str(tmp, &n, sizeof tmp, "line ");
    put_int(tmp, &n, sizeof tmp, line);
    put_str(tmp, &n, sizeof tmp, ": ");
    put_str(tmp, &n, sizeof tmp, what);
    if (arg) {
        put_str(tmp, &n, sizeof tmp, " '");
        put_str(tmp, &n, sizeof tmp, arg);
        put_str(tmp, &n, sizeof tmp, "'");
    }
    tmp[n++] = '\n';
    tmp[n] = '\0';
    if (pr->len + n + 1 > pr->cap) return;
    memcpy(pr->msg + pr->len, tmp, n + 1);
    pr->len += n;
    pr->shown++;
}

/* ---- profile keys ---- */

/* Returns NULL on success, else a short problem description (arg = *bad). */
static const char *profile_set(profile *p, int is_default, const char *key, const char *val,
                               const char **bad)
{
    char buf[96], vbuf[1024], *bar;
    char *dot, *plus;
    const char *label = NULL;
    int hold = 0, btn, mod = -1;
    action a;
    *bad = key;

    if (!strcmp(key, "left_stick") || !strcmp(key, "right_stick")) {
        int role;
        if (cu_ieq(val, "mouse")) role = STICK_MOUSE;
        else if (cu_ieq(val, "scroll")) role = STICK_SCROLL;
        else if (cu_ieq(val, "none")) role = STICK_NONE;
        else { *bad = val; return "bad stick role"; }
        if (key[0] == 'l') p->left_stick = (unsigned char)role; else p->right_stick = (unsigned char)role;
        return NULL;
    }
    if (!strcmp(key, "match")) {
        if (is_default) return "the default profile has no match list";
        normalize_list(p->match, sizeof p->match, val);
        return NULL;
    }
    if (strlen(key) >= sizeof buf) return "unknown key";
    strcpy(buf, key);
    dot = strchr(buf, '.');
    if (dot) {
        if (!cu_ieq(dot + 1, "hold")) { *bad = dot + 1; return "unknown suffix"; }
        *dot = '\0';
        hold = 1;
    }
    plus = strchr(buf, '+');
    if (plus) {
        *plus = '\0';
        mod = pad_button_from_name(buf);
        if (mod < 0) { *bad = buf; return "unknown button"; }
        if (hold) return "layer bindings have no .hold form";
        btn = pad_button_from_name(plus + 1);
        if (btn < 0) { *bad = plus + 1; return "unknown button"; }
        if (btn == mod) return "a button cannot be its own layer";
    } else {
        btn = pad_button_from_name(buf);
        if (btn < 0) { *bad = buf; return "unknown button"; }
    }
    bar = strchr(val, '|');
    if (bar) {
        if (mod < 0) return "labels are only for layer bindings";
        if (strlen(val) >= sizeof vbuf) { *bad = val; return "bad action"; }
        strcpy(vbuf, val);
        vbuf[bar - val] = '\0';
        label = trim(vbuf);
        val = trim(vbuf + (bar - val) + 1);
    }
    if (action_parse(&a, val) != 0) { *bad = val; return "bad action"; }
    if (mod >= 0) {
        char *dst = p->layer_label[mod][btn];
        size_t n = label ? strlen(label) : 0;
        if (n >= LAYER_LABEL_MAX) {   /* cut on a UTF-8 boundary */
            n = LAYER_LABEL_MAX - 1;
            while (n > 0 && ((unsigned char)label[n] & 0xC0u) == 0x80u) n--;
        }
        memset(dst, 0, LAYER_LABEL_MAX);
        if (n) memcpy(dst, label, n);
    }
    if (mod >= 0) p->layer[mod][btn] = a;
    else if (hold) p->base[btn].hold = a;
    else p->base[btn].tap = a;
    return NULL;
}

/* ---- other sections: 0 ok, 1 unknown key, 2 bad value ---- */

#define BOOL_KEY(n, f) if (!strcmp(key, n)) { int b_; if (!parse_bool(val, &b_)) return 2; f = b_; return 0; }
#define FLOAT_KEY(n, f, lo, hi) if (!strcmp(key, n)) { float v_; if (!parse_float(val, &v_)) return 2; f = clampf(v_, lo, hi); return 0; }
#define INT_KEY(n, f, lo, hi) if (!strcmp(key, n)) { int v_; if (!parse_int(val, &v_)) return 2; f = v_ < lo ? lo : (v_ > hi ? hi : v_); return 0; }

static int set_general(config *c, const char *key, const char *val)
{
    BOOL_KEY("enabled", c->start_enabled)
    BOOL_KEY("rumble", c->rumble)
    BOOL_KEY("pause_in_fullscreen", c->pause_fullscreen)
    INT_KEY("toggle_hold_ms", c->timing.toggle_ms, 100, 60000)
    if (!strcmp(key, "fullscreen_apps")) {
        normalize_list(c->fullscreen_apps, sizeof c->fullscreen_apps, val);
        return 0;
    }
    if (!strcmp(key, "pause_apps")) {
        normalize_list(c->pause_apps, sizeof c->pause_apps, val);
        return 0;
    }
    return 1;
}

static int set_mouse(config *c, const char *key, const char *val)
{
    FLOAT_KEY("speed", c->mouse.speed, 10.0f, 100000.0f)
    FLOAT_KEY("accel_time", c->mouse.accel_time, 0.0f, 60.0f)
    FLOAT_KEY("accel_boost", c->mouse.accel_boost, 1.0f, 20.0f)
    FLOAT_KEY("precision", c->mouse.precision, 0.01f, 1.0f)
    FLOAT_KEY("scroll_speed", c->mouse.scroll_speed, 0.1f, 1000.0f)
    BOOL_KEY("smooth_scroll", c->mouse.smooth_scroll)
    BOOL_KEY("scroll_invert", c->mouse.scroll_invert)
    FLOAT_KEY("magnet", c->mouse.magnet, 0.0f, 2.0f)
    return 1;
}

static int set_sticks(config *c, const char *key, const char *val)
{
    FLOAT_KEY("left_deadzone", c->left.deadzone, 0.0f, 0.9f)
    FLOAT_KEY("left_outer", c->left.outer, 0.1f, 1.0f)
    FLOAT_KEY("left_curve", c->left.curve, 1.0f, 8.0f)
    FLOAT_KEY("right_deadzone", c->right.deadzone, 0.0f, 0.9f)
    FLOAT_KEY("right_outer", c->right.outer, 0.1f, 1.0f)
    FLOAT_KEY("right_curve", c->right.curve, 1.0f, 8.0f)
    return 1;
}

static int set_timing(config *c, const char *key, const char *val)
{
    INT_KEY("hold_ms", c->timing.hold_ms, 1, 60000)
    INT_KEY("repeat_delay_ms", c->timing.repeat_delay_ms, 1, 60000)
    INT_KEY("repeat_ms", c->timing.repeat_ms, 1, 60000)
    return 1;
}

static int set_keyboard(config *c, const char *key, const char *val)
{
    BOOL_KEY("learn_words", c->learn_words)
    if (!strcmp(key, "layout")) {
        if (!cu_ieq(val, "auto") && !cu_ieq(val, "en") && !cu_ieq(val, "tr")) return 2;
        memset(c->keyboard_lang, 0, sizeof c->keyboard_lang);
        strcpy(c->keyboard_lang, val);
        lower_inplace(c->keyboard_lang);
        return 0;
    }
    return 1;
}

/* "Label | action" for slot N. Returns NULL on success or a description. */
static const char *set_radial(config *c, const char *key, char *val, const char **bad)
{
    int slot, i;
    char *bar, *label, *act;
    size_t n;
    radial_item *it;
    if (!parse_int(key, &slot) || slot < 1 || slot > RADIAL_MAX) { *bad = key; return "bad radial slot"; }
    bar = strrchr(val, '|');
    if (!bar) { *bad = val; return "expected 'label | action' in"; }
    *bar = '\0';
    label = trim(val);
    act = trim(bar + 1);
    it = &c->radial[slot - 1];
    {
        action a;
        if (action_parse(&a, act) != 0) { *bad = act; return "bad action"; }
        memset(it, 0, sizeof *it);
        n = strlen(label);
        if (n >= RADIAL_LABEL_MAX) {
            n = RADIAL_LABEL_MAX - 1;
            while (n > 0 && ((unsigned char)label[n] & 0xC0u) == 0x80u) n--;
        }
        memcpy(it->label, label, n);
        it->act = a;
    }
    for (i = 0; i < RADIAL_MAX; i++)
        if (c->radial[i].act.type != ACT_NONE || c->radial[i].label[0]) c->radial_count = RADIAL_MAX;
    return NULL;
}

/* ---- defaults ---- */

static void apply_defaults(profile *p, const char *const *lines)
{
    char key[64], val[96];
    const char *bad;
    for (; *lines; lines++) {
        const char *eq = strchr(*lines, '=');
        size_t kn = (size_t)(eq - *lines);
        memcpy(key, *lines, kn);
        key[kn] = '\0';
        strcpy(val, eq + 1);
        profile_set(p, 0, trim(key), trim(val), &bad);
    }
}

void config_defaults(config *c)
{
    static const char *const def_lines[] = {
        "left_stick=mouse", "right_stick=scroll",
        "lb=mouse left", "rb=mouse right", "lt=keys ctrl+shift+tab", "rt=keys ctrl+tab",
        "south=mouse left", "east=keys escape", "west=radial", "north=keyboard",
        "back=switcher", "start=keys super", "start.hold=toggle",
        "lstick=mouse middle", "rstick=voice",
        "up=keys up", "down=keys down", "left=keys left", "right=keys right",
        "lt+up=Volume up | keys volume_up",
        "lt+down=Volume down | keys volume_down",
        "lt+left=Previous track | keys media_prev",
        "lt+right=Next track | keys media_next",
        "lt+south=Play / pause | keys media_play_pause",
        "lt+north=Mute | keys volume_mute",
        "rt+up=Page up | keys page_up",
        "rt+down=Page down | keys page_down",
        "rt+left=Back | keys alt+left",
        "rt+right=Forward | keys alt+right",
        "rt+south=New tab | keys ctrl+t",
        "rt+east=Close tab | keys ctrl+w",
        "rt+west=Reopen tab | keys ctrl+shift+t",
        "rt+north=Reload | keys f5",
        "lb+up=Full size | window up",
        "lb+down=Normal size | window down",
        "lb+left=Left half | window left",
        "lb+right=Right half | window right",
        "back+lb=Previous window | window prev",
        "back+rb=Next window | window next",
        "back+south=Full screen | keys f11",
        "back+east=Close window | keys alt+f4",
        "back+west=Show desktop | keys super+d",
        "back+north=Task view | keys super+tab",
        "back+lt=To left monitor | keys super+shift+left",
        "back+rt=To right monitor | keys super+shift+right",
        "back+start=Show controls | guide",
        NULL
    };
    static const char *const browser_lines[] = {
        "east=keys alt+left", "north.hold=keys ctrl+l",
        "lt+west=Video full screen | keys f",
        NULL
    };
    static const char *const radial_defs[RADIAL_MAX][2] = {
        { "Copy", "keys ctrl+c" }, { "Paste", "keys ctrl+v" }, { "Undo", "keys ctrl+z" },
        { "Redo", "keys ctrl+y" }, { "Close window", "keys alt+f4" },
        { "Screenshot", "keys super+shift+s" }, { "Task view", "keys super+tab" },
        { "Show desktop", "keys super+d" }
    };
    int i;
    profile *d, *b;

    memset(c, 0, sizeof *c);
    c->start_enabled = 1;
    c->rumble = 1;
    c->pause_fullscreen = 1;
    normalize_list(c->fullscreen_apps, sizeof c->fullscreen_apps,
                   "chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe vlc.exe mpv.exe mpc-hc64.exe mpc-be64.exe potplayermini64.exe wmplayer.exe microsoft.media.player.exe");
    strcpy(c->keyboard_lang, "auto");
    c->learn_words = 1;

    c->mouse.speed = 1600.0f;
    c->mouse.accel_time = 0.6f;
    c->mouse.accel_boost = 1.8f;
    c->mouse.precision = 0.25f;
    c->mouse.scroll_speed = 14.0f;
    c->mouse.smooth_scroll = 1;
    c->mouse.scroll_invert = 0;
    c->mouse.magnet = 1.0f;

    c->left.deadzone = 0.15f;  c->left.outer = 0.95f;  c->left.curve = 2.0f;
    c->right.deadzone = 0.15f; c->right.outer = 0.95f; c->right.curve = 1.6f;

    c->timing.hold_ms = 450;
    c->timing.toggle_ms = 1000;
    c->timing.repeat_delay_ms = 400;
    c->timing.repeat_ms = 55;

    for (i = 0; i < RADIAL_MAX; i++) {
        strcpy(c->radial[i].label, radial_defs[i][0]);
        action_parse(&c->radial[i].act, radial_defs[i][1]);
    }
    c->radial_count = RADIAL_MAX;

    d = &c->profiles[0];
    strcpy(d->name, "default");
    apply_defaults(d, def_lines);
    {
        const char *bad;
        profile_set(d, 1, "left_stick", "mouse", &bad);
        profile_set(d, 1, "right_stick", "scroll", &bad);
    }

    b = &c->profiles[1];
    memcpy(b, d, sizeof *b);
    memset(b->name, 0, sizeof b->name);
    strcpy(b->name, "browser");
    normalize_list(b->match, sizeof b->match,
                   "chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe");
    apply_defaults(b, browser_lines);
    c->profile_count = 2;
}

/* ---- INI parser ---- */

enum { SEC_NONE, SEC_GENERAL, SEC_MOUSE, SEC_STICKS, SEC_TIMING, SEC_KEYBOARD,
       SEC_RADIAL, SEC_DEFAULT, SEC_APP, SEC_IGNORE };

static int find_app_profile(const config *c, const char *name)
{
    int i;
    for (i = 1; i < c->profile_count; i++)
        if (cu_ieq(c->profiles[i].name, name)) return i;
    return -1;
}

static int is_profile_header(const char *name)
{
    static const char kw[] = "profile";
    size_t i;
    for (i = 0; i < 7; i++)
        if (cu_lower((unsigned char)name[i]) != kw[i]) return 0;
    return name[7] == '\0' || is_ws(name[7]);
}

static void parse_pass(config *c, const char *text, size_t len, int pass, problems *pr)
{
    size_t pos = 0;
    int line_no = 0, section = SEC_NONE, cur_prof = -1;

    while (pos < len) {
        char line[1024], *s, *eq, *key, *val;
        size_t n = 0;
        int too_long = 0;
        line_no++;
        while (pos < len && text[pos] != '\n') {
            if (n + 1 < sizeof line) line[n++] = text[pos]; else too_long = 1;
            pos++;
        }
        if (pos < len) pos++;
        line[n] = '\0';
        s = line;
        if (line_no == 1 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB
            && (unsigned char)s[2] == 0xBF) s += 3;
        s = trim(s);
        if (!*s || *s == ';' || *s == '#') continue;
        if (too_long) { if (pass == 0) problem(pr, line_no, "line too long", NULL); continue; }

        if (*s == '[') {
            char *close = strchr(s, ']');
            char *name;
            if (!close) { if (pass == 0) problem(pr, line_no, "bad section header", s); section = SEC_IGNORE; continue; }
            *close = '\0';
            name = trim(s + 1);
            if (cu_ieq(name, "general")) section = SEC_GENERAL;
            else if (cu_ieq(name, "mouse")) section = SEC_MOUSE;
            else if (cu_ieq(name, "sticks")) section = SEC_STICKS;
            else if (cu_ieq(name, "timing")) section = SEC_TIMING;
            else if (cu_ieq(name, "keyboard")) section = SEC_KEYBOARD;
            else if (cu_ieq(name, "radial")) section = SEC_RADIAL;
            else if (is_profile_header(name)) {
                char *pname = trim(name + 7);
                if (!*pname) {
                    if (pass == 0) problem(pr, line_no, "profile section needs a name", NULL);
                    section = SEC_IGNORE;
                } else if (cu_ieq(pname, "default")) {
                    section = SEC_DEFAULT;
                    cur_prof = 0;
                } else {
                    section = SEC_APP;
                    if (pass == 1) {
                        cur_prof = find_app_profile(c, pname);
                        if (cur_prof < 0) {
                            if (c->profile_count >= CONFIG_MAX_PROFILES) {
                                problem(pr, line_no, "too many profiles, ignoring", pname);
                                section = SEC_IGNORE;
                            } else {
                                profile *np = &c->profiles[c->profile_count];
                                size_t pn = strlen(pname);
                                memcpy(np, &c->profiles[0], sizeof *np);
                                memset(np->name, 0, sizeof np->name);
                                memset(np->match, 0, sizeof np->match);
                                if (pn >= PROFILE_NAME_MAX) pn = PROFILE_NAME_MAX - 1;
                                memcpy(np->name, pname, pn);
                                cur_prof = c->profile_count++;
                            }
                        }
                    }
                }
            } else {
                if (pass == 0) problem(pr, line_no, "unknown section", name);
                section = SEC_IGNORE;
            }
            continue;
        }

        if (section == SEC_IGNORE) continue;
        if (pass == 0 && section == SEC_APP) continue;
        if (pass == 1 && section != SEC_APP) continue;

        eq = strchr(s, '=');
        if (!eq) { problem(pr, line_no, "expected 'key = value', got", s); continue; }
        *eq = '\0';
        key = trim(s);
        val = eq + 1;
        while (is_ws(*val)) val++;
        cut_comment(val);
        val = trim(val);
        if (section == SEC_NONE) { problem(pr, line_no, "setting outside any section", key); continue; }
        if (section != SEC_RADIAL) lower_inplace(key);
        if (!*key) { problem(pr, line_no, "missing key", NULL); continue; }

        switch (section) {
        case SEC_DEFAULT:
        case SEC_APP: {
            const char *bad;
            const char *why = profile_set(&c->profiles[cur_prof], section == SEC_DEFAULT, key, val, &bad);
            if (why) problem(pr, line_no, why, bad);
            break;
        }
        case SEC_RADIAL: {
            const char *bad = key;
            const char *why = set_radial(c, key, val, &bad);
            if (why) problem(pr, line_no, why, bad);
            break;
        }
        default: {
            int r;
            if (section == SEC_GENERAL) r = set_general(c, key, val);
            else if (section == SEC_MOUSE) r = set_mouse(c, key, val);
            else if (section == SEC_STICKS) r = set_sticks(c, key, val);
            else if (section == SEC_TIMING) r = set_timing(c, key, val);
            else r = set_keyboard(c, key, val);
            if (r == 1) problem(pr, line_no, "unknown key", key);
            else if (r == 2) problem(pr, line_no, "bad value for", key);
            break;
        }
        }
    }
}

int config_parse(config *c, const char *text, size_t len, char *msg, size_t msgcap)
{
    problems pr;
    config_defaults(c);
    /* App profiles come from the file only; the default profile builds on the defaults. */
    memset(&c->profiles[1], 0, sizeof(profile) * (CONFIG_MAX_PROFILES - 1));
    c->profile_count = 1;

    pr.msg = msg; pr.cap = msgcap; pr.len = 0; pr.count = 0; pr.shown = 0;
    if (msg && msgcap) msg[0] = '\0';
    parse_pass(c, text, len, 0, &pr);
    parse_pass(c, text, len, 1, &pr);
    return pr.count;
}

int config_exe_listed(const char *list, const char *exe_lower)
{
    size_t n;
    if (!list || !exe_lower || !*exe_lower) return 0;
    n = strlen(exe_lower);
    while (*list) {
        const char *e;
        while (*list == ' ') list++;
        e = list;
        while (*e && *e != ' ') e++;
        if ((size_t)(e - list) == n && memcmp(list, exe_lower, n) == 0) return 1;
        list = e;
    }
    return 0;
}

const profile *config_match(const config *c, const char *exe_lower)
{
    int i;
    for (i = 1; i < c->profile_count; i++)
        if (config_exe_listed(c->profiles[i].match, exe_lower)) return &c->profiles[i];
    return &c->profiles[0];
}

/* ---- writer ---- */

typedef struct {
    char *buf;
    size_t cap, len;   /* len counts everything, even what did not fit */
} wr;

static void w_str(wr *w, const char *s)
{
    size_t n = strlen(s);
    if (w->buf && w->len + n < w->cap) memcpy(w->buf + w->len, s, n);
    w->len += n;
}

static void w_int(wr *w, int v)
{
    char t[16];
    snprintf(t, sizeof t, "%d", v);
    w_str(w, t);
}

/* Shortest %g form that parse_float reads back to exactly the same float. */
static void w_float(wr *w, float v)
{
    char t[40];
    int p;
    for (p = 1; p <= 9; p++) {
        float back;
        snprintf(t, sizeof t, "%.*g", p, (double)v);
        if (parse_float(t, &back) && back == v && (!strchr(t, 'e') || p == 9)) break;
    }
    w_str(w, t);
}

static void w_yes(wr *w, int v) { w_str(w, v ? "yes" : "no"); }

static void w_kv_bool(wr *w, const char *k, int v)
{ w_str(w, k); w_str(w, " = "); w_yes(w, v); w_str(w, "\n"); }
static void w_kv_float(wr *w, const char *k, float v)
{ w_str(w, k); w_str(w, " = "); w_float(w, v); w_str(w, "\n"); }
static void w_kv_int(wr *w, const char *k, int v)
{ w_str(w, k); w_str(w, " = "); w_int(w, v); w_str(w, "\n"); }
static void w_kv_str(wr *w, const char *k, const char *v)
{ w_str(w, k); w_str(w, " = "); w_str(w, v); w_str(w, "\n"); }

static int action_same(const action *a, const action *b)
{
    char x[96], y[96];
    action_format(a, x, sizeof x);
    action_format(b, y, sizeof y);
    return strcmp(x, y) == 0;
}

static void w_action(wr *w, const action *a)
{
    char t[96];
    action_format(a, t, sizeof t);
    w_str(w, t);
}

static void w_binding(wr *w, const char *btn, const char *suffix, const action *a)
{
    w_str(w, btn); w_str(w, suffix); w_str(w, " = ");
    w_action(w, a);
    w_str(w, "\n");
}

static const char *stick_name(int role)
{
    return role == STICK_MOUSE ? "mouse" : (role == STICK_SCROLL ? "scroll" : "none");
}

/* Writes profile p. base is what the parser starts from (the default profile
 * for app profiles, the built-in default profile for the default one). */
static void w_profile(wr *w, const profile *p, const profile *base, int is_default)
{
    int b, m;
    if (is_default) {
        w_str(w, "[profile default]\n");
    } else {
        w_str(w, "[profile "); w_str(w, p->name); w_str(w, "]\n");
        w_kv_str(w, "match", p->match);
    }
    if (is_default || p->left_stick != base->left_stick)
        w_kv_str(w, "left_stick", stick_name(p->left_stick));
    if (is_default || p->right_stick != base->right_stick)
        w_kv_str(w, "right_stick", stick_name(p->right_stick));
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        const char *bn = pad_button_name((pad_button)b);
        if (!action_same(&p->base[b].tap, &base->base[b].tap)) w_binding(w, bn, "", &p->base[b].tap);
        if (!action_same(&p->base[b].hold, &base->base[b].hold)) w_binding(w, bn, ".hold", &p->base[b].hold);
    }
    for (m = 0; m < PAD_BUTTON_COUNT; m++) {
        for (b = 0; b < PAD_BUTTON_COUNT; b++) {
            const char *label = p->layer_label[m][b];
            if (m == b) continue;
            if (action_same(&p->layer[m][b], &base->layer[m][b])
                && strncmp(label, base->layer_label[m][b], LAYER_LABEL_MAX) == 0) continue;
            w_str(w, pad_button_name((pad_button)m)); w_str(w, "+");
            w_str(w, pad_button_name((pad_button)b)); w_str(w, " = ");
            if (label[0]) { w_str(w, label); w_str(w, " | "); }
            w_action(w, &p->layer[m][b]);
            w_str(w, "\n");
        }
    }
    w_str(w, "\n");
}

static void gen_config(wr *w, const config *c, const profile *builtin)
{
    int i;
    w_str(w, "; Dosteer settings. This file is written by the settings window.\n"
             "; Edits made by hand are kept only if they are valid; invalid lines are dropped\n"
             "; the next time the settings are saved. Lines starting with ; or # are comments.\n"
             "\n[general]\n");
    w_kv_bool(w, "enabled", c->start_enabled);
    w_kv_bool(w, "rumble", c->rumble);
    w_kv_bool(w, "pause_in_fullscreen", c->pause_fullscreen);
    w_kv_str(w, "fullscreen_apps", c->fullscreen_apps);
    w_kv_str(w, "pause_apps", c->pause_apps);
    w_kv_int(w, "toggle_hold_ms", c->timing.toggle_ms);
    w_str(w, "\n[mouse]\n");
    w_kv_float(w, "speed", c->mouse.speed);
    w_kv_float(w, "accel_time", c->mouse.accel_time);
    w_kv_float(w, "accel_boost", c->mouse.accel_boost);
    w_kv_float(w, "precision", c->mouse.precision);
    w_kv_float(w, "scroll_speed", c->mouse.scroll_speed);
    w_kv_bool(w, "smooth_scroll", c->mouse.smooth_scroll);
    w_kv_bool(w, "scroll_invert", c->mouse.scroll_invert);
    w_kv_float(w, "magnet", c->mouse.magnet);
    w_str(w, "\n[sticks]\n");
    w_kv_float(w, "left_deadzone", c->left.deadzone);
    w_kv_float(w, "left_outer", c->left.outer);
    w_kv_float(w, "left_curve", c->left.curve);
    w_kv_float(w, "right_deadzone", c->right.deadzone);
    w_kv_float(w, "right_outer", c->right.outer);
    w_kv_float(w, "right_curve", c->right.curve);
    w_str(w, "\n[timing]\n");
    w_kv_int(w, "hold_ms", c->timing.hold_ms);
    w_kv_int(w, "repeat_delay_ms", c->timing.repeat_delay_ms);
    w_kv_int(w, "repeat_ms", c->timing.repeat_ms);
    w_str(w, "\n[keyboard]\n");
    w_kv_str(w, "layout", c->keyboard_lang);
    w_kv_bool(w, "learn_words", c->learn_words);
    w_str(w, "\n[radial]\n; slot = Label | action (slot 1 is up, then clockwise)\n");
    for (i = 0; i < RADIAL_MAX; i++) {
        w_int(w, i + 1); w_str(w, " = ");
        w_str(w, c->radial[i].label); w_str(w, " | ");
        w_action(w, &c->radial[i].act);
        w_str(w, "\n");
    }
    w_str(w, "\n; button = tap action, button.hold = hold action,\n"
             "; modifier+button = [Label |] layer action. App profiles list only the\n"
             "; differences from the default profile; \"none\" clears a binding.\n");
    w_profile(w, &c->profiles[0], builtin, 1);
    for (i = 1; i < c->profile_count && i < CONFIG_MAX_PROFILES; i++)
        w_profile(w, &c->profiles[i], &c->profiles[0], 0);
}

size_t config_write(const config *c, char *buf, size_t cap)
{
    wr w;
    config *base = (config *)malloc(sizeof *base);   /* the built-in defaults, ~150 KB */
    if (!base) return 0;
    config_defaults(base);
    w.buf = NULL; w.cap = 0; w.len = 0;
    gen_config(&w, c, &base->profiles[0]);
    if (buf && cap > w.len) {
        size_t need = w.len;
        w.buf = buf; w.cap = cap; w.len = 0;
        gen_config(&w, c, &base->profiles[0]);
        buf[need] = '\0';
    }
    free(base);
    return w.len;
}
