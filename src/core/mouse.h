/* SPDX-License-Identifier: GPL-3.0-only */
/* Pointer and scroll motion from shaped stick values, with sub-pixel carry. */
#ifndef MOUSE_H
#define MOUSE_H

typedef struct {
    float speed;         /* pixels per second at full deflection */
    float accel_time;    /* seconds of near-full deflection to reach accel_boost; 0 = off */
    float accel_boost;   /* speed multiplier reached after accel_time (>= 1) */
    float precision;     /* speed multiplier when precision is fully engaged (0..1) */
    float scroll_speed;  /* wheel notches per second at full deflection */
    int   smooth_scroll; /* 1: send fractions of a notch; 0: whole notches only */
    int   scroll_invert; /* 1: push up scrolls down */
    float magnet;        /* pointer magnet (core/magnet.h): 0 = off, 1 = normal, 2 = strong */
} mouse_config;

typedef struct {
    float fx, fy;        /* carried fractional pixels */
    float fsx, fsy;      /* carried fractional wheel units */
    float boost_t;       /* time spent near full deflection */
} mouse_motion;

void mouse_motion_reset(mouse_motion *m);

/* x,y: shaped stick (+y up). precision: 0..1, blends speed toward
 * cfg->precision. dt in seconds. Writes whole screen pixels to move,
 * +dy is DOWN (screen convention). Acceleration builds only while the
 * magnitude is >= 0.9 and decays quickly otherwise. The platform must move
 * the pointer by exactly these pixels, without the system's pointer speed
 * or acceleration (Windows: absolute moves, not relative ones). */
void mouse_step(mouse_motion *m, const mouse_config *cfg, float x, float y,
                float precision, float dt, int *dx, int *dy);

/* Wheel units: 120 = one notch. *wheel > 0 scrolls up (content moves down),
 * *hwheel > 0 scrolls right. Stick up = scroll up unless scroll_invert. */
void scroll_step(mouse_motion *m, const mouse_config *cfg, float x, float y,
                 float dt, int *wheel, int *hwheel);

#endif
