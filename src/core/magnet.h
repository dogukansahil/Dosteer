/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Pointer magnet: quiet help for aiming with a stick at buttons and links.
 *
 *  - Moving fast, nothing happens: the pointer never sticks on the way.
 *  - Moving slowly toward a small target, the pointer is drawn to it.
 *  - Over a small target, the pointer slows down, so it does not overshoot.
 *  - Letting go of the stick just short of a target settles it on the
 *    target's centre.
 *
 * Targets are screen rectangles (pixels) of clickable elements. Large areas
 * (whole lists, panes, page bodies) get no help at all.
 */
#ifndef MAGNET_H
#define MAGNET_H

typedef struct { int left, top, right, bottom; } mag_rect;

typedef struct {
    float cx, cy;        /* carried fractional pixels of pull */
} magnet_state;

#define MAG_REACH_PX   48    /* pull reaches this far from a target's edge */
#define MAG_SETTLE_PX  22    /* settle reaches this far from a target's edge */

void  magnet_reset(magnet_state *m);

/* How much help a target gets for its size: 1 for buttons and links, falling
 * to 0 for large areas. */
float magnet_weight(const mag_rect *r);

/* The target under (px, py): the smallest one with weight > 0 that contains
 * the point, or -1. */
int   magnet_hit(const mag_rect *r, int n, int px, int py);

/* One step. (sx, sy) is the shaped pointer stick (+y up) and is scaled down
 * over a target; *pdx, *pdy receive extra whole pixels of pull (+y down).
 * strength: 0 = off, 1 = normal, up to 2. */
void  magnet_step(magnet_state *m, const mag_rect *r, int n, int px, int py,
                  float strength, float dt, float *sx, float *sy, int *pdx, int *pdy);

/* After the stick is let go at (px, py): if the point is outside every target
 * but within MAG_SETTLE_PX of a small one, writes that target's centre and
 * returns its index; otherwise -1. */
int   magnet_settle(const mag_rect *r, int n, int px, int py, int *tx, int *ty);

#endif
