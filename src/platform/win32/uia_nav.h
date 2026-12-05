/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Element navigation with Windows UI Automation: the d-pad moves the
 * pointer to the nearest clickable element in that direction. All UI
 * Automation calls run on a worker thread (COM MTA), because a slow or hung
 * app can block them for seconds; the UI thread never waits on it.
 * Implemented in uia_nav.c.
 */
#ifndef UIA_NAV_H
#define UIA_NAV_H

#include <windows.h>

/* Starts the worker. Results are announced with PostMessage(notify, msg,
 * wParam = request id, lParam = 1 if a target was found else 0).
 * Returns 0 if UI Automation is not available. */
int  uia_start(HWND notify, UINT msg);
void uia_stop(void);

/* Asks for the nearest element from `from` (screen pixels, the pointer) in
 * direction dir (NAV_UP, NAV_RIGHT, NAV_DOWN, NAV_LEFT from core/mapper.h)
 * inside the foreground window. A new request replaces one still waiting;
 * returns the request id, or 0 if uia_start has not succeeded. */
unsigned uia_request_nav(int dir, POINT from);

/* Result of request `id`: the point to move the pointer to and the
 * element's bounds. Returns 1 if valid (and still the latest result). */
int uia_take_result(unsigned id, POINT *target, RECT *bounds);

/* Drops the cached element list so the next request rescans. Call after
 * anything that may move elements without moving the window: scrolling,
 * clicks, key presses. Cheap; safe from the UI thread at any time. Without
 * it the list is kept for 1.5 s per window. */
void uia_invalidate(void);

/* Pointer magnet targets. uia_request_targets asks the worker to publish
 * the clickable elements of the foreground window (small ones only, no text
 * fields); cheap, and a request while one is waiting is merged.
 * uia_targets_serial changes whenever the published list changes, including
 * when uia_invalidate empties it. uia_copy_targets copies up to max
 * rectangles and the window they belong to; returns the count. */
#define UIA_MAX_TARGETS 1024
void     uia_request_targets(void);
unsigned uia_targets_serial(void);
int      uia_copy_targets(RECT *out, int max, HWND *hwnd, unsigned *serial);

/* 1 if the element with keyboard focus is a password field. Kept up to
 * date by the worker from focus-changed events; cheap to call every tick. */
int uia_focus_is_password(void);

#endif
