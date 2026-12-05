/* SPDX-License-Identifier: GPL-3.0-only */
#include <math.h>
#include "stick.h"

void stick_shape_apply(const stick_shape *s, float x, float y, float *ox, float *oy)
{
    float mag = sqrtf(x * x + y * y);
    float span, m;
    if (mag <= s->deadzone || mag <= 0.0f) { *ox = 0.0f; *oy = 0.0f; return; }
    span = s->outer - s->deadzone;
    if (span < 0.001f) span = 0.001f;
    m = (mag - s->deadzone) / span;
    if (m > 1.0f) m = 1.0f;
    if (m < 0.0f) m = 0.0f;
    if (s->curve > 1.0f) m = powf(m, s->curve);
    *ox = x / mag * m;
    *oy = y / mag * m;
}

int stick_sector(float x, float y, int count, float min_mag)
{
    float mag = sqrtf(x * x + y * y);
    float ang, width;
    int sec;
    if (count <= 0 || mag < min_mag || mag <= 0.0f) return -1;
    ang = atan2f(x, y);                       /* 0 = up, positive clockwise */
    if (ang < 0.0f) ang += 6.28318530718f;
    width = 6.28318530718f / (float)count;
    sec = (int)floorf((ang + width * 0.5f) / width);
    return sec % count;
}
