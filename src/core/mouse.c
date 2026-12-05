/* SPDX-License-Identifier: GPL-3.0-only */
#include <math.h>
#include <string.h>
#include "mouse.h"

void mouse_motion_reset(mouse_motion *m)
{
    memset(m, 0, sizeof *m);
}

void mouse_step(mouse_motion *m, const mouse_config *cfg, float x, float y,
                float precision, float dt, int *dx, int *dy)
{
    float mag = sqrtf(x * x + y * y);
    float boost = 1.0f, scale, vx, vy;
    int ix, iy;

    if (cfg->accel_time > 0.0f && cfg->accel_boost > 1.0f) {
        if (mag >= 0.9f) {
            m->boost_t += dt;
            if (m->boost_t > cfg->accel_time) m->boost_t = cfg->accel_time;
        } else {
            m->boost_t -= dt * 4.0f;
            if (m->boost_t < 0.0f) m->boost_t = 0.0f;
        }
        boost = 1.0f + (cfg->accel_boost - 1.0f) * (m->boost_t / cfg->accel_time);
    } else {
        m->boost_t = 0.0f;
    }
    if (precision < 0.0f) precision = 0.0f;
    if (precision > 1.0f) precision = 1.0f;
    scale = 1.0f + (cfg->precision - 1.0f) * precision;

    if (mag <= 0.0f) {
        m->fx = 0.0f; m->fy = 0.0f;
        *dx = 0; *dy = 0;
        return;
    }
    vx = x * cfg->speed * scale * boost;
    vy = -y * cfg->speed * scale * boost;
    m->fx += vx * dt;
    m->fy += vy * dt;
    ix = (int)m->fx;
    iy = (int)m->fy;
    m->fx -= (float)ix;
    m->fy -= (float)iy;
    *dx = ix;
    *dy = iy;
}

static int take(float *carry, int whole_only)
{
    int w;
    if (whole_only) {
        w = (int)(*carry / 120.0f) * 120;
    } else {
        w = (int)*carry;
    }
    *carry -= (float)w;
    return w;
}

void scroll_step(mouse_motion *m, const mouse_config *cfg, float x, float y,
                 float dt, int *wheel, int *hwheel)
{
    float sign = cfg->scroll_invert ? -1.0f : 1.0f;
    float k = cfg->scroll_speed * 120.0f * dt * sign;
    if (x == 0.0f && y == 0.0f) {
        m->fsx = 0.0f; m->fsy = 0.0f;
        *wheel = 0; *hwheel = 0;
        return;
    }
    m->fsy += y * k;
    m->fsx += x * k;
    *wheel = take(&m->fsy, !cfg->smooth_scroll);
    *hwheel = take(&m->fsx, !cfg->smooth_scroll);
}
