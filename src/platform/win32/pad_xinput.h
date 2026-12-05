/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * XInput controller reading (xinput1_4). Connected slots are read every
 * call; empty slots are probed only once per second, because reading an
 * empty slot is slow. The slot with the most recent input wins.
 */
#ifndef PAD_XINPUT_H
#define PAD_XINPUT_H

#include "core/pad.h"

/* Fills *s (buttons by position, sticks -1..1, triggers 0..1, LT/RT bits
 * digitised). Returns 1 if a controller is connected. */
int  padx_poll(pad_state *s, double now_ms);

/* Short vibration on the active controller; low/high are motor strengths
 * 0..1. padx_poll stops it after ms. */
void padx_rumble(float low, float high, int ms, double now_ms);
void padx_rumble_stop(void);

#endif
