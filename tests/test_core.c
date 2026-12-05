/* SPDX-License-Identifier: GPL-3.0-only */
/* Unit tests for src/core. Tiny self-written harness, no frameworks. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pad.h"
#include "core/keys.h"
#include "core/stick.h"
#include "core/mouse.h"
#include "core/mapper.h"
#include "core/flower.h"
#include "core/predict.h"
#include "core/config.h"
#include "core/magnet.h"
#include "core/catalog.h"

static int g_checks, g_failed_checks, g_tests, g_failed_tests, g_cur_failed;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed_checks++; g_cur_failed = 1; \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(fabs((double)(a) - (double)(b)) <= (eps))
#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)

#define RUN(fn) do { g_cur_failed = 0; g_tests++; printf("%s\n", #fn); fn(); \
    if (g_cur_failed) g_failed_tests++; } while (0)

/* ---------- names ---------- */

static void test_names(void)
{
    int i;
    for (i = 0; i < PAD_BUTTON_COUNT; i++) {
        const char *n = pad_button_name((pad_button)i);
        CHECK(n[0] != '\0');
        CHECK(pad_button_from_name(n) == i);
    }
    CHECK(pad_button_from_name("SOUTH") == PAD_SOUTH);
    CHECK(pad_button_from_name("nope") == -1);
    CHECK(pad_button_from_name("") == -1);
    for (i = 1; i < KEY_COUNT; i++) {
        const char *n = key_name((key_code)i);
        CHECK(n[0] != '\0');
        CHECK(key_from_name(n) == i);
    }
    CHECK_STR(key_name(KEY_NONE), "");
    CHECK(key_from_name("Esc") == KEY_ESCAPE);
    CHECK(key_from_name("DEL") == KEY_DELETE);
    CHECK(key_from_name("win") == KEY_SUPER);
    CHECK(key_from_name("menu") == KEY_CONTEXT_MENU);
    CHECK(key_from_name("zzz") == -1);
    CHECK(key_is_modifier(KEY_CTRL) && key_is_modifier(KEY_SUPER) && !key_is_modifier(KEY_A));
    CHECK(key_is_repeatable(KEY_LEFT) && key_is_repeatable(KEY_BACKSPACE) && key_is_repeatable(KEY_VOLUME_UP));
    CHECK(!key_is_repeatable(KEY_A) && !key_is_repeatable(KEY_ENTER) && !key_is_repeatable(KEY_HOME));
}

static void test_triggers(void)
{
    pad_state s;
    memset(&s, 0, sizeof s);
    s.lt = 0.4f;
    pad_digitize_triggers(&s, 0);
    CHECK(!(s.buttons & PAD_BIT(PAD_LT)));
    s.lt = 0.5f;
    pad_digitize_triggers(&s, 0);
    CHECK(s.buttons & PAD_BIT(PAD_LT));
    s.lt = 0.35f;   /* between thresholds: keeps previous state */
    pad_digitize_triggers(&s, PAD_BIT(PAD_LT));
    CHECK(s.buttons & PAD_BIT(PAD_LT));
    s.lt = 0.35f;
    s.buttons = 0;
    pad_digitize_triggers(&s, 0);
    CHECK(!(s.buttons & PAD_BIT(PAD_LT)));
    s.lt = 0.1f;
    s.buttons = PAD_BIT(PAD_LT);
    pad_digitize_triggers(&s, PAD_BIT(PAD_LT));
    CHECK(!(s.buttons & PAD_BIT(PAD_LT)));
    s.rt = 1.0f; s.buttons = PAD_BIT(PAD_SOUTH);
    pad_digitize_triggers(&s, 0);
    CHECK((s.buttons & PAD_BIT(PAD_RT)) && (s.buttons & PAD_BIT(PAD_SOUTH)));
}

/* ---------- actions ---------- */

static void test_action(void)
{
    action a;
    char buf[64];
    static const char *const rt[] = {
        "none", "mouse left", "mouse right", "mouse middle", "mouse x1", "mouse x2",
        "keys ctrl+shift+tab", "keys alt+f4", "keys super", "keys page_up", "keyboard",
        "radial", "switcher", "precision", "toggle", "voice", "nav up", "nav right",
        "nav down", "nav left", "keys volume_up", "keys ctrl+c",
        "window prev", "window next", "window maximize", "window minimize", "guide",
        "window up", "window right", "window down", "window left"
    };
    size_t i, n;

    for (i = 0; i < sizeof rt / sizeof rt[0]; i++) {
        CHECK(action_parse(&a, rt[i]) == 0);
        n = action_format(&a, buf, sizeof buf);
        CHECK_STR(buf, rt[i]);
        CHECK(n == strlen(rt[i]));
    }
    CHECK(action_parse(&a, "  KEY   Shift + Ctrl + A ") == 0);
    CHECK(a.type == ACT_KEYS && a.nkeys == 3);
    CHECK(a.keys[0] == KEY_SHIFT && a.keys[1] == KEY_CTRL && a.keys[2] == KEY_A);
    action_format(&a, buf, sizeof buf);
    CHECK_STR(buf, "keys shift+ctrl+a");
    /* modifiers are moved first */
    CHECK(action_parse(&a, "keys a+ctrl") == 0);
    CHECK(a.keys[0] == KEY_CTRL && a.keys[1] == KEY_A);

    CHECK(action_parse(&a, "nav up") == 0 && a.repeat == 1 && a.arg == NAV_UP);
    CHECK(action_parse(&a, "keys left") == 0 && a.repeat == 1);
    CHECK(action_parse(&a, "keys ctrl+a") == 0 && a.repeat == 0);
    CHECK(action_parse(&a, "keys shift+backspace") == 0 && a.repeat == 1);
    CHECK(action_parse(&a, "mouse left") == 0 && a.repeat == 0);

    CHECK(action_parse(&a, "keys") == -1 && a.type == ACT_NONE);
    CHECK(action_parse(&a, "keys ctrl+bogus") == -1 && a.type == ACT_NONE);
    CHECK(action_parse(&a, "keys a+b+c+d+e") == -1);
    CHECK(action_parse(&a, "mouse purple") == -1);
    CHECK(action_parse(&a, "nav sideways") == -1);
    CHECK(action_parse(&a, "dance") == -1);
    CHECK(action_parse(&a, "keyboard extra") == -1);
    CHECK(action_parse(&a, "") == 0 && a.type == ACT_NONE);

    action_parse(&a, "keys ctrl+shift+tab");
    n = action_format(&a, buf, 8);   /* too small: truncated, full length returned */
    CHECK(n == strlen("keys ctrl+shift+tab") && strlen(buf) == 7);
}

/* ---------- sticks, mouse ---------- */

static void test_stick(void)
{
    stick_shape sh = { 0.15f, 0.95f, 2.0f };
    float ox, oy;
    stick_shape_apply(&sh, 0.1f, 0.0f, &ox, &oy);
    CHECK(ox == 0.0f && oy == 0.0f);
    stick_shape_apply(&sh, 0.15f, 0.0f, &ox, &oy);
    CHECK(ox == 0.0f && oy == 0.0f);
    stick_shape_apply(&sh, 1.0f, 0.0f, &ox, &oy);
    CHECK_NEAR(ox, 1.0f, 1e-5); CHECK_NEAR(oy, 0.0f, 1e-5);
    stick_shape_apply(&sh, 0.0f, -0.95f, &ox, &oy);
    CHECK_NEAR(ox, 0.0f, 1e-5); CHECK_NEAR(oy, -1.0f, 1e-5);
    /* diagonal beyond the unit circle is clamped */
    stick_shape_apply(&sh, 1.0f, 1.0f, &ox, &oy);
    CHECK_NEAR(sqrtf(ox * ox + oy * oy), 1.0f, 1e-4);
    CHECK_NEAR(ox, oy, 1e-5);
    /* midpoint: (0.55-0.15)/0.8 = 0.5, squared = 0.25 */
    stick_shape_apply(&sh, 0.55f, 0.0f, &ox, &oy);
    CHECK_NEAR(ox, 0.25f, 1e-4);
    sh.curve = 1.0f;
    stick_shape_apply(&sh, 0.55f, 0.0f, &ox, &oy);
    CHECK_NEAR(ox, 0.5f, 1e-4);
    /* direction is preserved */
    stick_shape_apply(&sh, 0.3f, 0.6f, &ox, &oy);
    CHECK_NEAR(oy / ox, 2.0f, 1e-3);
}

static void test_sector(void)
{
    CHECK(stick_sector(0, 1, 8, 0.5f) == 0);
    CHECK(stick_sector(1, 1, 8, 0.5f) == 1);
    CHECK(stick_sector(1, 0, 8, 0.5f) == 2);
    CHECK(stick_sector(1, -1, 8, 0.5f) == 3);
    CHECK(stick_sector(0, -1, 8, 0.5f) == 4);
    CHECK(stick_sector(-1, -1, 8, 0.5f) == 5);
    CHECK(stick_sector(-1, 0, 8, 0.5f) == 6);
    CHECK(stick_sector(-1, 1, 8, 0.5f) == 7);
    /* boundaries: +-22.5 degrees around up */
    CHECK(stick_sector(sinf(0.3926f), cosf(0.3926f), 8, 0.5f) == 0);   /* 22.49 deg */
    CHECK(stick_sector(sinf(0.3935f), cosf(0.3935f), 8, 0.5f) == 1);   /* 22.55 deg */
    CHECK(stick_sector(-sinf(0.3926f), cosf(0.3926f), 8, 0.5f) == 0);
    CHECK(stick_sector(-sinf(0.3935f), cosf(0.3935f), 8, 0.5f) == 7);
    CHECK(stick_sector(0, 0.4f, 8, 0.5f) == -1);
    CHECK(stick_sector(0, 0, 8, 0.0f) == -1);
    CHECK(stick_sector(1, 0, 4, 0.5f) == 1);
    CHECK(stick_sector(0, -1, 4, 0.5f) == 2);
    CHECK(stick_sector(-0.01f, 1, 4, 0.5f) == 0);
}

static mouse_config mcfg(void)
{
    mouse_config c;
    memset(&c, 0, sizeof c);
    c.speed = 1000; c.accel_time = 0.5f; c.accel_boost = 2.0f; c.precision = 0.25f;
    c.scroll_speed = 10; c.smooth_scroll = 1;
    return c;
}

static void test_mouse(void)
{
    mouse_config c = mcfg();
    mouse_motion m;
    int dx, dy, i, sx = 0, sy = 0;
    float t;

    c.accel_time = 0.0f;
    mouse_motion_reset(&m);
    mouse_step(&m, &c, 1.0f, 0.0f, 0.0f, 0.1f, &dx, &dy);
    CHECK(dx == 100 && dy == 0);
    mouse_step(&m, &c, 0.0f, 1.0f, 0.0f, 0.1f, &dx, &dy);   /* stick up = screen up = negative */
    CHECK(dx == 0 && dy == -100);
    mouse_step(&m, &c, 0.0f, -0.5f, 0.0f, 0.1f, &dx, &dy);
    CHECK(dy == 50);
    /* precision */
    mouse_motion_reset(&m);
    mouse_step(&m, &c, 1.0f, 0.0f, 1.0f, 0.1f, &dx, &dy);
    CHECK(dx == 25);
    mouse_step(&m, &c, 1.0f, 0.0f, 0.5f, 0.1f, &dx, &dy);   /* lerp(1, .25, .5) = .625 */
    CHECK(dx == 62);
    /* sub-pixel carry: 0.3 px per step, 10 steps = 3 px total */
    mouse_motion_reset(&m);
    for (i = 0; i < 10; i++) {
        mouse_step(&m, &c, 0.3f, 0.0f, 0.0f, 0.001f, &dx, &dy);
        sx += dx; sy += dy;
    }
    CHECK(sx == 3 && sy == 0);
    CHECK(fabs(m.fx) < 1.0f);
    /* negative carry */
    mouse_motion_reset(&m);
    sx = 0;
    for (i = 0; i < 10; i++) { mouse_step(&m, &c, -0.3f, 0.0f, 0.0f, 0.001f, &dx, &dy); sx += dx; }
    CHECK(sx == -3);

    /* acceleration: boost ramps to 2x over 0.5 s at full deflection */
    c = mcfg();
    mouse_motion_reset(&m);
    mouse_step(&m, &c, 1.0f, 0.0f, 0.0f, 0.01f, &dx, &dy);
    CHECK(dx >= 10 && dx <= 11);
    for (t = 0; t < 0.6f; t += 0.01f) mouse_step(&m, &c, 1.0f, 0.0f, 0.0f, 0.01f, &dx, &dy);
    CHECK(dx == 20);
    /* below 0.9 magnitude: no build-up, and decays fast */
    mouse_step(&m, &c, 0.5f, 0.0f, 0.0f, 0.01f, &dx, &dy);
    CHECK(m.boost_t < 0.5f);
    for (i = 0; i < 20; i++) mouse_step(&m, &c, 0.5f, 0.0f, 0.0f, 0.01f, &dx, &dy);
    CHECK(m.boost_t == 0.0f);
    mouse_motion_reset(&m);
    for (i = 0; i < 100; i++) mouse_step(&m, &c, 0.5f, 0.0f, 0.0f, 0.01f, &dx, &dy);
    CHECK(m.boost_t == 0.0f);
}

static void test_scroll(void)
{
    mouse_config c = mcfg();
    mouse_motion m;
    int w, h, i, tw = 0;

    mouse_motion_reset(&m);
    scroll_step(&m, &c, 0.0f, 1.0f, 0.1f, &w, &h);   /* 10 notches/s * 0.1 = 1 notch */
    CHECK(w == 120 && h == 0);
    scroll_step(&m, &c, 1.0f, 0.0f, 0.1f, &w, &h);
    CHECK(w == 0 && h == 120);
    scroll_step(&m, &c, 0.0f, -1.0f, 0.1f, &w, &h);
    CHECK(w == -120);
    /* smooth carry */
    mouse_motion_reset(&m);
    for (i = 0; i < 10; i++) { scroll_step(&m, &c, 0.0f, 0.5f, 0.01f, &w, &h); tw += w; }
    CHECK(tw == 60);
    /* not smooth: whole notches only */
    c.smooth_scroll = 0;
    mouse_motion_reset(&m);
    tw = 0;
    for (i = 0; i < 25; i++) {
        scroll_step(&m, &c, 0.0f, 1.0f, 0.01f, &w, &h);   /* 0.1 notch per step */
        CHECK(w % 120 == 0);
        tw += w;
    }
    CHECK(tw == 240);
    /* invert */
    c.smooth_scroll = 1; c.scroll_invert = 1;
    mouse_motion_reset(&m);
    scroll_step(&m, &c, 0.0f, 1.0f, 0.1f, &w, &h);
    CHECK(w == -120);
}

/* ---------- mapper ---------- */

typedef struct {
    mapper m;
    pad_state s;
    double now;
    map_event ev[MAP_MAX_EVENTS];
    int downs[PAD_BUTTON_COUNT], ups[PAD_BUTTON_COUNT];
    int total_events;
} rig;

static void rig_count(rig *r, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (r->ev[i].kind == MAP_DOWN) r->downs[r->ev[i].button]++;
        if (r->ev[i].kind == MAP_UP) r->ups[r->ev[i].button]++;
        /* UP must never exceed DOWN */
        CHECK(r->ups[r->ev[i].button] <= r->downs[r->ev[i].button]);
    }
    r->total_events += n;
}

static void rig_init(rig *r, const profile *p, const mapper_timing *t)
{
    memset(r, 0, sizeof *r);
    r->s.connected = 1;
    mapper_init(&r->m, p, t);
}

/* Advances time in 10 ms ticks with the current buttons; events of all ticks
 * are copied to all_ev (if given); returns their count. */
static int rig_run(rig *r, int ms, map_event *all_ev, int all_max)
{
    int total = 0, t;
    for (t = 0; t < ms; t += 10) {
        int n;
        r->now += 10;
        n = mapper_update(&r->m, &r->s, r->now, r->ev, MAP_MAX_EVENTS);
        rig_count(r, n);
        if (all_ev) {
            int i;
            for (i = 0; i < n && total < all_max; i++) all_ev[total++] = r->ev[i];
        }
    }
    return total;
}

static int rig_press(rig *r, pad_button b, map_event *ev, int max)
{
    r->s.buttons |= PAD_BIT(b);
    return rig_run(r, 10, ev, max);
}

static int rig_release(rig *r, pad_button b, map_event *ev, int max)
{
    r->s.buttons &= ~PAD_BIT(b);
    return rig_run(r, 10, ev, max);
}

static void rig_balanced(const rig *r)
{
    int b;
    for (b = 0; b < PAD_BUTTON_COUNT; b++) CHECK(r->downs[b] == r->ups[b]);
}

static config g_cfg;

static const profile *dp(void)
{
    config_defaults(&g_cfg);
    return &g_cfg.profiles[0];
}

static void test_mapper_basic(void)
{
    const profile *p = dp();
    rig r;
    map_event ev[16];
    int n;

    rig_init(&r, p, &g_cfg.timing);
    /* south: tap only -> DOWN on press, UP on release (drag) */
    n = rig_press(&r, PAD_SOUTH, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_DOWN && ev[0].button == PAD_SOUTH);
    CHECK(ev[0].act.type == ACT_MOUSE && ev[0].act.arg == MOUSE_LEFT);
    n = rig_run(&r, 1000, ev, 16);
    CHECK(n == 0);
    n = rig_release(&r, PAD_SOUTH, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP && ev[0].act.type == ACT_MOUSE);
    rig_balanced(&r);

    /* unbound button: nothing */
    {
        profile q = *p;
        memset(&q.base[PAD_BACK], 0, sizeof q.base[PAD_BACK]);
        action_parse(&q.base[PAD_BACK].tap, "none");
        rig_init(&r, &q, &g_cfg.timing);
        CHECK(rig_press(&r, PAD_BACK, ev, 16) == 0);
        CHECK(rig_release(&r, PAD_BACK, ev, 16) == 0);
    }

    /* d-pad nav repeats: delay 400, then every 55 */
    {
        static profile navp;
        navp = *p;
        action_parse(&navp.base[PAD_UP].tap, "nav up");
        rig_init(&r, &navp, &g_cfg.timing);
    }
    n = rig_press(&r, PAD_UP, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_DOWN && ev[0].act.type == ACT_NAV);
    {
        map_event all[64];
        int i, reps = 0;
        n = rig_run(&r, 380, all, 64);
        CHECK(n == 0);
        n = rig_run(&r, 40, all, 64);   /* crosses 400 ms */
        for (i = 0; i < n; i++) if (all[i].kind == MAP_REPEAT) reps++;
        CHECK(reps == 1);
        n = rig_run(&r, 550, all, 64);
        reps = 0;
        for (i = 0; i < n; i++) if (all[i].kind == MAP_REPEAT) reps++;
        CHECK(reps >= 9 && reps <= 11);
    }
    n = rig_release(&r, PAD_UP, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP);
    rig_balanced(&r);

    /* a key action that is not repeatable never repeats */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_EAST, ev, 16);
    CHECK(rig_run(&r, 1000, ev, 16) == 0);
    rig_release(&r, PAD_EAST, ev, 16);
    rig_balanced(&r);

    /* disconnected pad releases everything */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_SOUTH, ev, 16);
    r.s.connected = 0;
    n = rig_run(&r, 10, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP);
    rig_balanced(&r);
}

static void test_mapper_hold_toggle(void)
{
    const profile *p = dp();
    rig r;
    map_event ev[16];
    int n;

    /* start: tap = keys super (on release), hold = toggle after toggle_ms */
    rig_init(&r, p, &g_cfg.timing);
    n = rig_press(&r, PAD_START, ev, 16);
    CHECK(n == 0);
    n = rig_run(&r, 600, ev, 16);   /* past hold_ms (450) but not toggle_ms */
    CHECK(n == 0);
    n = rig_release(&r, PAD_START, ev, 16);
    CHECK(n == 2 && ev[0].kind == MAP_DOWN && ev[1].kind == MAP_UP);
    CHECK(ev[0].act.type == ACT_KEYS && ev[0].act.keys[0] == KEY_SUPER);

    /* long press: toggle DOWN after 1000 ms, UP on release, no tap */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_START, ev, 16);
    n = rig_run(&r, 980, ev, 16);
    CHECK(n == 0);
    n = rig_run(&r, 30, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_DOWN && ev[0].act.type == ACT_TOGGLE);
    CHECK(rig_run(&r, 500, ev, 16) == 0);
    n = rig_release(&r, PAD_START, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP && ev[0].act.type == ACT_TOGGLE);
    rig_balanced(&r);

    /* hold action on a button with tap: browser north */
    {
        const profile *b = config_match(&g_cfg, "chrome.exe");
        CHECK(b != p);
        rig_init(&r, b, &g_cfg.timing);
        rig_press(&r, PAD_NORTH, ev, 16);
        n = rig_run(&r, 460, ev, 16);
        CHECK(n == 1 && ev[0].kind == MAP_DOWN && ev[0].act.type == ACT_KEYS && ev[0].act.keys[0] == KEY_CTRL);
        n = rig_release(&r, PAD_NORTH, ev, 16);
        CHECK(n == 1 && ev[0].kind == MAP_UP);
        /* short press: keyboard tap */
        rig_press(&r, PAD_NORTH, ev, 16);
        rig_run(&r, 100, ev, 16);
        n = rig_release(&r, PAD_NORTH, ev, 16);
        CHECK(n == 2 && ev[0].act.type == ACT_KEYBOARD && ev[1].kind == MAP_UP);
        rig_balanced(&r);
    }

    CHECK(profile_toggle_button(p, NULL) == PAD_START);
    {
        int is_hold = 0;
        CHECK(profile_toggle_button(p, &is_hold) == PAD_START && is_hold == 1);
        {
            profile q = *p;
            memset(&q.base[PAD_START], 0, sizeof q.base[PAD_START]);
            CHECK(profile_toggle_button(&q, &is_hold) == -1);
            action_parse(&q.base[PAD_BACK].tap, "toggle");
            CHECK(profile_toggle_button(&q, &is_hold) == PAD_BACK && is_hold == 0);
        }
    }
}

static void test_mapper_layers(void)
{
    const profile *p = dp();
    rig r;
    map_event ev[16], all[64];
    int n;

    /* lt alone, a short press = previous tab on release */
    rig_init(&r, p, &g_cfg.timing);
    CHECK(rig_press(&r, PAD_LT, ev, 16) == 0);
    rig_run(&r, 200, ev, 16);
    n = rig_release(&r, PAD_LT, ev, 16);
    CHECK(n == 2 && ev[0].kind == MAP_DOWN && ev[0].act.keys[0] == KEY_CTRL && ev[0].act.keys[2] == KEY_TAB);
    rig_balanced(&r);

    /* held long enough to read the panel, then let go unused: cancel, no tab change */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LT, ev, 16);
    rig_run(&r, 800, ev, 16);
    n = rig_release(&r, PAD_LT, ev, 16);
    CHECK(n == 0);
    rig_balanced(&r);

    /* lt + up = volume up; repeats while held; lt tap suppressed */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LT, ev, 16);
    n = rig_press(&r, PAD_UP, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_DOWN && ev[0].act.keys[0] == KEY_VOLUME_UP && ev[0].button == PAD_UP);
    n = rig_run(&r, 500, all, 64);
    CHECK(n >= 1 && all[0].kind == MAP_REPEAT && all[0].act.keys[0] == KEY_VOLUME_UP);
    n = rig_release(&r, PAD_UP, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP && ev[0].act.keys[0] == KEY_VOLUME_UP);
    n = rig_release(&r, PAD_LT, ev, 16);
    CHECK(n == 0);
    rig_balanced(&r);

    /* releasing the layer key first still pairs the action's UP */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_RT, ev, 16);
    n = rig_press(&r, PAD_DOWN, ev, 16);
    CHECK(n == 1 && ev[0].act.keys[0] == KEY_PAGE_DOWN);
    n = rig_release(&r, PAD_RT, ev, 16);
    CHECK(n == 0);
    n = rig_release(&r, PAD_DOWN, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP && ev[0].act.keys[0] == KEY_PAGE_DOWN);
    rig_balanced(&r);

    /* a button without a layer entry uses its base binding, layer not marked used */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LT, ev, 16);
    n = rig_press(&r, PAD_EAST, ev, 16);
    CHECK(n == 1 && ev[0].act.keys[0] == KEY_ESCAPE);
    rig_release(&r, PAD_EAST, ev, 16);
    n = rig_release(&r, PAD_LT, ev, 16);
    CHECK(n == 2);   /* tap fires, since the layer was not used */
    rig_balanced(&r);

    /* simultaneous press of lt and south in one tick: layer wins */
    rig_init(&r, p, &g_cfg.timing);
    r.s.buttons = PAD_BIT(PAD_LT) | PAD_BIT(PAD_SOUTH);
    n = rig_run(&r, 10, ev, 16);
    CHECK(n == 1 && ev[0].act.keys[0] == KEY_MEDIA_PLAY_PAUSE);
    r.s.buttons = 0;
    rig_run(&r, 10, ev, 16);
    rig_balanced(&r);

    /* layer key with a hold action: hold only fires if unused */
    {
        profile q = *p;
        action_parse(&q.base[PAD_LT].hold, "voice");
        rig_init(&r, &q, &g_cfg.timing);
        rig_press(&r, PAD_LT, ev, 16);
        n = rig_run(&r, 500, ev, 16);
        CHECK(n == 1 && ev[0].act.type == ACT_VOICE && ev[0].kind == MAP_DOWN);
        n = rig_release(&r, PAD_LT, ev, 16);
        CHECK(n == 1 && ev[0].kind == MAP_UP);
        rig_balanced(&r);
        rig_init(&r, &q, &g_cfg.timing);
        rig_press(&r, PAD_LT, ev, 16);
        rig_press(&r, PAD_UP, ev, 16);
        rig_run(&r, 800, ev, 16);   /* used: hold must not fire */
        CHECK(r.downs[PAD_LT] == 0);
        rig_release(&r, PAD_UP, ev, 16);
        rig_release(&r, PAD_LT, ev, 16);
        CHECK(r.downs[PAD_LT] == 0);
        rig_balanced(&r);
    }
}

static void test_mapper_release_profile(void)
{
    const profile *p = dp();
    const profile *b;
    rig r;
    map_event ev[16];
    int n;

    b = config_match(&g_cfg, "firefox.exe");
    rig_init(&r, p, &g_cfg.timing);
    r.s.buttons = PAD_BIT(PAD_SOUTH) | PAD_BIT(PAD_UP) | PAD_BIT(PAD_LT);
    rig_run(&r, 10, ev, 16);
    CHECK(r.downs[PAD_SOUTH] == 1 && r.downs[PAD_UP] == 1);
    n = mapper_release_all(&r.m, r.ev, 16);
    CHECK(n == 2);   /* lt is only pending: nothing to release */
    {
        int i, seen_s = 0, seen_u = 0;
        for (i = 0; i < n; i++) {
            CHECK(r.ev[i].kind == MAP_UP);
            if (r.ev[i].button == PAD_SOUTH) seen_s = 1;
            if (r.ev[i].button == PAD_UP) seen_u = 1;
        }
        CHECK(seen_s && seen_u);
        rig_count(&r, n);
    }
    /* buttons still held after release_all stay quiet until released again */
    CHECK(rig_run(&r, 600, ev, 16) == 0);
    r.s.buttons = 0;
    CHECK(rig_run(&r, 20, ev, 16) == 0);   /* lt tap suppressed */
    rig_balanced(&r);

    /* set_profile releases held actions, then uses the new profile */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_EAST, ev, 16);
    CHECK(ev[0].act.keys[0] == KEY_ESCAPE);
    n = mapper_set_profile(&r.m, b, r.ev, 16);
    CHECK(n == 1 && r.ev[0].kind == MAP_UP && r.ev[0].act.keys[0] == KEY_ESCAPE);
    rig_count(&r, n);
    rig_release(&r, PAD_EAST, ev, 16);
    n = rig_press(&r, PAD_EAST, ev, 16);
    CHECK(n == 1 && ev[0].act.keys[0] == KEY_ALT && ev[0].act.keys[1] == KEY_LEFT);
    rig_release(&r, PAD_EAST, ev, 16);
    rig_balanced(&r);
}

static void test_mapper_precision(void)
{
    const profile *p = dp();
    rig r;
    pad_state s;
    profile q;
    static profile tp;

    /* not bound by default any more: the triggers switch tabs */
    rig_init(&r, p, &g_cfg.timing);
    memset(&s, 0, sizeof s);
    s.connected = 1;
    s.lt = 1.0f;
    CHECK(mapper_precision(&r.m, &s) == 0.0f);
    s.lt = 0.0f;

    tp = *p;
    action_parse(&tp.base[PAD_LT].tap, "precision");
    action_parse(&tp.base[PAD_RT].tap, "radial");
    p = &tp;
    rig_init(&r, p, &g_cfg.timing);
    CHECK(mapper_precision(&r.m, &s) == 0.0f);
    s.lt = 0.6f;
    CHECK_NEAR(mapper_precision(&r.m, &s), 0.6f, 1e-6);
    s.lt = 1.0f;
    CHECK_NEAR(mapper_precision(&r.m, &s), 1.0f, 1e-6);
    s.lt = 0.0f; s.rt = 0.9f;   /* rt is the radial menu, not precision */
    CHECK(mapper_precision(&r.m, &s) == 0.0f);

    q = *p;
    memset(&q.base[PAD_LT], 0, sizeof q.base[PAD_LT]);
    action_parse(&q.base[PAD_LB].tap, "precision");
    mapper_init(&r.m, &q, NULL);
    s.lt = 0.7f;
    CHECK(mapper_precision(&r.m, &s) == 0.0f);
    s.buttons = PAD_BIT(PAD_LB);
    CHECK(mapper_precision(&r.m, &s) == 1.0f);
}

/* Random fuzz: every DOWN gets exactly one UP, with random profile switches. */
static void test_mapper_fuzz(void)
{
    const profile *p = dp();
    const profile *b = config_match(&g_cfg, "chrome.exe");
    rig r;
    unsigned seed = 12345u;
    int step, n;

    rig_init(&r, p, &g_cfg.timing);
    for (step = 0; step < 4000; step++) {
        seed = seed * 1664525u + 1013904223u;
        if ((seed >> 24) % 3 == 0) r.s.buttons ^= PAD_BIT((seed >> 8) % PAD_BUTTON_COUNT);
        if ((seed >> 20) % 97 == 0) {
            n = mapper_set_profile(&r.m, ((seed >> 4) & 1u) ? b : p, r.ev, MAP_MAX_EVENTS);
            rig_count(&r, n);
        }
        if ((seed >> 16) % 501 == 0) r.s.connected = !r.s.connected;
        rig_run(&r, 10 + (int)((seed >> 12) % 3) * 10, NULL, 0);
    }
    r.s.buttons = 0;
    r.s.connected = 1;
    rig_run(&r, 20, NULL, 0);
    n = mapper_release_all(&r.m, r.ev, MAP_MAX_EVENTS);
    rig_count(&r, n);
    rig_balanced(&r);
    CHECK(r.total_events > 100);
}

/* ---------- flower ---------- */

static pad_state fpad(unsigned buttons, float lx, float ly)
{
    pad_state s;
    memset(&s, 0, sizeof s);
    s.connected = 1;
    s.buttons = buttons;
    s.lx = lx; s.ly = ly;
    return s;
}

static int dup_count(const flower *f)
{
    int a, b, dup = 0;
    for (a = 0; a < 32; a++)
        for (b = a + 1; b < 32; b++)
            if (f->chars[0][a % 8][a / 8] == f->chars[0][b % 8][b / 8]) dup++;
    return dup;
}

static void test_flower_layout(void)
{
    flower f;
    int p, face, k;
    flower_init(&f, "en");
    f.layer = FLOWER_LOWER;
    CHECK(flower_char(&f, 0, FACE_SOUTH) == 'e');
    CHECK(flower_char(&f, 2, FACE_SOUTH) == 't');
    CHECK(flower_char(&f, 4, FACE_SOUTH) == 'a');
    CHECK(flower_char(&f, 6, FACE_SOUTH) == 'o');
    CHECK(flower_char(&f, 1, FACE_SOUTH) == 'i');
    CHECK(flower_char(&f, 0, FACE_EAST) == 'r');
    CHECK(flower_char(&f, 0, FACE_WEST) == 'g');
    CHECK(flower_char(&f, 0, FACE_NORTH) == 'q');
    CHECK(flower_char(&f, 7, FACE_NORTH) == '-');
    CHECK(flower_char(&f, 8, 0) == 0 && flower_char(&f, 0, 4) == 0 && flower_char(&f, -1, 0) == 0);
    f.layer = FLOWER_UPPER;
    CHECK(flower_char(&f, 0, FACE_SOUTH) == 'E');
    CHECK(flower_char(&f, 0, FACE_EAST) == 'R');
    CHECK(flower_char(&f, 5, FACE_NORTH) == '\'');   /* punctuation unchanged */
    f.layer = FLOWER_SYMBOLS;
    CHECK(flower_char(&f, 0, FACE_SOUTH) == '1');
    CHECK(flower_char(&f, 7, FACE_NORTH) == 0x20AC);

    flower_init(&f, "tr");
    f.layer = FLOWER_LOWER;
    CHECK(flower_char(&f, 0, FACE_SOUTH) == 'a');
    CHECK(flower_char(&f, 2, FACE_SOUTH) == 'e');
    CHECK(flower_char(&f, 4, FACE_SOUTH) == 'i');
    CHECK(flower_char(&f, 5, FACE_SOUTH) == 0x0131);     /* dotless i: 7th letter, petal order 0,2,4,6,1,3,5 */
    CHECK(flower_char(&f, 0, FACE_EAST) == 'k');
    CHECK(flower_char(&f, 0, FACE_WEST) == 0x00FC);      /* u with diaeresis */
    f.layer = FLOWER_UPPER;
    CHECK(flower_char(&f, 4, FACE_SOUTH) == 0x0130);     /* i -> capital dotted I */
    CHECK(flower_char(&f, 5, FACE_SOUTH) == 'I');        /* dotless i -> I */
    CHECK(flower_char(&f, 0, FACE_WEST) == 0x00DC);
    f.layer = FLOWER_SYMBOLS;
    CHECK(flower_char(&f, 7, FACE_NORTH) == 0x20BA);
    CHECK(dup_count(&f) == 0);

    /* every slot filled in every layer, no duplicates within lower case */
    flower_init(&f, "xx");
    CHECK_STR(f.lang, "en");
    for (k = 0; k < FLOWER_LAYER_COUNT; k++)
        for (p = 0; p < FLOWER_PETALS; p++)
            for (face = 0; face < FLOWER_FACES; face++) CHECK(f.chars[k][p][face] != 0);
    CHECK(dup_count(&f) == 0);
}

static int fl(flower *f, pad_state s, double now, flower_event *ev)
{
    return flower_update(f, &s, now, ev, FLOWER_MAX_EVENTS);
}

static void test_flower_controls(void)
{
    flower f;
    flower_event ev[FLOWER_MAX_EVENTS];
    int n;
    double t = 0;

    flower_init(&f, "en");
    /* a button already held when the keyboard opens does not type */
    n = fl(&f, fpad(PAD_BIT(PAD_NORTH), 0, 0), t, ev);
    CHECK(n == 0);
    n = fl(&f, fpad(0, 0, 0), t += 10, ev);
    CHECK(n == 0 && f.petal == -1);

    /* plain face buttons */
    n = fl(&f, fpad(PAD_BIT(PAD_SOUTH), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_TEXT && ev[0].code == ' ');
    n = fl(&f, fpad(PAD_BIT(PAD_SOUTH), 0, 0), t += 10, ev);
    CHECK(n == 0);   /* edge only */
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_NORTH), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_TEXT && ev[0].code == '.');
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_EAST), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_CLOSE);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_BACK), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_CLOSE);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_START), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_KEY && ev[0].code == KEY_ENTER);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_RB), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_ACCEPT);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_UP), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_PREV_SUGGESTION);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_DOWN), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_NEXT_SUGGESTION);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_RSTICK), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_VOICE);
    fl(&f, fpad(0, 0, 0), t += 10, ev);

    /* petal pick with hysteresis */
    fl(&f, fpad(0, 0, 0.4f), t += 10, ev);
    CHECK(f.petal == -1);
    fl(&f, fpad(0, 0, 0.6f), t += 10, ev);
    CHECK(f.petal == 0);
    fl(&f, fpad(0, 0, 0.4f), t += 10, ev);   /* still above 0.35: stays */
    CHECK(f.petal == 0);
    fl(&f, fpad(0, 0.3f, 0.0f), t += 10, ev);   /* magnitude 0.3 < 0.35: released */
    CHECK(f.petal == -1);
    fl(&f, fpad(0, 0.7f, 0.0f), t += 10, ev);
    CHECK(f.petal == 2);

    /* typing on a petal */
    n = fl(&f, fpad(PAD_BIT(PAD_SOUTH), 0.7f, 0.0f), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_TEXT && ev[0].code == 't');
    fl(&f, fpad(0, 0.7f, 0.0f), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_WEST), 0.7f, 0.0f), t += 10, ev);   /* petal picked: a letter, not backspace */
    CHECK(n == 1 && ev[0].kind == FLE_TEXT && ev[0].code == 'y');
    fl(&f, fpad(0, 0, 0), t += 10, ev);

    /* upper layer while lt held */
    fl(&f, fpad(0, 0, 0.9f), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_LT) | PAD_BIT(PAD_SOUTH), 0, 0.9f), t += 10, ev);
    CHECK(f.layer == FLOWER_UPPER && n == 1 && ev[0].code == 'E');
    fl(&f, fpad(0, 0, 0.9f), t += 10, ev);
    CHECK(f.layer == FLOWER_LOWER);

    /* caps lock via lstick */
    fl(&f, fpad(PAD_BIT(PAD_LSTICK), 0, 0), t += 10, ev);
    CHECK(f.caps_lock == 1 && f.layer == FLOWER_UPPER);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    fl(&f, fpad(PAD_BIT(PAD_LSTICK), 0, 0), t += 10, ev);
    CHECK(f.caps_lock == 0 && f.layer == FLOWER_LOWER);
    fl(&f, fpad(0, 0, 0), t += 10, ev);

    /* symbols via lb; lt does not change symbols */
    fl(&f, fpad(PAD_BIT(PAD_LB), 0, 0), t += 10, ev);
    CHECK(f.symbols == 1 && f.layer == FLOWER_SYMBOLS);
    fl(&f, fpad(PAD_BIT(PAD_LT), 0, 0), t += 10, ev);
    CHECK(f.layer == FLOWER_SYMBOLS);
    n = fl(&f, fpad(PAD_BIT(PAD_SOUTH), 0, 0.9f), t += 10, ev);
    CHECK(n == 1 && ev[0].code == '1');
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    fl(&f, fpad(PAD_BIT(PAD_LB), 0, 0), t += 10, ev);
    CHECK(f.symbols == 0 && f.layer == FLOWER_LOWER);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
}

static void test_flower_repeat(void)
{
    flower f;
    flower_event ev[FLOWER_MAX_EVENTS];
    int n, keys = 0, i;
    double t = 0;

    flower_init(&f, "en");
    fl(&f, fpad(0, 0, 0), t, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_WEST), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_KEY && ev[0].code == KEY_BACKSPACE);
    for (i = 0; i < 38; i++) {   /* 380 ms */
        n = fl(&f, fpad(PAD_BIT(PAD_WEST), 0, 0), t += 10, ev);
        CHECK(n == 0);
    }
    for (i = 0; i < 100; i++) {  /* next 1000 ms */
        n = fl(&f, fpad(PAD_BIT(PAD_WEST), 0, 0), t += 10, ev);
        if (n) { CHECK(ev[0].kind == FLE_KEY && ev[0].code == KEY_BACKSPACE); keys += n; }
    }
    CHECK(keys >= 15 && keys <= 19);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = 0;
    for (i = 0; i < 50; i++) n += fl(&f, fpad(0, 0, 0), t += 10, ev);
    CHECK(n == 0);

    /* arrows */
    n = fl(&f, fpad(PAD_BIT(PAD_LEFT), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].kind == FLE_KEY && ev[0].code == KEY_LEFT);
    n = 0;
    for (i = 0; i < 60; i++) n += fl(&f, fpad(PAD_BIT(PAD_LEFT), 0, 0), t += 10, ev);
    CHECK(n >= 3);
    fl(&f, fpad(0, 0, 0), t += 10, ev);
    n = fl(&f, fpad(PAD_BIT(PAD_RIGHT), 0, 0), t += 10, ev);
    CHECK(n == 1 && ev[0].code == KEY_RIGHT);
}

/* ---------- predict ---------- */

static void learn_n(predict *p, const char *w, int n)
{
    while (n-- > 0) predict_learn(p, w);
}

static void test_predict(void)
{
    predict *p = predict_new("en");
    char out[8][PREDICT_WORD_MAX];
    int n;

    CHECK(p != NULL);
    learn_n(p, "hello", 3);
    learn_n(p, "help", 5);
    learn_n(p, "helmet", 1);
    learn_n(p, "world", 2);
    predict_learn(p, "a");          /* too short */
    predict_learn(p, "abc123");     /* digits */
    predict_learn(p, "");           /* empty */
    n = predict_complete(p, "hel", out, 8);
    CHECK(n == 3);
    CHECK_STR(out[0], "help"); CHECK_STR(out[1], "hello"); CHECK_STR(out[2], "helmet");
    n = predict_complete(p, "hel", out, 2);
    CHECK(n == 2 && strcmp(out[1], "hello") == 0);
    n = predict_complete(p, "help", out, 8);   /* prefix itself excluded */
    CHECK(n == 0);
    n = predict_complete(p, "abc", out, 8);
    CHECK(n == 0);
    n = predict_complete(p, "", out, 8);
    CHECK(n == 0);
    n = predict_complete(p, "zzz", out, 8);
    CHECK(n == 0);

    /* ties alphabetical */
    learn_n(p, "stone", 2);
    learn_n(p, "stand", 2);
    learn_n(p, "stick", 2);
    n = predict_complete(p, "st", out, 8);
    CHECK(n == 3 && strcmp(out[0], "stand") == 0 && strcmp(out[1], "stick") == 0 && strcmp(out[2], "stone") == 0);

    /* case style */
    n = predict_complete(p, "Hel", out, 8);
    CHECK(n == 3 && strcmp(out[0], "Help") == 0 && strcmp(out[1], "Hello") == 0);
    n = predict_complete(p, "HEL", out, 8);
    CHECK(n == 3 && strcmp(out[0], "HELP") == 0);
    n = predict_complete(p, "H", out, 8);     /* single upper letter: capitalised only */
    CHECK(n == 3 && strcmp(out[0], "Help") == 0);
    n = predict_complete(p, "hEl", out, 8);   /* mixed, first lower: lower */
    CHECK(n == 3 && strcmp(out[0], "help") == 0);

    /* learning folds case: hello 3+2 = 5 ties help 5, alphabetical puts hello first */
    predict_learn(p, "HELLO");
    predict_learn(p, "Hello");
    n = predict_complete(p, "hel", out, 8);
    CHECK(n == 3 && strcmp(out[0], "hello") == 0 && strcmp(out[1], "help") == 0);
    predict_free(p);
}

static void test_predict_turkish(void)
{
    predict *p = predict_new("tr");
    char out[8][PREDICT_WORD_MAX];
    int n;
    /* UTF-8 literals via escapes */
    const char *istanbul_up = "\xC4\xB0stanbul";     /* U+0130 + stanbul */
    const char *isik = "\xC4\xB1\xC5\x9F\xC4\xB1k";   /* dotless i, s cedilla, dotless i, k */
    const char *isik_up = "I\xC5\x9F\xC4\xB1k";
    char pre[8];

    learn_n(p, istanbul_up, 2);
    learn_n(p, "istanbul", 1);     /* same word after folding */
    learn_n(p, isik, 1);
    n = predict_complete(p, "ist", out, 8);
    CHECK(n == 1 && strcmp(out[0], "istanbul") == 0);
    strcpy(pre, "\xC4\xB0");           /* capital dotted I: capitalised */
    n = predict_complete(p, pre, out, 8);
    CHECK(n == 1 && strcmp(out[0], istanbul_up) == 0);
    strcpy(pre, "\xC4\xB0S");          /* all upper */
    n = predict_complete(p, pre, out, 8);
    CHECK(n == 1 && strcmp(out[0], "\xC4\xB0STANBUL") == 0);
    n = predict_complete(p, "I", out, 8);          /* plain capital I is dotless in Turkish */
    CHECK(n == 1 && strcmp(out[0], isik_up) == 0);
    n = predict_complete(p, "\xC4\xB1", out, 8);   /* lower dotless i */
    CHECK(n == 1 && strcmp(out[0], isik) == 0);
    n = predict_complete(p, "i", out, 8);          /* dotted i does not match dotless words */
    CHECK(n == 1 && strcmp(out[0], "istanbul") == 0);
    predict_free(p);

    /* English: I -> i */
    p = predict_new("en");
    learn_n(p, "India", 1);
    n = predict_complete(p, "ind", out, 8);
    CHECK(n == 1 && strcmp(out[0], "india") == 0);
    predict_free(p);
}

static void test_predict_limits_io(void)
{
    predict *p = predict_new("en");
    char out[4][PREDICT_WORD_MAX];
    char word[64];
    char *buf;
    size_t need, got;
    int n, i;
    predict *q;

    /* too long word ignored */
    memset(word, 'a', 60); word[60] = '\0';
    predict_learn(p, word);
    n = predict_complete(p, "aa", out, 4);
    CHECK(n == 0);
    memset(word, 'a', 47); word[47] = '\0';   /* exactly MAX-1 bytes: kept */
    predict_learn(p, word);
    n = predict_complete(p, "aa", out, 4);
    CHECK(n == 1);

    /* save / load round trip */
    predict_clear(p);
    learn_n(p, "alpha", 3);
    learn_n(p, "beta", 1);
    learn_n(p, "gamma", 7);
    need = predict_save(p, NULL, 0);
    CHECK(need == strlen("alpha\t3\nbeta\t1\ngamma\t7\n"));
    buf = (char *)malloc(need + 1);
    got = predict_save(p, buf, need + 1);
    CHECK(got == need && strcmp(buf, "alpha\t3\nbeta\t1\ngamma\t7\n") == 0);
    q = predict_new("en");
    n = predict_load(q, buf, need);
    CHECK(n == 3);
    n = predict_complete(q, "g", out, 4);
    CHECK(n == 1 && strcmp(out[0], "gamma") == 0);
    {
        char b2[64];
        predict_save(q, b2, sizeof b2);
        CHECK_STR(b2, buf);
    }
    /* load tolerates CRLF, blank lines, missing counts, ignores bad words */
    predict_clear(q);
    {
        const char *txt = "one\t5\r\ntwo\r\n\r\nx\t3\nbad1\t4\n";
        n = predict_load(q, txt, strlen(txt));
        CHECK(n == 2);
    }
    free(buf);
    predict_free(q);

    /* eviction: when full, least used words are dropped */
    predict_clear(p);
    {
        char w[16];
        learn_n(p, "keeper", 5);
        for (i = 0; i < PREDICT_MAX_WORDS - 1; i++) {
            int a = i, k = 0;
            w[k++] = 'q';
            while (k < 6) { w[k++] = (char)('a' + a % 26); a /= 26; }
            w[k] = '\0';
            predict_learn(p, w);
        }
        need = predict_save(p, NULL, 0);
        buf = (char *)malloc(need + 1);
        predict_save(p, buf, need + 1);
        n = 0;
        for (i = 0; (size_t)i < need; i++) if (buf[i] == '\n') n++;
        CHECK(n == PREDICT_MAX_WORDS);
        free(buf);
        learn_n(p, "newcomer", 2);
        need = predict_save(p, NULL, 0);
        buf = (char *)malloc(need + 1);
        predict_save(p, buf, need + 1);
        n = 0;
        for (i = 0; (size_t)i < need; i++) if (buf[i] == '\n') n++;
        CHECK(n == PREDICT_MAX_WORDS);
        CHECK(strstr(buf, "newcomer\t2\n") != NULL);
        CHECK(strstr(buf, "keeper\t5\n") != NULL);
        free(buf);
    }
    predict_free(p);
}

/* ---------- config ---------- */

static int parse(config *c, const char *text, char *msg, size_t cap)
{
    return config_parse(c, text, strlen(text), msg, cap);
}

static void test_config_defaults(void)
{
    static char text[16384];
    config a, b;
    size_t need;
    char msg[512];
    int probs;

    memset(&a, 0, sizeof a); memset(&b, 0xAB, sizeof b);
    config_defaults(&a);
    config_defaults(&b);
    CHECK(memcmp(&a, &b, sizeof a) == 0);   /* deterministic, no stray padding */

    need = config_default_text(NULL, 0);
    CHECK(need > 500 && need < sizeof text);
    text[0] = 'x';
    CHECK(config_default_text(text, 10) == need && text[0] == 'x');   /* too small: nothing written */
    CHECK(config_default_text(text, sizeof text) == need);
    CHECK(strlen(text) == need);
    CHECK(strstr(text, "start.hold = toggle") != NULL);
    CHECK(strstr(text, "\xE2\x80\x94") == NULL);   /* no em dash */

    memset(&b, 0x55, sizeof b);
    probs = config_parse(&b, text, need, msg, sizeof msg);
    CHECK(probs == 0);
    if (probs) printf("%s", msg);
    CHECK(memcmp(&a, &b, sizeof a) == 0);

    CHECK(a.profile_count == 2);
    CHECK_STR(a.profiles[0].name, "default");
    CHECK_STR(a.profiles[1].name, "browser");
    CHECK(a.radial_count == 8 && a.radial[0].act.keys[0] == KEY_CTRL);
    CHECK_STR(a.radial[4].label, "Close window");
    CHECK(a.mouse.speed == 1600.0f && a.timing.toggle_ms == 1000 && a.timing.hold_ms == 450);
    CHECK(a.profiles[0].left_stick == STICK_MOUSE && a.profiles[0].right_stick == STICK_SCROLL);
    CHECK(a.profiles[0].base[PAD_NORTH].tap.type == ACT_KEYBOARD);
    CHECK(a.profiles[0].layer[PAD_LT][PAD_NORTH].keys[0] == KEY_VOLUME_MUTE);
    CHECK(a.profiles[0].base[PAD_LB].tap.type == ACT_MOUSE && a.profiles[0].base[PAD_LB].tap.arg == MOUSE_LEFT);
    CHECK(a.profiles[0].base[PAD_RB].tap.type == ACT_MOUSE && a.profiles[0].base[PAD_RB].tap.arg == MOUSE_RIGHT);

    /* BOM + CRLF line endings parse identically */
    {
        static char crlf[32768];
        size_t i, j = 0;
        crlf[j++] = (char)(unsigned char)0xEF; crlf[j++] = (char)(unsigned char)0xBB; crlf[j++] = (char)(unsigned char)0xBF;
        for (i = 0; i < need; i++) {
            if (text[i] == '\n') crlf[j++] = '\r';
            crlf[j++] = text[i];
        }
        memset(&b, 0x11, sizeof b);
        probs = config_parse(&b, crlf, j, msg, sizeof msg);
        CHECK(probs == 0);
        CHECK(memcmp(&a, &b, sizeof a) == 0);
    }
}

static void test_config_profiles(void)
{
    config c;
    char msg[512];
    const profile *p;
    int n;
    /* the browser section comes BEFORE the default section it inherits from */
    const char *txt =
        "[profile Browser]\n"
        "match = Chrome.exe, MSEDGE.exe\n"
        "east = keys alt+left\n"
        "[profile default]\n"
        "south = mouse right\n"
        "lb+up = keys volume_down\n"
        "[profile game]\n"
        "match = game.exe\n"
        "left_stick = none\n"
        "start.hold = none\n";

    n = parse(&c, txt, msg, sizeof msg);
    CHECK(n == 0);
    CHECK(c.profile_count == 3);
    CHECK_STR(c.profiles[1].name, "Browser");
    CHECK_STR(c.profiles[1].match, "chrome.exe msedge.exe");
    /* inherited from the final default profile */
    CHECK(c.profiles[1].base[PAD_SOUTH].tap.arg == MOUSE_RIGHT);
    CHECK(c.profiles[1].layer[PAD_LB][PAD_UP].keys[0] == KEY_VOLUME_DOWN);
    CHECK(c.profiles[1].base[PAD_EAST].tap.keys[0] == KEY_ALT);
    CHECK(c.profiles[0].base[PAD_EAST].tap.keys[0] == KEY_ESCAPE);
    CHECK(c.profiles[2].left_stick == STICK_NONE && c.profiles[2].right_stick == STICK_SCROLL);
    CHECK(c.profiles[2].base[PAD_START].hold.type == ACT_NONE);
    CHECK(c.profiles[0].base[PAD_START].hold.type == ACT_TOGGLE);
    CHECK(c.profiles[2].match[0] == 'g');
    CHECK(c.profiles[0].match[0] == '\0');

    p = config_match(&c, "chrome.exe");
    CHECK(p == &c.profiles[1]);
    p = config_match(&c, "game.exe");
    CHECK(p == &c.profiles[2]);
    p = config_match(&c, "notepad.exe");
    CHECK(p == &c.profiles[0]);
    CHECK(config_match(&c, "chrome") == &c.profiles[0]);   /* whole names only */
    CHECK(config_match(&c, "") == &c.profiles[0]);
    CHECK(config_exe_listed("a.exe b.exe", "b.exe") == 1);
    CHECK(config_exe_listed("a.exe b.exe", "b.ex") == 0);
    CHECK(config_exe_listed("", "a.exe") == 0);

    /* default config resolves the browser profile */
    {
        config d;
        config_defaults(&d);
        CHECK(config_match(&d, "vivaldi.exe") == &d.profiles[1]);
        CHECK(config_match(&d, "opera.exe") == &d.profiles[1]);
        CHECK(config_match(&d, "explorer.exe") == &d.profiles[0]);
    }

    /* section and key names are case-insensitive; same profile twice merges */
    n = parse(&c, "[Profile x]\nMatch = x.exe\n[PROFILE X]\nSOUTH = KEYS Enter\n", msg, sizeof msg);
    CHECK(n == 0 && c.profile_count == 2 && c.profiles[1].base[PAD_SOUTH].tap.keys[0] == KEY_ENTER);
    CHECK(c.profiles[1].match[0] == 'x');

    /* profile limit */
    {
        char big[4096];
        int i;
        size_t len = 0;
        for (i = 0; i < CONFIG_MAX_PROFILES + 2; i++)
            len += (size_t)sprintf(big + len, "[profile p%d]\nmatch = p%d.exe\n", i, i);
        n = parse(&c, big, msg, sizeof msg);
        CHECK(c.profile_count == CONFIG_MAX_PROFILES);
        CHECK(n >= 1 && strstr(msg, "too many profiles") != NULL);
    }
}

static void test_config_values(void)
{
    config c;
    char msg[512];
    int n;
    const char *txt =
        "# comment\n"
        "; comment\n"
        "[general]\n"
        "enabled = no   ; inline\n"
        "rumble = FALSE\n"
        "pause_apps = Game.EXE  Other.exe\n"
        "toggle_hold_ms = 2000\n"
        "[mouse]\n"
        "speed = 800.5\n"
        "scroll_invert = 1\n"
        "smooth_scroll = off\n"
        "[sticks]\n"
        "left_deadzone = 0.2\n"
        "right_curve = 3\n"
        "[timing]\n"
        "hold_ms = 300\n"
        "[keyboard]\n"
        "layout = TR\n"
        "learn_words = no\n"
        "[radial]\n"
        "1 = Cut | keys ctrl+x\n"
        "3 = Nothing | none\n";
    n = parse(&c, txt, msg, sizeof msg);
    CHECK(n == 0);
    CHECK(c.start_enabled == 0 && c.rumble == 0 && c.pause_fullscreen == 1);
    CHECK_STR(c.pause_apps, "game.exe other.exe");
    CHECK(c.timing.toggle_ms == 2000 && c.timing.hold_ms == 300 && c.timing.repeat_ms == 55);
    CHECK_NEAR(c.mouse.speed, 800.5, 1e-3);
    CHECK(c.mouse.scroll_invert == 1 && c.mouse.smooth_scroll == 0);
    CHECK_NEAR(c.left.deadzone, 0.2, 1e-6);
    CHECK_NEAR(c.right.curve, 3.0, 1e-6);
    CHECK_STR(c.keyboard_lang, "tr");
    CHECK(c.learn_words == 0);
    CHECK_STR(c.radial[0].label, "Cut");
    CHECK(c.radial[0].act.keys[1] == KEY_X);
    CHECK_STR(c.radial[2].label, "Nothing");
    CHECK(c.radial[2].act.type == ACT_NONE);
    CHECK_STR(c.radial[1].label, "Paste");   /* untouched slots keep defaults */

    /* UTF-8 label survives */
    n = parse(&c, "[radial]\n2 = \xC5\x9E\xC3\xBCkr\xC3\xBC | keys ctrl+v\n", msg, sizeof msg);
    CHECK(n == 0 && strcmp(c.radial[1].label, "\xC5\x9E\xC3\xBCkr\xC3\xBC") == 0);

    /* "key=value" without spaces and values clamped to sane ranges */
    n = parse(&c, "[mouse]\nspeed=0\naccel_boost=0.1\n[sticks]\nleft_curve=0\n", msg, sizeof msg);
    CHECK(n == 0 && c.mouse.speed > 0.0f && c.mouse.accel_boost >= 1.0f && c.left.curve >= 1.0f);
}

static void test_config_errors(void)
{
    config c;
    char msg[1024];
    int n;
    const char *txt =
        "[general]\n"                 /* 1 */
        "enabled = maybe\n"           /* 2 bad value */
        "bogus = 1\n"                 /* 3 unknown key */
        "[mouse]\n"                   /* 4 */
        "speed = fast\n"              /* 5 bad number */
        "[nonsense]\n"                /* 6 unknown section */
        "x = 1\n"                     /* 7 skipped silently */
        "[profile default]\n"         /* 8 */
        "south = mouse purple\n"      /* 9 bad action */
        "foo = keys a\n"              /* 10 unknown button */
        "lb+bar = keys a\n"           /* 11 unknown button */
        "just some words\n"           /* 12 no '=' */
        "[radial]\n"                  /* 13 */
        "9 = X | keys a\n"            /* 14 bad slot */
        "1 = no separator\n"          /* 15 */
        "[keyboard]\n"                /* 16 */
        "layout = klingon\n"          /* 17 */
        "[profile app]\n"             /* 18 */
        "east = keys nokey\n";        /* 19 */
    n = parse(&c, txt, msg, sizeof msg);
    CHECK(n == 12);
    CHECK(strstr(msg, "line 2: ") != NULL);
    CHECK(strstr(msg, "line 3: unknown key 'bogus'") != NULL);
    CHECK(strstr(msg, "line 5: ") != NULL);
    CHECK(strstr(msg, "line 6: unknown section 'nonsense'") != NULL);
    CHECK(strstr(msg, "line 7") == NULL);
    CHECK(strstr(msg, "line 9: bad action 'mouse purple'") != NULL);
    CHECK(strstr(msg, "line 10: unknown button 'foo'") != NULL);
    CHECK(strstr(msg, "line 11: unknown button 'bar'") != NULL);
    CHECK(strstr(msg, "line 12: ") != NULL);
    CHECK(strstr(msg, "line 14: ") != NULL);
    CHECK(strstr(msg, "line 15: ") != NULL);
    CHECK(strstr(msg, "line 17: ") != NULL);
    CHECK(strstr(msg, "line 19: bad action") != NULL);
    /* bad lines are skipped, good state kept */
    CHECK(c.profiles[0].base[PAD_SOUTH].tap.arg == MOUSE_LEFT);
    CHECK(c.mouse.speed == 1600.0f);

    /* tiny message buffer: still counts, never overflows */
    {
        char tiny[16];
        memset(tiny, 'z', sizeof tiny);
        n = config_parse(&c, txt, strlen(txt), tiny, sizeof tiny);
        CHECK(n == 12);
        CHECK(memchr(tiny, '\0', sizeof tiny) != NULL);
        n = config_parse(&c, txt, strlen(txt), NULL, 0);
        CHECK(n == 12);
    }
    /* setting before any section */
    n = parse(&c, "speed = 5\n", msg, sizeof msg);
    CHECK(n == 1 && strstr(msg, "line 1: ") != NULL);
    /* empty input is fine */
    n = parse(&c, "", msg, sizeof msg);
    CHECK(n == 0 && msg[0] == '\0');
}

static void test_magnet(void)
{
    /* a 40 x 20 link, a 30 x 30 button inside a 50 x 50 card, a big pane */
    mag_rect r[4] = { { 100, 100, 140, 120 }, { 300, 300, 330, 330 },
                      { 290, 290, 340, 340 }, { 0, 400, 1000, 900 } };
    magnet_state st;
    float sx, sy;
    int dx, dy, i, sum;

    CHECK(magnet_weight(&r[0]) == 1.0f);
    CHECK(magnet_weight(&r[3]) == 0.0f);
    CHECK(magnet_hit(r, 4, 110, 110) == 0);
    CHECK(magnet_hit(r, 4, 310, 310) == 1);   /* the smaller of two */
    CHECK(magnet_hit(r, 4, 500, 600) == -1);  /* big areas are no target */

    /* over a target, slowly: slower; quickly: untouched */
    magnet_reset(&st);
    sx = 0.3f; sy = 0.0f;
    magnet_step(&st, r, 4, 110, 110, 1.0f, 0.004f, &sx, &sy, &dx, &dy);
    CHECK(sx > 0.1f && sx < 0.2f && dx == 0 && dy == 0);
    sx = 1.0f; sy = 0.0f;
    magnet_step(&st, r, 4, 110, 110, 1.0f, 0.004f, &sx, &sy, &dx, &dy);
    CHECK(sx == 1.0f);
    sx = 0.3f; sy = 0.0f;
    magnet_step(&st, r, 4, 110, 110, 0.0f, 0.004f, &sx, &sy, &dx, &dy);   /* off */
    CHECK(sx == 0.3f);

    /* 20 px left of the link, heading right slowly: drawn in, never past it */
    magnet_reset(&st);
    sum = 0;
    for (i = 0; i < 100; i++) {
        sx = 0.2f; sy = 0.0f;
        magnet_step(&st, r, 4, 80, 110, 1.0f, 0.004f, &sx, &sy, &dx, &dy);
        sum += dx;
        CHECK(dx <= 21);
    }
    CHECK(sum > 5);
    /* heading away: no pull */
    magnet_reset(&st);
    sum = 0;
    for (i = 0; i < 100; i++) {
        sx = -0.2f; sy = 0.0f;
        magnet_step(&st, r, 4, 80, 110, 1.0f, 0.004f, &sx, &sy, &dx, &dy);
        sum += dx < 0 ? -dx : dx;
    }
    CHECK(sum == 0);
    /* sweeping fast past it: no pull */
    magnet_reset(&st);
    sum = 0;
    for (i = 0; i < 100; i++) {
        sx = 1.0f; sy = 0.0f;
        magnet_step(&st, r, 4, 80, 110, 1.0f, 0.004f, &sx, &sy, &dx, &dy);
        sum += dx;
    }
    CHECK(sum == 0);
    /* out of reach: nothing */
    magnet_reset(&st);
    sx = 0.2f; sy = 0.0f;
    magnet_step(&st, r, 4, 20, 110, 1.0f, 0.5f, &sx, &sy, &dx, &dy);
    CHECK(dx == 0 && dy == 0);

    /* settling after letting go */
    CHECK(magnet_settle(r, 4, 90, 110, &dx, &dy) == 0 && dx == 120 && dy == 110);
    CHECK(magnet_settle(r, 4, 110, 110, &dx, &dy) == -1);   /* already on it */
    CHECK(magnet_settle(r, 4, 60, 110, &dx, &dy) == -1);    /* too far */
    CHECK(magnet_settle(r, 4, 500, 600, &dx, &dy) == -1);   /* big pane */
}

static void test_layers_windows_hints(void)
{
    const profile *p = dp();
    const profile *b;
    rig r;
    map_event ev[16];
    char lab[64];
    action a;
    int n;
    config c;
    char msg[512];

    /* back alone still opens the switcher, on release */
    rig_init(&r, p, &g_cfg.timing);
    CHECK(rig_press(&r, PAD_BACK, ev, 16) == 0);
    CHECK(mapper_held_layer(&r.m, r.now) == -1);
    n = rig_release(&r, PAD_BACK, ev, 16);
    CHECK(n == 2 && ev[0].act.type == ACT_SWITCHER);
    rig_balanced(&r);

    /* lb + left = left half; no click afterwards */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LB, ev, 16);
    n = rig_press(&r, PAD_LEFT, ev, 16);
    CHECK(n == 1 && ev[0].act.type == ACT_WINDOW && ev[0].act.arg == WIN_LEFT);
    rig_release(&r, PAD_LEFT, ev, 16);
    n = rig_release(&r, PAD_LB, ev, 16);
    CHECK(n == 0);
    rig_balanced(&r);

    /* held layer is reported after hold_ms, used or not, until released */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_BACK, ev, 16);
    rig_run(&r, 300, NULL, 0);
    CHECK(mapper_held_layer(&r.m, r.now) == -1);
    rig_run(&r, 200, NULL, 0);
    CHECK(mapper_held_layer(&r.m, r.now) == PAD_BACK);
    rig_press(&r, PAD_UP, ev, 16);
    CHECK(mapper_held_layer(&r.m, r.now) == PAD_BACK);
    rig_release(&r, PAD_UP, ev, 16);
    rig_release(&r, PAD_BACK, ev, 16);
    CHECK(mapper_held_layer(&r.m, r.now) == -1);
    rig_balanced(&r);
    /* a button that is not a layer key is never reported */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_START, ev, 16);
    rig_run(&r, 600, NULL, 0);
    CHECK(mapper_held_layer(&r.m, r.now) == -1);

    /* default labels and layers */
    CHECK_STR(p->layer_label[PAD_LB][PAD_LEFT], "Left half");
    CHECK(p->layer[PAD_BACK][PAD_LEFT].type == ACT_NONE);   /* back + d-pad: plain arrows */
    CHECK_STR(p->layer_label[PAD_BACK][PAD_RB], "Next window");
    CHECK_STR(p->layer_label[PAD_RT][PAD_SOUTH], "New tab");
    CHECK(p->layer[PAD_RT][PAD_EAST].keys[0] == KEY_CTRL && p->layer[PAD_RT][PAD_EAST].keys[1] == KEY_W);
    CHECK(p->layer[PAD_LT][PAD_WEST].type == ACT_NONE);   /* 'f' would type a letter outside browsers */
    /* rb is a plain right mouse button: no layer, so a press acts at once */
    {
        int x, any = 0;
        for (x = 0; x < PAD_BUTTON_COUNT; x++)
            any |= p->layer[PAD_RB][x].type != ACT_NONE;
        CHECK(!any);
    }
    /* lb alone clicks on release, even after a long press */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LB, ev, 16);
    rig_run(&r, 900, NULL, 0);
    n = rig_release(&r, PAD_LB, ev, 16);
    CHECK(n == 2 && ev[0].act.type == ACT_MOUSE && ev[0].act.arg == MOUSE_LEFT && ev[1].kind == MAP_UP);
    rig_balanced(&r);
    /* lb + d-pad up = full size, and then no click at all */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LB, ev, 16);
    n = rig_press(&r, PAD_UP, ev, 16);
    CHECK(n == 1 && ev[0].act.type == ACT_WINDOW && ev[0].act.arg == WIN_UP);
    CHECK(mapper_press_waiting_mouse(&r.m, r.now, r.ev, 16) == 0);   /* layer used: no late press */
    rig_release(&r, PAD_UP, ev, 16);
    n = rig_release(&r, PAD_LB, ev, 16);
    CHECK(n == 0);
    rig_balanced(&r);
    /* lb held, then the pointer moves: the button goes down now (drag),
     * comes up on release, and the d-pad is plain arrows meanwhile */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LB, ev, 16);
    n = mapper_press_waiting_mouse(&r.m, r.now, r.ev, 16);
    rig_count(&r, n);
    CHECK(n == 1 && r.ev[0].kind == MAP_DOWN && r.ev[0].act.arg == MOUSE_LEFT && r.ev[0].button == PAD_LB);
    CHECK(mapper_press_waiting_mouse(&r.m, r.now, r.ev, 16) == 0);   /* only once */
    n = rig_press(&r, PAD_UP, ev, 16);
    CHECK(n == 1 && ev[0].act.type == ACT_KEYS && ev[0].act.keys[0] == KEY_UP);
    rig_release(&r, PAD_UP, ev, 16);
    n = rig_release(&r, PAD_LB, ev, 16);
    CHECK(n == 1 && ev[0].kind == MAP_UP && ev[0].act.arg == MOUSE_LEFT);
    rig_balanced(&r);
    CHECK(p->layer[PAD_BACK][PAD_SOUTH].keys[0] == KEY_F11);
    CHECK(p->layer_label[PAD_SOUTH][PAD_NORTH][0] == '\0');
    b = &g_cfg.profiles[1];
    CHECK_STR(b->layer_label[PAD_LT][PAD_WEST], "Video full screen");
    CHECK(b->layer[PAD_LT][PAD_WEST].keys[0] == KEY_F && b->layer[PAD_LT][PAD_WEST].nkeys == 1);
    CHECK(b->layer[PAD_LT][PAD_LEFT].keys[0] == KEY_MEDIA_PREV);    /* d-pad seeks; no override */
    CHECK_STR(b->layer_label[PAD_LB][PAD_RIGHT], "Right half");   /* inherited */

    /* full screen exceptions */
    CHECK(config_exe_listed(g_cfg.fullscreen_apps, "chrome.exe"));
    CHECK(config_exe_listed(g_cfg.fullscreen_apps, "vlc.exe"));
    CHECK(!config_exe_listed(g_cfg.fullscreen_apps, "game.exe"));
    n = parse(&c, "[general]\nfullscreen_apps = Kodi.EXE\n", msg, sizeof msg);
    CHECK(n == 0);
    CHECK_STR(c.fullscreen_apps, "kodi.exe");

    /* labels: parsed, cleared by a later binding without one, cut on UTF-8 boundaries */
    n = parse(&c,
              "[profile default]\n"
              "lb+left = Geri sar | keys left\n"
              "back+up = keys super+up\n"
              "rb+up = \xC3\x87ok uzun bir etiket \xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7 | keys page_up\n"
              "south = Label | mouse left\n", msg, sizeof msg);
    CHECK(n == 1 && strstr(msg, "line 5: labels are only for layer bindings") != NULL);
    CHECK_STR(c.profiles[0].layer_label[PAD_LB][PAD_LEFT], "Geri sar");
    CHECK(c.profiles[0].layer[PAD_LB][PAD_LEFT].keys[0] == KEY_LEFT);
    CHECK(c.profiles[0].layer_label[PAD_BACK][PAD_UP][0] == '\0');
    CHECK(strlen(c.profiles[0].layer_label[PAD_RB][PAD_UP]) < LAYER_LABEL_MAX);
    CHECK(((unsigned char)c.profiles[0].layer_label[PAD_RB][PAD_UP][strlen(c.profiles[0].layer_label[PAD_RB][PAD_UP]) - 1] & 0xC0u) != 0xC0u);
    CHECK(c.profiles[0].base[PAD_SOUTH].tap.arg == MOUSE_LEFT);

    /* d-pad = arrow keys (repeating); back + d-pad sizes the window,
     * back + lb / rb switches windows */
    CHECK(p->base[PAD_RIGHT].tap.type == ACT_KEYS && p->base[PAD_RIGHT].tap.keys[0] == KEY_RIGHT);
    CHECK(p->base[PAD_UP].tap.keys[0] == KEY_UP && p->base[PAD_UP].tap.repeat == 1);
    CHECK(p->layer[PAD_LB][PAD_RIGHT].type == ACT_WINDOW && p->layer[PAD_LB][PAD_RIGHT].arg == WIN_RIGHT);
    CHECK(p->layer[PAD_LB][PAD_DOWN].arg == WIN_DOWN && p->layer[PAD_LB][PAD_UP].arg == WIN_UP);
    CHECK(p->layer[PAD_BACK][PAD_RB].arg == WIN_NEXT && p->layer[PAD_BACK][PAD_LB].arg == WIN_PREV);
    CHECK(p->layer[PAD_BACK][PAD_LT].type == ACT_KEYS && p->layer[PAD_BACK][PAD_RT].type == ACT_KEYS);
    /* no layer action types text in apps that are not browsers */
    {
        int m, x;
        for (m = 0; m < PAD_BUTTON_COUNT; m++)
            for (x = 0; x < PAD_BUTTON_COUNT; x++) {
                const action *la = &p->layer[m][x];
                if (la->type == ACT_KEYS && la->nkeys == 1)
                    CHECK(!(la->keys[0] >= KEY_A && la->keys[0] <= KEY_Z));
            }
    }
    /* lb + down + left (pressed together): both reach the program */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LB, ev, 16);
    r.s.buttons |= PAD_BIT(PAD_DOWN) | PAD_BIT(PAD_LEFT);
    n = rig_run(&r, 10, ev, 16);
    CHECK(n == 2 && ev[0].act.type == ACT_WINDOW && ev[1].act.type == ACT_WINDOW &&
          (ev[0].act.arg ^ ev[1].act.arg) == (WIN_DOWN ^ WIN_LEFT));
    r.s.buttons = 0;
    rig_run(&r, 10, ev, 16);
    rig_balanced(&r);
    CHECK(action_parse(&a, "window sideways") == -1 && a.type == ACT_NONE);
    CHECK(action_parse(&a, "window next please") == -1);
    /* a window action fires once per press, never auto-repeats */
    rig_init(&r, p, &g_cfg.timing);
    rig_press(&r, PAD_LB, ev, 16);
    n = rig_press(&r, PAD_RIGHT, ev, 16);
    CHECK(n == 1 && ev[0].act.type == ACT_WINDOW && ev[0].act.arg == WIN_RIGHT);
    CHECK(rig_run(&r, 1000, NULL, 0) == 0);
    rig_release(&r, PAD_RIGHT, ev, 16);
    rig_release(&r, PAD_LB, ev, 16);
    rig_balanced(&r);
    /* the plain d-pad is an arrow key that repeats while held */
    rig_init(&r, p, &g_cfg.timing);
    n = rig_press(&r, PAD_DOWN, ev, 16);
    CHECK(n == 1 && ev[0].act.keys[0] == KEY_DOWN);
    {
        map_event all[64];
        CHECK(rig_run(&r, 1000, all, 64) > 5 && all[0].kind == MAP_REPEAT);
    }
    rig_release(&r, PAD_DOWN, ev, 16);
    rig_balanced(&r);

    /* back + start opens the controls guide */
    CHECK(p->layer[PAD_BACK][PAD_START].type == ACT_GUIDE);
    CHECK_STR(p->layer_label[PAD_BACK][PAD_START], "Show controls");

    /* action_label */
    action_parse(&a, "keys super+left");  action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Snap left");
    action_parse(&a, "keys ctrl+shift+x"); action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Ctrl+Shift+X");
    action_parse(&a, "keys page_down");   action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Page down");
    action_parse(&a, "keys caps_lock");   action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Caps lock");
    action_parse(&a, "mouse right");      action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Right click");
    action_parse(&a, "nav left");         action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Jump left");
    action_parse(&a, "window next");      action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Next window");
    action_parse(&a, "window left");      action_label(&a, lab, sizeof lab); CHECK_STR(lab, "Left half");
    action_parse(&a, "none");             action_label(&a, lab, sizeof lab); CHECK_STR(lab, "");
    action_parse(&a, "keys ctrl+shift+x");
    CHECK(action_label(&a, lab, 4) == 12 && strcmp(lab, "Ctr") == 0);
}

/* ---------- config_write and the action catalog ---------- */

static int same_action(const action *a, const action *b)
{
    char x[96], y[96];
    action_format(a, x, sizeof x);
    action_format(b, y, sizeof y);
    return strcmp(x, y) == 0;
}

/* Field by field; memcmp is unsafe because of padding and unused slots. */
static int config_equal(const config *a, const config *b)
{
    int i, m, k;
    if (a->start_enabled != b->start_enabled || a->rumble != b->rumble
        || a->pause_fullscreen != b->pause_fullscreen || a->learn_words != b->learn_words) return 0;
    if (strcmp(a->pause_apps, b->pause_apps) || strcmp(a->fullscreen_apps, b->fullscreen_apps)
        || strcmp(a->keyboard_lang, b->keyboard_lang)) return 0;
    if (a->mouse.speed != b->mouse.speed || a->mouse.accel_time != b->mouse.accel_time
        || a->mouse.accel_boost != b->mouse.accel_boost || a->mouse.precision != b->mouse.precision
        || a->mouse.scroll_speed != b->mouse.scroll_speed || a->mouse.smooth_scroll != b->mouse.smooth_scroll
        || a->mouse.scroll_invert != b->mouse.scroll_invert || a->mouse.magnet != b->mouse.magnet) return 0;
    if (a->left.deadzone != b->left.deadzone || a->left.outer != b->left.outer || a->left.curve != b->left.curve
        || a->right.deadzone != b->right.deadzone || a->right.outer != b->right.outer
        || a->right.curve != b->right.curve) return 0;
    if (a->timing.hold_ms != b->timing.hold_ms || a->timing.toggle_ms != b->timing.toggle_ms
        || a->timing.repeat_delay_ms != b->timing.repeat_delay_ms
        || a->timing.repeat_ms != b->timing.repeat_ms) return 0;
    if (a->radial_count != b->radial_count || a->profile_count != b->profile_count) return 0;
    for (i = 0; i < RADIAL_MAX; i++)
        if (strcmp(a->radial[i].label, b->radial[i].label) || !same_action(&a->radial[i].act, &b->radial[i].act))
            return 0;
    for (i = 0; i < a->profile_count; i++) {
        const profile *p = &a->profiles[i], *q = &b->profiles[i];
        if (strcmp(p->name, q->name) || strcmp(p->match, q->match)
            || p->left_stick != q->left_stick || p->right_stick != q->right_stick) return 0;
        for (m = 0; m < PAD_BUTTON_COUNT; m++) {
            if (!same_action(&p->base[m].tap, &q->base[m].tap) || !same_action(&p->base[m].hold, &q->base[m].hold))
                return 0;
            for (k = 0; k < PAD_BUTTON_COUNT; k++)
                if (!same_action(&p->layer[m][k], &q->layer[m][k])
                    || strcmp(p->layer_label[m][k], q->layer_label[m][k])) return 0;
        }
    }
    return 1;
}

static int write_and_reparse(const config *c, config *out, char **text_out)
{
    static char text[65536];
    char msg[512];
    size_t need = config_write(c, NULL, 0);
    if (need == 0 || need >= sizeof text) return -1;
    if (config_write(c, text, sizeof text) != need || strlen(text) != need) return -1;
    if (text_out) *text_out = text;
    memset(out, 0x77, sizeof *out);
    return config_parse(out, text, need, msg, sizeof msg);
}

static void test_config_write_defaults(void)
{
    static config a, b;
    char *text;
    config_defaults(&a);
    CHECK(write_and_reparse(&a, &b, &text) == 0);
    CHECK(config_equal(&a, &b));
    CHECK(strstr(text, "\xE2\x80\x94") == NULL);
    CHECK(strchr(text, '\r') == NULL);
    CHECK(strstr(text, "[profile browser]") != NULL);
    CHECK(strstr(text, "written by the settings window") != NULL);
    /* the app profile lists only differences */
    CHECK(strstr(strstr(text, "[profile browser]"), "south") == NULL);
}

static void set_act(action *a, const char *t) { CHECK(action_parse(a, t) == 0); }

static void test_config_write_modified(void)
{
    static config a, b;
    char *text;
    profile *d, *p, *q;
    config_defaults(&a);
    a.start_enabled = 0; a.rumble = 0; a.pause_fullscreen = 0;
    strcpy(a.pause_apps, "game.exe other.exe");
    strcpy(a.fullscreen_apps, "a.exe b.exe");
    strcpy(a.keyboard_lang, "tr");
    a.learn_words = 0;
    a.mouse.speed = 2345.5f; a.mouse.accel_time = 0.0f; a.mouse.accel_boost = 3.25f;
    a.mouse.precision = 0.1f; a.mouse.scroll_speed = 0.3f; a.mouse.smooth_scroll = 0;
    a.mouse.scroll_invert = 1; a.mouse.magnet = 2.0f;
    a.left.deadzone = 0.33f; a.left.outer = 0.7f; a.left.curve = 3.1f;
    a.right.deadzone = 0.01f; a.right.outer = 1.0f; a.right.curve = 1.0f / 3.0f * 3.0f;
    a.timing.hold_ms = 333; a.timing.toggle_ms = 2500; a.timing.repeat_delay_ms = 123; a.timing.repeat_ms = 17;
    strcpy(a.radial[0].label, "Kopyala \xC3\xA7\xC4\x9F\xC4\xB1\xC5\x9F");
    set_act(&a.radial[0].act, "keys ctrl+c");
    strcpy(a.radial[3].label, "Say | Hi");   /* radial labels may hold a bar */
    set_act(&a.radial[3].act, "nav left");
    memset(&a.radial[5], 0, sizeof a.radial[5]);   /* empty slot must be written explicitly */

    d = &a.profiles[0];
    d->left_stick = STICK_SCROLL; d->right_stick = STICK_NONE;
    set_act(&d->base[PAD_SOUTH].tap, "keys enter");
    memset(&d->base[PAD_START].hold, 0, sizeof d->base[PAD_START].hold);   /* clear a default hold */
    set_act(&d->base[PAD_EAST].hold, "window maximize");
    memset(&d->layer[PAD_LT][PAD_UP], 0, sizeof d->layer[PAD_LT][PAD_UP]);
    d->layer_label[PAD_LT][PAD_UP][0] = '\0';
    set_act(&d->layer[PAD_RB][PAD_SOUTH], "mouse middle");
    strcpy(d->layer_label[PAD_RB][PAD_SOUTH], "\xC3\x9C" "st");

    /* a new app profile */
    p = &a.profiles[a.profile_count++];
    memcpy(p, d, sizeof *p);
    memset(p->name, 0, sizeof p->name); memset(p->match, 0, sizeof p->match);
    strcpy(p->name, "my editor"); strcpy(p->match, "code.exe notepad.exe");
    set_act(&p->base[PAD_SOUTH].tap, "keys space");           /* changed tap */
    memset(&p->base[PAD_EAST].hold, 0, sizeof p->base[PAD_EAST].hold);   /* cleared hold */
    memset(&p->base[PAD_LB].tap, 0, sizeof p->base[PAD_LB].tap);          /* cleared tap */
    set_act(&p->layer[PAD_LB][PAD_LT], "keys ctrl+shift+x");  /* new layer with label */
    strcpy(p->layer_label[PAD_LB][PAD_LT], "Extra");
    memset(&p->layer[PAD_RT][PAD_UP], 0, sizeof p->layer[PAD_RT][PAD_UP]);  /* cleared layer entry */
    memset(p->layer_label[PAD_RT][PAD_UP], 0, LAYER_LABEL_MAX);
    p->layer_label[PAD_RT][PAD_DOWN][0] = '\0';                              /* label cleared, action kept */
    p->left_stick = STICK_NONE; p->right_stick = STICK_MOUSE;

    /* a second app profile that equals the default except for the match list */
    q = &a.profiles[a.profile_count++];
    memcpy(q, d, sizeof *q);
    memset(q->name, 0, sizeof q->name); memset(q->match, 0, sizeof q->match);
    strcpy(q->name, "plain"); strcpy(q->match, "plain.exe");

    CHECK(write_and_reparse(&a, &b, &text) == 0);
    CHECK(config_equal(&a, &b));
    CHECK(b.profile_count == 4);
    CHECK(b.profiles[2].base[PAD_EAST].hold.type == ACT_NONE);
    CHECK(b.profiles[2].layer[PAD_LB][PAD_LT].keys[2] == KEY_X);
    CHECK_STR(b.profiles[2].layer_label[PAD_LB][PAD_LT], "Extra");
    CHECK_STR(b.radial[0].label, "Kopyala \xC3\xA7\xC4\x9F\xC4\xB1\xC5\x9F");
    CHECK(strstr(text, "east.hold = none") != NULL);
    CHECK(strstr(text, "start.hold = none") != NULL);

    /* rewriting what was parsed gives the same text */
    {
        static char again[65536];
        size_t n1 = strlen(text);
        CHECK(config_write(&b, again, sizeof again) == n1);
        CHECK(strcmp(again, text) == 0);
    }
}

static void test_config_write_float_exact(void)
{
    static config a, b;
    static const float vals[] = { 1600.0f, 0.25f, 0.1f, 0.15f, 0.95f, 1.8f, 1234.567f, 0.3f, 99999.0f, 0.07f };
    size_t i;
    for (i = 0; i < sizeof vals / sizeof vals[0]; i++) {
        config_defaults(&a);
        a.mouse.speed = vals[i] < 10.0f ? 10.0f + vals[i] : vals[i];
        a.mouse.precision = vals[i] > 1.0f ? 0.5f : vals[i];
        a.left.deadzone = vals[i] > 0.9f ? 0.5f : vals[i];
        CHECK(write_and_reparse(&a, &b, NULL) == 0);
        CHECK(config_equal(&a, &b));
    }
    {
        char *text;
        config_defaults(&a);
        write_and_reparse(&a, &b, &text);
        CHECK(strstr(text, "speed = 1600\n") != NULL);
        CHECK(strstr(text, "precision = 0.25\n") != NULL);
    }
}

static void test_config_write_small_cap(void)
{
    static config a;
    char buf[64];
    size_t need;
    config_defaults(&a);
    need = config_write(&a, NULL, 0);
    CHECK(need > 1000);
    memset(buf, 'x', sizeof buf);
    CHECK(config_write(&a, buf, sizeof buf) == need);
    CHECK(buf[0] == 'x' && buf[63] == 'x');
    {
        static char exact[65536];
        memset(exact, 'y', sizeof exact);
        CHECK(config_write(&a, exact, need) == need);   /* no room for the terminator: nothing written */
        CHECK(exact[0] == 'y');
        CHECK(config_write(&a, exact, need + 1) == need);
        CHECK(exact[need] == '\0' && strlen(exact) == need);
    }
}

static void test_config_write_all_profiles_size(void)
{
    static config a, b;
    int i;
    config_defaults(&a);
    for (i = a.profile_count; i < CONFIG_MAX_PROFILES; i++) {
        profile *p = &a.profiles[i];
        memcpy(p, &a.profiles[0], sizeof *p);
        memset(p->name, 0, sizeof p->name); memset(p->match, 0, sizeof p->match);
        sprintf(p->name, "app%d", i);
        sprintf(p->match, "app%d.exe", i);
        action_parse(&p->base[PAD_SOUTH].tap, "keys space");
        a.profile_count++;
    }
    CHECK(a.profile_count == CONFIG_MAX_PROFILES);
    CHECK(write_and_reparse(&a, &b, NULL) == 0);
    CHECK(config_equal(&a, &b));
    /* worst case: every binding and label of every profile differs and is long */
    for (i = 0; i < CONFIG_MAX_PROFILES; i++) {
        int m, k;
        profile *p = &a.profiles[i];
        for (m = 0; m < PAD_BUTTON_COUNT; m++) {
            action_parse(&p->base[m].tap, i ? "keys ctrl+shift+alt+w" : "keys ctrl+shift+alt+x");
            action_parse(&p->base[m].hold, i ? "keys ctrl+shift+alt+v" : "keys ctrl+shift+alt+y");
            for (k = 0; k < PAD_BUTTON_COUNT; k++) {
                if (k == m) continue;
                action_parse(&p->layer[m][k], i ? "keys ctrl+shift+alt+u" : "keys ctrl+shift+alt+z");
                memset(p->layer_label[m][k], i ? 'M' : 'L', LAYER_LABEL_MAX - 1);
                p->layer_label[m][k][LAYER_LABEL_MAX - 1] = '\0';
            }
        }
        memset(p->name, 'n', PROFILE_NAME_MAX - 1);
        memset(p->match, 'm', 100);
        sprintf(p->name + 40, "%d", i);
        sprintf(p->match + 100, " %d.exe", i);
    }
    {
        size_t n = config_write(&a, NULL, 0);
        CHECK(n < 300000);
        printf("  (worst case, 16 profiles: %lu bytes)\n", (unsigned long)n);
    }
}

static void test_catalog(void)
{
    int i, j, n = catalog_count();
    int seen[CAT_COUNT];
    char lab[64];
    memset(seen, 0, sizeof seen);
    CHECK(n > 60);
    CHECK(catalog_get(-1) == NULL && catalog_get(n) == NULL);
    CHECK_STR(catalog_group_name(CAT_TABS), "Tabs and pages");
    CHECK_STR(catalog_group_name(CAT_COUNT), "");
    for (i = 0; i < n; i++) {
        const catalog_entry *e = catalog_get(i);
        action a, b;
        char fa[96], fb[96];
        CHECK(e->group < CAT_COUNT);
        CHECK(i == 0 || e->group >= catalog_get(i - 1)->group);   /* groups are contiguous */
        seen[e->group]++;
        CHECK(action_parse(&a, e->text) == 0);
        CHECK(catalog_find(&a) == i);
        CHECK(catalog_label(i, lab, sizeof lab) > 0);
        CHECK(strlen(lab) > 0 && strstr(lab, "\xE2\x80\x94") == NULL);
        action_format(&a, fa, sizeof fa);
        for (j = i + 1; j < n; j++) {
            action_parse(&b, catalog_get(j)->text);
            action_format(&b, fb, sizeof fb);
            CHECK(strcmp(fa, fb) != 0);
        }
    }
    for (i = 0; i < CAT_COUNT; i++) CHECK(seen[i] > 0);

    /* everything the default config uses is in the catalog */
    {
        static config c;
        int p, m, b;
        config_defaults(&c);
        for (p = 0; p < c.profile_count; p++)
            for (m = 0; m < PAD_BUTTON_COUNT; m++) {
                CHECK(catalog_find(&c.profiles[p].base[m].tap) >= 0);
                CHECK(catalog_find(&c.profiles[p].base[m].hold) >= 0);
                for (b = 0; b < PAD_BUTTON_COUNT; b++) CHECK(catalog_find(&c.profiles[p].layer[m][b]) >= 0);
            }
        for (m = 0; m < RADIAL_MAX; m++) CHECK(catalog_find(&c.radial[m].act) >= 0);
    }
    {
        action a;
        action_parse(&a, "keys ctrl+shift+x");
        CHECK(catalog_find(&a) == -1);
    }
    {
        action a;
        int k;
        action_parse(&a, "none");
        k = catalog_find(&a);
        CHECK(k >= 0);
        catalog_label(k, lab, sizeof lab);
        CHECK_STR(lab, "Nothing");
    }
}

int main(void)
{
    RUN(test_names);
    RUN(test_triggers);
    RUN(test_action);
    RUN(test_stick);
    RUN(test_sector);
    RUN(test_mouse);
    RUN(test_scroll);
    RUN(test_mapper_basic);
    RUN(test_mapper_hold_toggle);
    RUN(test_mapper_layers);
    RUN(test_mapper_release_profile);
    RUN(test_mapper_precision);
    RUN(test_mapper_fuzz);
    RUN(test_flower_layout);
    RUN(test_flower_controls);
    RUN(test_flower_repeat);
    RUN(test_predict);
    RUN(test_predict_turkish);
    RUN(test_predict_limits_io);
    RUN(test_config_defaults);
    RUN(test_config_profiles);
    RUN(test_config_values);
    RUN(test_config_errors);
    RUN(test_layers_windows_hints);
    RUN(test_magnet);
    RUN(test_config_write_defaults);
    RUN(test_config_write_modified);
    RUN(test_config_write_float_exact);
    RUN(test_config_write_small_cap);
    RUN(test_config_write_all_profiles_size);
    RUN(test_catalog);
    printf("\n%d/%d tests passed (%d checks, %d failed)\n",
           g_tests - g_failed_tests, g_tests, g_checks, g_failed_checks);
    return g_failed_tests ? 1 : 0;
}
