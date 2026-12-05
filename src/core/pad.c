/* SPDX-License-Identifier: GPL-3.0-only */
#include "pad.h"
#include "utf8.h"

static const char *const g_names[PAD_BUTTON_COUNT] = {
    "south", "east", "west", "north", "lb", "rb", "lt", "rt",
    "back", "start", "lstick", "rstick", "up", "down", "left", "right"
};

static unsigned digitize(float v, unsigned prev, pad_button b, unsigned bits)
{
    int was = (prev & PAD_BIT(b)) != 0;
    int on = was ? (v > PAD_TRIGGER_OFF) : (v > PAD_TRIGGER_ON);
    return on ? (bits | PAD_BIT(b)) : (bits & ~PAD_BIT(b));
}

void pad_digitize_triggers(pad_state *s, unsigned prev_buttons)
{
    s->buttons = digitize(s->lt, prev_buttons, PAD_LT, s->buttons);
    s->buttons = digitize(s->rt, prev_buttons, PAD_RT, s->buttons);
}

const char *pad_button_name(pad_button b)
{
    if ((int)b < 0 || (int)b >= PAD_BUTTON_COUNT) return "";
    return g_names[b];
}

int pad_button_from_name(const char *name)
{
    int i;
    if (!name) return -1;
    for (i = 0; i < PAD_BUTTON_COUNT; i++)
        if (cu_ieq(name, g_names[i])) return i;
    return -1;
}
