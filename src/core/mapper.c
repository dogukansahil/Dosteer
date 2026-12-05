/* SPDX-License-Identifier: GPL-3.0-only */
#include <string.h>
#include "mapper.h"
#include "utf8.h"

/* ---- action text form ---- */

static const char *const g_mouse_names[] = { "left", "right", "middle", "x1", "x2" };
static const char *const g_nav_names[] = { "up", "right", "down", "left" };
static const char *const g_win_names[] = { "prev", "next", "maximize", "minimize",
                                           "up", "right", "down", "left" };

static int find_name(const char *const *list, int n, const char *s)
{
    int i;
    for (i = 0; i < n; i++)
        if (cu_ieq(s, list[i])) return i;
    return -1;
}

/* Splits the next whitespace separated word into w (lowercase kept as is). */
static const char *next_word(const char *s, char *w, size_t cap)
{
    size_t n = 0;
    while (*s == ' ' || *s == '\t') s++;
    while (*s && *s != ' ' && *s != '\t') {
        if (n + 1 < cap) w[n++] = *s;
        s++;
    }
    w[n] = '\0';
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

int action_parse(action *a, const char *text)
{
    char w[64];
    const char *rest;
    memset(a, 0, sizeof *a);
    if (!text) return 0;
    rest = next_word(text, w, sizeof w);
    if (!w[0] || cu_ieq(w, "none")) return *rest ? -1 : 0;
    if (cu_ieq(w, "mouse")) {
        int i;
        next_word(rest, w, sizeof w);
        i = find_name(g_mouse_names, 5, w);
        if (i < 0) return -1;
        a->type = ACT_MOUSE; a->arg = (unsigned char)i;
        return 0;
    }
    if (cu_ieq(w, "nav")) {
        int i;
        next_word(rest, w, sizeof w);
        i = find_name(g_nav_names, 4, w);
        if (i < 0) return -1;
        a->type = ACT_NAV; a->arg = (unsigned char)i; a->repeat = 1;
        return 0;
    }
    if (cu_ieq(w, "window")) {
        int i;
        rest = next_word(rest, w, sizeof w);
        i = find_name(g_win_names, WIN_COUNT, w);
        if (i < 0 || *rest) return -1;
        a->type = ACT_WINDOW; a->arg = (unsigned char)i;
        return 0;
    }
    if (cu_ieq(w, "keys") || cu_ieq(w, "key")) {
        int mods[ACTION_MAX_KEYS], others[ACTION_MAX_KEYS];
        int nm = 0, no = 0, i;
        const char *p = rest;
        if (!*p) return -1;
        for (;;) {
            char name[40];
            size_t n = 0;
            int k;
            while (*p == ' ' || *p == '\t') p++;
            while (*p && *p != '+') {
                if (n + 1 < sizeof name) name[n++] = *p;
                p++;
            }
            while (n > 0 && (name[n - 1] == ' ' || name[n - 1] == '\t')) n--;
            name[n] = '\0';
            k = key_from_name(name);
            if (k < 0) return -1;
            if (nm + no >= ACTION_MAX_KEYS) return -1;
            if (key_is_modifier((key_code)k)) mods[nm++] = k; else others[no++] = k;
            if (*p == '+') { p++; continue; }
            break;
        }
        a->type = ACT_KEYS;
        for (i = 0; i < nm; i++) a->keys[a->nkeys++] = (unsigned short)mods[i];
        for (i = 0; i < no; i++) a->keys[a->nkeys++] = (unsigned short)others[i];
        a->repeat = key_is_repeatable((key_code)a->keys[a->nkeys - 1]) ? 1 : 0;
        return 0;
    }
    {
        static const struct { const char *n; int t; } simple[] = {
            { "keyboard", ACT_KEYBOARD }, { "radial", ACT_RADIAL },
            { "switcher", ACT_SWITCHER }, { "precision", ACT_PRECISION },
            { "toggle", ACT_TOGGLE }, { "voice", ACT_VOICE }, { "guide", ACT_GUIDE }
        };
        size_t i;
        for (i = 0; i < sizeof simple / sizeof simple[0]; i++) {
            if (cu_ieq(w, simple[i].n)) {
                if (*rest) return -1;
                a->type = (unsigned char)simple[i].t;
                return 0;
            }
        }
    }
    return -1;
}

typedef struct { char *buf; size_t cap, len; } sbuf;

static void sput(sbuf *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap) b->buf[b->len] = *s;
        b->len++;
        s++;
    }
}

size_t action_format(const action *a, char *buf, size_t cap)
{
    sbuf b;
    b.buf = buf; b.cap = cap; b.len = 0;
    switch (a->type) {
    case ACT_MOUSE:
        sput(&b, "mouse ");
        sput(&b, g_mouse_names[a->arg < 5 ? a->arg : 0]);
        break;
    case ACT_NAV:
        sput(&b, "nav ");
        sput(&b, g_nav_names[a->arg < 4 ? a->arg : 0]);
        break;
    case ACT_WINDOW:
        sput(&b, "window ");
        sput(&b, g_win_names[a->arg < WIN_COUNT ? a->arg : 0]);
        break;
    case ACT_KEYS: {
        int i;
        sput(&b, "keys ");
        for (i = 0; i < a->nkeys && i < ACTION_MAX_KEYS; i++) {
            if (i) sput(&b, "+");
            sput(&b, key_name((key_code)a->keys[i]));
        }
        break;
    }
    case ACT_KEYBOARD:  sput(&b, "keyboard"); break;
    case ACT_RADIAL:    sput(&b, "radial"); break;
    case ACT_SWITCHER:  sput(&b, "switcher"); break;
    case ACT_PRECISION: sput(&b, "precision"); break;
    case ACT_TOGGLE:    sput(&b, "toggle"); break;
    case ACT_VOICE:     sput(&b, "voice"); break;
    case ACT_GUIDE:     sput(&b, "guide"); break;
    default:            sput(&b, "none"); break;
    }
    if (cap > 0) buf[b.len < cap ? b.len : cap - 1] = '\0';
    return b.len;
}

/* ---- labels ---- */

static const struct { const char *keys, *label; } g_key_labels[] = {
    { "volume_up", "Volume up" }, { "volume_down", "Volume down" }, { "volume_mute", "Mute" },
    { "media_play_pause", "Play / pause" }, { "media_next", "Next track" },
    { "media_prev", "Previous track" }, { "media_stop", "Stop" },
    { "browser_back", "Back" }, { "browser_forward", "Forward" },
    { "browser_refresh", "Reload" }, { "browser_home", "Home page" },
    { "alt+left", "Back" }, { "alt+right", "Forward" }, { "f5", "Reload" },
    { "ctrl+t", "New tab" }, { "ctrl+w", "Close tab" }, { "ctrl+shift+t", "Reopen tab" },
    { "ctrl+tab", "Next tab" }, { "ctrl+shift+tab", "Previous tab" },
    { "ctrl+l", "Address bar" }, { "f11", "Full screen" }, { "alt+f4", "Close window" },
    { "super+up", "Maximize" }, { "super+down", "Minimize" },
    { "super+left", "Snap left" }, { "super+right", "Snap right" },
    { "super+shift+left", "To left monitor" }, { "super+shift+right", "To right monitor" },
    { "super+d", "Show desktop" }, { "super+tab", "Task view" }, { "super", "Start menu" },
    { "page_up", "Page up" }, { "page_down", "Page down" },
    { "ctrl+c", "Copy" }, { "ctrl+v", "Paste" }, { "ctrl+x", "Cut" },
    { "ctrl+z", "Undo" }, { "ctrl+y", "Redo" }, { "ctrl+a", "Select all" },
    { "escape", "Escape" }, { "enter", "Enter" },
    { "up", "Arrow up" }, { "down", "Arrow down" }, { "left", "Arrow left" }, { "right", "Arrow right" }
};

size_t action_label(const action *a, char *buf, size_t cap)
{
    static const char *const mouse[] = { "Left click", "Right click", "Middle click",
                                         "Mouse back", "Mouse forward" };
    static const char *const nav[] = { "Jump up", "Jump right", "Jump down", "Jump left" };
    static const char *const win[] = { "Previous window", "Next window", "Maximize / restore",
                                       "Minimize", "Full size", "Right half", "Normal size",
                                       "Left half" };
    sbuf b;
    b.buf = buf; b.cap = cap; b.len = 0;
    switch (a->type) {
    case ACT_MOUSE:     sput(&b, mouse[a->arg < 5 ? a->arg : 0]); break;
    case ACT_NAV:       sput(&b, nav[a->arg < 4 ? a->arg : 0]); break;
    case ACT_WINDOW:    sput(&b, win[a->arg < WIN_COUNT ? a->arg : 0]); break;
    case ACT_KEYBOARD:  sput(&b, "Keyboard"); break;
    case ACT_RADIAL:    sput(&b, "Command menu"); break;
    case ACT_SWITCHER:  sput(&b, "All windows"); break;
    case ACT_PRECISION: sput(&b, "Precision"); break;
    case ACT_TOGGLE:    sput(&b, "Pause / resume"); break;
    case ACT_VOICE:     sput(&b, "Voice typing"); break;
    case ACT_GUIDE:     sput(&b, "Show controls"); break;
    case ACT_KEYS: {
        char form[96];
        size_t i;
        int k;
        action_format(a, form, sizeof form);   /* "keys ctrl+t" */
        for (i = 0; i < sizeof g_key_labels / sizeof g_key_labels[0]; i++) {
            if (!strcmp(form + 5, g_key_labels[i].keys)) {
                sput(&b, g_key_labels[i].label);
                goto done;
            }
        }
        /* Fallback: "Ctrl+Shift+T", "Page_up" becomes "Page up". */
        for (k = 0; k < a->nkeys && k < ACTION_MAX_KEYS; k++) {
            const char *n = key_name((key_code)a->keys[k]);
            char one[2];
            int first = 1;
            if (k) sput(&b, "+");
            for (; *n; n++) {
                char ch = *n == '_' ? ' ' : *n;
                if (first && ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
                first = 0;
                one[0] = ch; one[1] = '\0';
                sput(&b, one);
            }
        }
        break;
    }
    default: break;
    }
done:
    if (cap > 0) buf[b.len < cap ? b.len : cap - 1] = '\0';
    return b.len;
}

/* ---- mapper ---- */

enum { ST_IDLE, ST_PENDING, ST_ACTIVE, ST_DONE };

#define ALL_BUTTONS ((1u << PAD_BUTTON_COUNT) - 1u)

typedef struct {
    map_event *out;
    int n, max;
} emitter;

static void emit(emitter *e, int kind, int btn, const action *a)
{
    if (a->type == ACT_NONE || e->n >= e->max) return;
    e->out[e->n].kind = (unsigned char)kind;
    e->out[e->n].button = (unsigned char)btn;
    e->out[e->n].act = *a;
    e->n++;
}

static int is_layer_key(const profile *p, int b)
{
    int x;
    for (x = 0; x < PAD_BUTTON_COUNT; x++)
        if (p->layer[b][x].type != ACT_NONE) return 1;
    return 0;
}

void mapper_init(mapper *m, const profile *p, const mapper_timing *t)
{
    memset(m, 0, sizeof *m);
    m->prof = p;
    if (t) {
        m->t = *t;
    } else {
        m->t.hold_ms = 450; m->t.toggle_ms = 1000;
        m->t.repeat_delay_ms = 400; m->t.repeat_ms = 55;
    }
}

static void begin_active(mapper *m, int b, const action *a, double now)
{
    m->state[b] = ST_ACTIVE;
    m->active[b] = *a;
    m->next_repeat_ms[b] = now + m->t.repeat_delay_ms;
}

static void release_button(mapper *m, int b, double now, emitter *e)
{
    switch (m->state[b]) {
    case ST_ACTIVE: {
        action a = m->active[b];
        emit(e, MAP_UP, b, &a);
        break;
    }
    case ST_PENDING:
        /* A layer key held long enough to read its on-screen panel and then
         * let go without choosing anything means "never mind": no tap. A
         * mouse button still clicks, however long it was held, as a mouse
         * button would. */
        if (!m->layer_used[b] && m->prof->base[b].tap.type != ACT_NONE &&
            !(is_layer_key(m->prof, b) && m->prof->base[b].tap.type != ACT_MOUSE &&
              now - m->press_ms[b] >= (double)m->t.hold_ms)) {
            emit(e, MAP_DOWN, b, &m->prof->base[b].tap);
            emit(e, MAP_UP, b, &m->prof->base[b].tap);
        }
        break;
    default:
        break;
    }
    memset(&m->active[b], 0, sizeof m->active[b]);
    m->state[b] = ST_IDLE;
    m->layer_used[b] = 0;
}

static void press_button(mapper *m, int b, unsigned cur, double now, emitter *e)
{
    const profile *p = m->prof;
    int mod;
    m->layer_used[b] = 0;
    m->press_ms[b] = now;
    for (mod = 0; mod < PAD_BUTTON_COUNT; mod++) {
        if (mod == b || !(cur & PAD_BIT(mod)) || m->state[mod] != ST_PENDING) continue;
        if (p->layer[mod][b].type != ACT_NONE) {
            m->layer_used[mod] = 1;
            begin_active(m, b, &p->layer[mod][b], now);
            emit(e, MAP_DOWN, b, &p->layer[mod][b]);
            return;
        }
    }
    if (is_layer_key(p, b) || p->base[b].hold.type != ACT_NONE) {
        m->state[b] = ST_PENDING;
    } else if (p->base[b].tap.type != ACT_NONE) {
        begin_active(m, b, &p->base[b].tap, now);
        emit(e, MAP_DOWN, b, &p->base[b].tap);
    } else {
        m->state[b] = ST_DONE;
    }
}

int mapper_update(mapper *m, const pad_state *s, double now_ms, map_event *out, int max)
{
    emitter e;
    unsigned cur = s->connected ? (s->buttons & ALL_BUTTONS) : 0u;
    unsigned prev = m->prev_buttons;
    int b, pass;

    e.out = out; e.n = 0; e.max = max;

    for (b = 0; b < PAD_BUTTON_COUNT; b++)
        if ((prev & PAD_BIT(b)) && !(cur & PAD_BIT(b))) release_button(m, b, now_ms, &e);

    /* Layer keys first so a simultaneous press of M and X sees M as held. */
    for (pass = 0; pass < 2; pass++) {
        for (b = 0; b < PAD_BUTTON_COUNT; b++) {
            if ((cur & PAD_BIT(b)) && !(prev & PAD_BIT(b))
                && (is_layer_key(m->prof, b) == (pass == 0)))
                press_button(m, b, cur, now_ms, &e);
        }
    }

    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        if (!(cur & PAD_BIT(b))) continue;
        if (m->state[b] == ST_PENDING) {
            const action *h = &m->prof->base[b].hold;
            if (h->type != ACT_NONE && !m->layer_used[b]) {
                int need = h->type == ACT_TOGGLE ? m->t.toggle_ms : m->t.hold_ms;
                if (now_ms - m->press_ms[b] >= (double)need) {
                    begin_active(m, b, h, now_ms);
                    emit(&e, MAP_DOWN, b, h);
                }
            }
        } else if (m->state[b] == ST_ACTIVE && m->active[b].repeat) {
            if (now_ms >= m->next_repeat_ms[b]) {
                action a = m->active[b];
                emit(&e, MAP_REPEAT, b, &a);
                m->next_repeat_ms[b] += m->t.repeat_ms > 0 ? m->t.repeat_ms : 1;
                if (m->next_repeat_ms[b] <= now_ms)
                    m->next_repeat_ms[b] = now_ms + (m->t.repeat_ms > 0 ? m->t.repeat_ms : 1);
            }
        }
    }

    m->prev_buttons = cur;
    return e.n;
}

int mapper_release_all(mapper *m, map_event *out, int max)
{
    emitter e;
    int b;
    e.out = out; e.n = 0; e.max = max;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        if (m->state[b] == ST_ACTIVE) {
            action a = m->active[b];
            emit(&e, MAP_UP, b, &a);
        }
        memset(&m->active[b], 0, sizeof m->active[b]);
        m->layer_used[b] = 0;
        m->state[b] = (m->prev_buttons & PAD_BIT(b)) ? ST_DONE : ST_IDLE;
    }
    return e.n;
}

int mapper_set_profile(mapper *m, const profile *p, map_event *out, int max)
{
    int n = mapper_release_all(m, out, max);
    m->prof = p;
    return n;
}

float mapper_precision(const mapper *m, const pad_state *s)
{
    float best = 0.0f;
    int b;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        const action *t = &m->prof->base[b].tap;
        const action *h = &m->prof->base[b].hold;
        float v = 0.0f;
        if (t->type != ACT_PRECISION && h->type != ACT_PRECISION) continue;
        if (b == PAD_LT) v = s->lt;
        else if (b == PAD_RT) v = s->rt;
        else if (s->connected && (s->buttons & PAD_BIT(b))) v = 1.0f;
        if (v > 1.0f) v = 1.0f;
        if (v > best) best = v;
    }
    return best;
}

int mapper_press_waiting_mouse(mapper *m, double now_ms, map_event *out, int max)
{
    emitter e;
    int b;
    e.out = out; e.n = 0; e.max = max;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        const action *t = &m->prof->base[b].tap;
        if (m->state[b] == ST_PENDING && !m->layer_used[b] && t->type == ACT_MOUSE &&
            (m->prev_buttons & PAD_BIT(b))) {
            begin_active(m, b, t, now_ms);
            emit(&e, MAP_DOWN, b, t);
        }
    }
    return e.n;
}

int mapper_held_layer(const mapper *m, double now_ms)
{
    int b;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        if (m->state[b] == ST_PENDING && (m->prev_buttons & PAD_BIT(b)) && is_layer_key(m->prof, b)
            && now_ms - m->press_ms[b] >= (double)m->t.hold_ms)
            return b;
    }
    return -1;
}

int profile_toggle_button(const profile *p, int *is_hold)
{
    int b;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) {
        if (p->base[b].tap.type == ACT_TOGGLE) {
            if (is_hold) *is_hold = 0;
            return b;
        }
        if (p->base[b].hold.type == ACT_TOGGLE) {
            if (is_hold) *is_hold = 1;
            return b;
        }
    }
    return -1;
}
