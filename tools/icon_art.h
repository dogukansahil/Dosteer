/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * The application logo as geometry: a rounded square with a teal-blue
 * gradient and a white mark made of a ring (a stick) beside four dots in a
 * diamond (the four face buttons by position). Everything is signed
 * distance functions, no font and no third-party artwork. Shared by mkicon
 * (application icon) and any future cover image tool. C runtime only.
 */
#ifndef DOSTEER_ICON_ART_H
#define DOSTEER_ICON_ART_H

#include <math.h>

/* Gradient from the top to the bottom of the square (0..1 per channel). */
static const double icon_top[3]    = {0.10, 0.62, 0.78};
static const double icon_bottom[3] = {0.07, 0.34, 0.60};
static const double icon_radius    = 0.22;   /* corner radius, unit square */

static double sd_round_rect(double x, double y, double cx, double cy,
                            double hw, double hh, double r)
{
    double qx = fabs(x - cx) - (hw - r);
    double qy = fabs(y - cy) - (hh - r);
    double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    double inside = qx > qy ? qx : qy;
    if (inside > 0) inside = 0;
    return sqrt(ox * ox + oy * oy) + inside - r;
}

static double sd_circle(double x, double y, double cx, double cy, double r)
{
    double dx = x - cx, dy = y - cy;
    return sqrt(dx * dx + dy * dy) - r;
}

/* Distance to a ring of centre (cx,cy), mid radius r and stroke width w. */
static double sd_ring(double x, double y, double cx, double cy, double r, double w)
{
    return fabs(sd_circle(x, y, cx, cy, r)) - w * 0.5;
}

/* Smooth blend between the detailed mark (large icons) and a bolder,
 * simpler one (16 to 24 px) so it stays readable. 0 = detailed, 1 = bold. */
static double mark_boldness(int size)
{
    double t = (32.0 - size) / 16.0;
    return t < 0 ? 0 : t > 1 ? 1 : t;
}

/* Signed distance to the white mark at unit coordinates (x,y); y grows
 * downwards. Negative inside. */
static double sd_mark(double x, double y, int size)
{
    double b = mark_boldness(size);
    double ring_cx = 0.29 - 0.01 * b, ring_cy = 0.5;
    double ring_r  = 0.14 - 0.015 * b;
    double ring_w  = 0.08 + 0.04 * b;
    double dots_cx = 0.715 - 0.015 * b, dots_cy = 0.5;
    double off     = 0.135 + 0.005 * b;    /* centre to dot */
    double dot_r   = 0.062 + 0.018 * b;
    double d = sd_ring(x, y, ring_cx, ring_cy, ring_r, ring_w);
    double e;
    e = sd_circle(x, y, dots_cx, dots_cy - off, dot_r); if (e < d) d = e;
    e = sd_circle(x, y, dots_cx + off, dots_cy, dot_r); if (e < d) d = e;
    e = sd_circle(x, y, dots_cx, dots_cy + off, dot_r); if (e < d) d = e;
    e = sd_circle(x, y, dots_cx - off, dots_cy, dot_r); if (e < d) d = e;
    return d;
}

#endif
