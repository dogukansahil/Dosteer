/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Controller state, independent of any operating system or controller
 * brand. Buttons are named by position (south, east, west, north), as in
 * the W3C Gamepad "standard" layout, never by a vendor's letters or symbols.
 */
#ifndef PAD_H
#define PAD_H

typedef enum {
    PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH,   /* face buttons */
    PAD_LB, PAD_RB,                             /* shoulder buttons */
    PAD_LT, PAD_RT,                             /* triggers as buttons */
    PAD_BACK, PAD_START,                        /* small centre buttons */
    PAD_LSTICK, PAD_RSTICK,                     /* stick clicks */
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,      /* d-pad */
    PAD_BUTTON_COUNT
} pad_button;

#define PAD_BIT(b) (1u << (unsigned)(b))

typedef struct {
    int      connected;
    unsigned buttons;          /* PAD_BIT mask; LT/RT bits come from pad_digitize_triggers */
    float    lx, ly, rx, ry;   /* -1..1, +x right, +y up, raw (no dead zone applied) */
    float    lt, rt;           /* 0..1 */
} pad_state;

/* Trigger thresholds with hysteresis: a trigger counts as pressed above
 * PAD_TRIGGER_ON and as released below PAD_TRIGGER_OFF. */
#define PAD_TRIGGER_ON  0.45f
#define PAD_TRIGGER_OFF 0.30f

/* Sets or clears PAD_LT / PAD_RT in s->buttons from s->lt / s->rt.
 * prev_buttons is the previous tick's mask (for the hysteresis). */
void pad_digitize_triggers(pad_state *s, unsigned prev_buttons);

/* Config names: "south" "east" "west" "north" "lb" "rb" "lt" "rt" "back"
 * "start" "lstick" "rstick" "up" "down" "left" "right". */
const char *pad_button_name(pad_button b);
int         pad_button_from_name(const char *name);   /* case-insensitive; -1 if unknown */

#endif
