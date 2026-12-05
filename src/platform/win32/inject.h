/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Synthetic keyboard and mouse input (SendInput). Every key and mouse
 * button pressed through this module is counted, so inj_release_all() can
 * always lift everything we hold: no stuck keys on pause, exit, disconnect
 * or profile change. All events carry INJ_MAGIC in dwExtraInfo.
 */
#ifndef INJECT_H
#define INJECT_H

#include <windows.h>
#include "core/keys.h"

#define INJ_MAGIC ((ULONG_PTR)0x50434E54u)

/* Held keys: down/up are reference counted per key, so two bindings that
 * share a modifier do not release it under each other. keys[] holds
 * key_code values, modifiers first and the main key last. */
void inj_keys_down(const unsigned short *keys, int n);
void inj_keys_up(const unsigned short *keys, int n);
/* Auto-repeat: another key-down of the main (last) key, if it is held. */
void inj_keys_repeat(const unsigned short *keys, int n);
/* Press and release a combo in one SendInput call. */
void inj_keys_tap(const unsigned short *keys, int n);
void inj_key_tap(key_code k);

/* Text: one Unicode code point (UTF-16 surrogates above U+FFFF), or a UTF-8
 * string. Space, tab, enter and backspace are sent as real keys. */
void inj_char(unsigned cp);
void inj_text_utf8(const char *s);

/* Pointer. Moves are sent as absolute positions on the virtual desktop
 * (current position + delta), so the distance is exact screen pixels and
 * is not changed by the Windows pointer speed or "enhance pointer
 * precision" settings. */
void inj_mouse_move(int dx, int dy);
void inj_mouse_to(int x, int y);
void inj_mouse_button(int button, int down);   /* MOUSE_* from core/mapper.h; counted */
void inj_wheel(int wheel, int hwheel);         /* 120 = one notch; any value */

void inj_release_all(void);
int  inj_anything_held(void);

#endif
