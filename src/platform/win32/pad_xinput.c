/* SPDX-License-Identifier: GPL-3.0-only */
#include <windows.h>
#include <xinput.h>
#include <stdlib.h>
#include <string.h>
#include "pad_xinput.h"

#define SLOTS 4
#define PROBE_MS 1000.0

typedef struct {
    int    connected;
    DWORD  packet;
    double last_input_ms;   /* when the packet number last changed */
    double next_probe_ms;
    XINPUT_GAMEPAD pad;
} slot;

static slot     s_slots[SLOTS];
static int      s_active = -1;
static unsigned s_prev_buttons;
static int      s_rumble_slot = -1;
static double   s_rumble_end;

static float axis(SHORT v)
{
    float f = (float)v / 32767.0f;
    if (f < -1.0f) f = -1.0f;
    if (f > 1.0f) f = 1.0f;
    return f;
}

static void convert(const XINPUT_GAMEPAD *g, pad_state *s)
{
    static const struct { WORD xi; pad_button b; } map[] = {
        { XINPUT_GAMEPAD_A, PAD_SOUTH }, { XINPUT_GAMEPAD_B, PAD_EAST },
        { XINPUT_GAMEPAD_X, PAD_WEST },  { XINPUT_GAMEPAD_Y, PAD_NORTH },
        { XINPUT_GAMEPAD_LEFT_SHOULDER, PAD_LB }, { XINPUT_GAMEPAD_RIGHT_SHOULDER, PAD_RB },
        { XINPUT_GAMEPAD_BACK, PAD_BACK }, { XINPUT_GAMEPAD_START, PAD_START },
        { XINPUT_GAMEPAD_LEFT_THUMB, PAD_LSTICK }, { XINPUT_GAMEPAD_RIGHT_THUMB, PAD_RSTICK },
        { XINPUT_GAMEPAD_DPAD_UP, PAD_UP }, { XINPUT_GAMEPAD_DPAD_DOWN, PAD_DOWN },
        { XINPUT_GAMEPAD_DPAD_LEFT, PAD_LEFT }, { XINPUT_GAMEPAD_DPAD_RIGHT, PAD_RIGHT },
    };
    size_t i;
    memset(s, 0, sizeof *s);
    s->connected = 1;
    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (g->wButtons & map[i].xi)
            s->buttons |= PAD_BIT(map[i].b);
    s->lx = axis(g->sThumbLX);
    s->ly = axis(g->sThumbLY);
    s->rx = axis(g->sThumbRX);
    s->ry = axis(g->sThumbRY);
    s->lt = (float)g->bLeftTrigger / 255.0f;
    s->rt = (float)g->bRightTrigger / 255.0f;
}

static void read_slot(int i, double now_ms)
{
    XINPUT_STATE st;
    slot *sl = &s_slots[i];
    ZeroMemory(&st, sizeof st);
    if (XInputGetState((DWORD)i, &st) == ERROR_SUCCESS) {
        if (!sl->connected || st.dwPacketNumber != sl->packet) {
            /* Only real use counts as input: buttons or triggers changing,
             * or a stick pushed well past its rest jitter. Otherwise an idle
             * second pad (or one just plugged in) could steal the active
             * slot while the user holds a button still on the first. */
            const XINPUT_GAMEPAD *a = &st.Gamepad, *b = &sl->pad;
            int moved = abs(a->sThumbLX) > 8000 || abs(a->sThumbLY) > 8000 ||
                        abs(a->sThumbRX) > 8000 || abs(a->sThumbRY) > 8000;
            int changed = sl->connected &&
                (a->wButtons != b->wButtons ||
                 abs((int)a->bLeftTrigger - (int)b->bLeftTrigger) > 30 ||
                 abs((int)a->bRightTrigger - (int)b->bRightTrigger) > 30);
            if (changed || moved || a->wButtons || a->bLeftTrigger > 60 || a->bRightTrigger > 60)
                sl->last_input_ms = now_ms;
        }
        sl->connected = 1;
        sl->packet = st.dwPacketNumber;
        sl->pad = st.Gamepad;
    } else {
        if (sl->connected && s_rumble_slot == i)
            s_rumble_slot = -1;
        sl->connected = 0;
        sl->next_probe_ms = now_ms + PROBE_MS;
    }
}

int padx_poll(pad_state *s, double now_ms)
{
    int i, best = -1;

    for (i = 0; i < SLOTS; i++) {
        slot *sl = &s_slots[i];
        if (sl->connected || now_ms >= sl->next_probe_ms)
            read_slot(i, now_ms);
    }

    for (i = 0; i < SLOTS; i++) {
        if (!s_slots[i].connected) continue;
        if (best < 0 || s_slots[i].last_input_ms > s_slots[best].last_input_ms)
            best = i;
    }
    /* Keep the current slot on ties, so the choice does not flicker. */
    if (s_active >= 0 && s_slots[s_active].connected && best >= 0 &&
        s_slots[best].last_input_ms <= s_slots[s_active].last_input_ms)
        best = s_active;

    if (best != s_active) {
        if (s_rumble_slot >= 0) padx_rumble_stop();
        s_active = best;
        s_prev_buttons = 0;
    }

    if (s_rumble_slot >= 0 && now_ms >= s_rumble_end)
        padx_rumble_stop();

    if (best < 0) {
        memset(s, 0, sizeof *s);
        s_prev_buttons = 0;
        return 0;
    }
    convert(&s_slots[best].pad, s);
    pad_digitize_triggers(s, s_prev_buttons);
    s_prev_buttons = s->buttons;
    return 1;
}

static WORD motor(float v)
{
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 65535;
    return (WORD)(v * 65535.0f);
}

void padx_rumble(float low, float high, int ms, double now_ms)
{
    XINPUT_VIBRATION v;
    if (s_active < 0 || !s_slots[s_active].connected) return;
    v.wLeftMotorSpeed = motor(low);
    v.wRightMotorSpeed = motor(high);
    if (XInputSetState((DWORD)s_active, &v) == ERROR_SUCCESS) {
        s_rumble_slot = s_active;
        s_rumble_end = now_ms + ms;
    }
}

void padx_rumble_stop(void)
{
    XINPUT_VIBRATION v;
    if (s_rumble_slot < 0) return;
    v.wLeftMotorSpeed = 0;
    v.wRightMotorSpeed = 0;
    XInputSetState((DWORD)s_rumble_slot, &v);
    s_rumble_slot = -1;
}
