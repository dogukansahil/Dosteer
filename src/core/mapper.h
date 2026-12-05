/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Actions, bindings, profiles, and the mapper that turns button presses
 * into action events (tap, hold, layers, auto-repeat).
 */
#ifndef MAPPER_H
#define MAPPER_H

#include <stddef.h>
#include "pad.h"
#include "keys.h"

typedef enum {
    ACT_NONE,
    ACT_MOUSE,      /* arg: MOUSE_*; held while the button is held */
    ACT_KEYS,       /* keys[0..nkeys-1]: modifiers first, main key last; held */
    ACT_KEYBOARD,   /* toggle the on-screen keyboard */
    ACT_RADIAL,     /* radial menu: shown while held, picked on release */
    ACT_SWITCHER,   /* open the window switcher */
    ACT_NAV,        /* arg: NAV_*; jump the pointer to the next UI element; repeats */
    ACT_PRECISION,  /* slow pointer; analog if bound to lt/rt */
    ACT_TOGGLE,     /* pause / resume the whole program */
    ACT_VOICE,      /* start the system's voice typing (Windows: Win+H) */
    ACT_WINDOW,     /* arg: WIN_*; act on the window in front or switch windows */
    ACT_GUIDE,      /* show the controls guide */
    ACT_COUNT
} action_type;

enum { MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE, MOUSE_X1, MOUSE_X2 };
enum { NAV_UP, NAV_RIGHT, NAV_DOWN, NAV_LEFT };
/* WIN_UP..WIN_LEFT size the window in front by direction: up alone fills
 * the screen, down alone restores the size it had, left / right take that
 * half, and two held together (up + left...) take that quarter. */
enum { WIN_PREV, WIN_NEXT, WIN_MAXIMIZE, WIN_MINIMIZE, WIN_UP, WIN_RIGHT, WIN_DOWN, WIN_LEFT, WIN_COUNT };

#define ACTION_MAX_KEYS 4

typedef struct {
    unsigned char  type;     /* action_type */
    unsigned char  arg;      /* MOUSE_*, NAV_* or WIN_* */
    unsigned char  nkeys;    /* ACT_KEYS only */
    unsigned char  repeat;   /* 1: auto-repeat while held (set by action_parse) */
    unsigned short keys[ACTION_MAX_KEYS];
} action;

/*
 * Text form, used in the config file (case-insensitive, extra spaces ok):
 *   none
 *   mouse left | mouse right | mouse middle | mouse x1 | mouse x2
 *   keys ctrl+shift+tab        ("key" is accepted as an alias of "keys")
 *   keyboard | radial | switcher | precision | toggle | voice | guide
 *   nav up | nav right | nav down | nav left
 *   window prev | window next | window maximize | window minimize
 *   window up | window right | window down | window left
 * repeat = 1 for ACT_NAV, and for ACT_KEYS whose main key is repeatable.
 * Returns 0 on success, -1 on a parse error (a is then set to ACT_NONE).
 */
int    action_parse(action *a, const char *text);
size_t action_format(const action *a, char *buf, size_t cap);  /* same text form; returns length */
/* Short human label for on-screen hints ("Right click", "Volume up",
 * "Ctrl+Shift+T"). UTF-8, always terminated; returns the length needed. */
size_t action_label(const action *a, char *buf, size_t cap);

typedef struct {
    action tap;    /* fires on press (or on release if the button also has a hold action or is a layer key) */
    action hold;   /* fires when held for hold_ms (toggle_ms for ACT_TOGGLE) */
} binding;

typedef enum { STICK_NONE, STICK_MOUSE, STICK_SCROLL } stick_role;

#define PROFILE_NAME_MAX  48
#define PROFILE_MATCH_MAX 256
#define LAYER_LABEL_MAX   24   /* bytes of UTF-8, terminator included */

typedef struct {
    char          name[PROFILE_NAME_MAX];
    char          match[PROFILE_MATCH_MAX]; /* lowercase exe names, space separated; "" for the default profile */
    unsigned char left_stick, right_stick;  /* stick_role */
    binding       base[PAD_BUTTON_COUNT];
    action        layer[PAD_BUTTON_COUNT][PAD_BUTTON_COUNT]; /* [held modifier][button]; a button with any
                                                                 layer entry is a layer key */
    char          layer_label[PAD_BUTTON_COUNT][PAD_BUTTON_COUNT][LAYER_LABEL_MAX]; /* optional, for hints */
} profile;

typedef struct {
    int hold_ms;          /* press longer than this = hold (default 450) */
    int toggle_ms;        /* hold time for an ACT_TOGGLE hold binding (default 1000) */
    int repeat_delay_ms;  /* first auto-repeat after (default 400) */
    int repeat_ms;        /* then every (default 55) */
} mapper_timing;

typedef enum { MAP_DOWN, MAP_UP, MAP_REPEAT } map_kind;

typedef struct {
    unsigned char kind;    /* map_kind */
    unsigned char button;  /* pad_button that caused it */
    action        act;
} map_event;

#define MAP_MAX_EVENTS 64

/* Plain data so it can live in static storage; fields are private to mapper.c. */
typedef struct {
    const profile *prof;
    mapper_timing  t;
    unsigned       prev_buttons;
    double         press_ms[PAD_BUTTON_COUNT];
    double         next_repeat_ms[PAD_BUTTON_COUNT];
    unsigned char  state[PAD_BUTTON_COUNT];
    unsigned char  layer_used[PAD_BUTTON_COUNT];
    action         active[PAD_BUTTON_COUNT];   /* action currently held down by each button */
} mapper;

/*
 * Semantics (see docs/CONTROLS.md):
 *  - A button with only a tap action: MAP_DOWN on press, MAP_UP on release
 *    (so dragging with "mouse left" and holding keys work).
 *  - A button with a hold action: nothing on press. Released before the hold
 *    time: tap MAP_DOWN + MAP_UP together. Held past it: hold MAP_DOWN, and
 *    MAP_UP on release.
 *  - A layer key M (any layer[M][x] set): nothing on press. While M is held,
 *    pressing X with layer[M][X] set fires that action (DOWN, UP on X's
 *    release) and marks M as used; X without a layer entry uses its base
 *    binding. On M's release, if M was not used and was held less than
 *    hold_ms, its tap fires (DOWN + UP); held longer and unused = cancel,
 *    except a mouse button tap, which always fires.
 *    M's hold action fires only if M was not used before the hold time.
 *  - Held actions with repeat = 1 emit MAP_REPEAT after repeat_delay_ms,
 *    then every repeat_ms.
 *  - ACT_PRECISION also emits events; callers read mapper_precision().
 * Every MAP_DOWN is matched by exactly one MAP_UP eventually.
 */
void  mapper_init(mapper *m, const profile *p, const mapper_timing *t);
int   mapper_set_profile(mapper *m, const profile *p, map_event *out, int max); /* releases held actions first */
int   mapper_update(mapper *m, const pad_state *s, double now_ms, map_event *out, int max);
int   mapper_release_all(mapper *m, map_event *out, int max);
float mapper_precision(const mapper *m, const pad_state *s);  /* 0..1 */

/* Layer key that has been held for at least hold_ms (used or not) and is
 * still down, or -1. Used to show what the layer does. */
int   mapper_held_layer(const mapper *m, double now_ms);

/* A layer key whose tap is a mouse button (lb = left click with a d-pad
 * layer) waits on press. Call this when the pointer starts to move: every
 * such waiting, unused button is pressed for real now (MAP_DOWN, MAP_UP on
 * its release), so dragging works; its layer is over until it is released.
 * Returns the number of events. */
int   mapper_press_waiting_mouse(mapper *m, double now_ms, map_event *out, int max);

/* Button whose tap or hold action in p is ACT_TOGGLE, or -1. */
int profile_toggle_button(const profile *p, int *is_hold);

#endif
