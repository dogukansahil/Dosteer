/* SPDX-License-Identifier: GPL-3.0-only */
/* Analog stick shaping and direction sectors. */
#ifndef STICK_H
#define STICK_H

typedef struct {
    float deadzone;   /* radial dead zone, 0..1 (e.g. 0.15) */
    float outer;      /* magnitude treated as full deflection (e.g. 0.95) */
    float curve;      /* response exponent, >= 1 (1 = linear, 2 = gentle centre) */
} stick_shape;

/* Radial dead zone, rescale [deadzone, outer] to [0, 1], clamp to the unit
 * circle, then apply magnitude^curve. Direction is preserved. Output is 0,0
 * inside the dead zone. */
void stick_shape_apply(const stick_shape *s, float x, float y, float *ox, float *oy);

/* Which of `count` equal sectors (x,y) points into. Sector 0 is centred on
 * straight up (+y) and numbers increase clockwise. Returns -1 when the
 * magnitude is below min_mag. */
int stick_sector(float x, float y, int count, float min_mag);

#endif
