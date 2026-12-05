/* SPDX-License-Identifier: GPL-3.0-only */
#include <math.h>
#include <string.h>
#include "magnet.h"

#define SMALL_AREA   4000.0f   /* px^2: full help up to here (about 64 x 64) */
#define LARGE_AREA  24000.0f   /* px^2: no help from here on */
#define MAX_W         600
#define MAX_H         200
#define FAST_FROM     0.55f    /* shaped stick: help starts fading here */
#define FAST_TO       0.90f    /* and is gone here */
#define FRICTION      0.50f    /* share of speed taken away over a small target */
#define PULL_SPEED  180.0f     /* px/s of pull at a target's edge */

void magnet_reset(magnet_state *m)
{
    memset(m, 0, sizeof *m);
}

float magnet_weight(const mag_rect *r)
{
    int w = r->right - r->left, h = r->bottom - r->top;
    float a;
    if (w <= 0 || h <= 0 || w > MAX_W || h > MAX_H) return 0.0f;
    a = (float)w * (float)h;
    if (a <= SMALL_AREA) return 1.0f;
    if (a >= LARGE_AREA) return 0.0f;
    return (LARGE_AREA - a) / (LARGE_AREA - SMALL_AREA);
}

static int inside(const mag_rect *r, int px, int py)
{
    return px >= r->left && px < r->right && py >= r->top && py < r->bottom;
}

/* Distance from the point to the rectangle, 0 inside. */
static float gap(const mag_rect *r, int px, int py)
{
    float dx = 0.0f, dy = 0.0f;
    if (px < r->left) dx = (float)(r->left - px);
    else if (px >= r->right) dx = (float)(px - (r->right - 1));
    if (py < r->top) dy = (float)(r->top - py);
    else if (py >= r->bottom) dy = (float)(py - (r->bottom - 1));
    return sqrtf(dx * dx + dy * dy);
}

int magnet_hit(const mag_rect *r, int n, int px, int py)
{
    int i, best = -1;
    long best_a = 0;
    for (i = 0; i < n; i++) {
        long a;
        if (!inside(&r[i], px, py) || magnet_weight(&r[i]) <= 0.0f) continue;
        a = (long)(r[i].right - r[i].left) * (long)(r[i].bottom - r[i].top);
        if (best < 0 || a < best_a) { best = i; best_a = a; }
    }
    return best;
}

static float smoothstep(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void magnet_step(magnet_state *m, const mag_rect *r, int n, int px, int py,
                 float strength, float dt, float *sx, float *sy, int *pdx, int *pdy)
{
    float mag = sqrtf(*sx * *sx + *sy * *sy), assist;
    int hit, i, best = -1, ix, iy;
    float best_d = 0.0f;

    *pdx = 0;
    *pdy = 0;
    if (strength > 2.0f) strength = 2.0f;
    if (n <= 0 || strength <= 0.0f || mag <= 0.0f || dt <= 0.0f) {
        magnet_reset(m);
        return;
    }
    assist = (1.0f - smoothstep(FAST_FROM, FAST_TO, mag)) * strength;
    if (assist <= 0.0f) {
        magnet_reset(m);
        return;
    }

    /* Over a target: slow down, and no pull, so small moves stay small. */
    hit = magnet_hit(r, n, px, py);
    if (hit >= 0) {
        float f = 1.0f - FRICTION * magnet_weight(&r[hit]) * (assist > 1.0f ? 1.0f : assist);
        *sx *= f;
        *sy *= f;
        magnet_reset(m);
        return;
    }

    /* Near a target and heading for it: draw the pointer in. */
    for (i = 0; i < n; i++) {
        float d, tx, ty;
        if (magnet_weight(&r[i]) <= 0.0f) continue;
        d = gap(&r[i], px, py);
        if (d > (float)MAG_REACH_PX) continue;
        tx = (r[i].left + r[i].right) * 0.5f - (float)px;
        ty = (r[i].top + r[i].bottom) * 0.5f - (float)py;
        if (*sx * tx + (-*sy) * ty <= 0.0f) continue;   /* moving away */
        if (best < 0 || d < best_d) { best = i; best_d = d; }
    }
    if (best < 0) {
        magnet_reset(m);
        return;
    }
    {
        const mag_rect *t = &r[best];
        float tx = (t->left + t->right) * 0.5f - (float)px;
        float ty = (t->top + t->bottom) * 0.5f - (float)py;
        float len = sqrtf(tx * tx + ty * ty);
        float v = PULL_SPEED * assist * magnet_weight(t) * (1.0f - best_d / (float)MAG_REACH_PX);
        float step = v * dt;
        if (len <= 0.0f) return;
        if (step > best_d + 1.0f) step = best_d + 1.0f;   /* never past the edge */
        m->cx += tx / len * step;
        m->cy += ty / len * step;
        ix = (int)m->cx;
        iy = (int)m->cy;
        m->cx -= (float)ix;
        m->cy -= (float)iy;
        *pdx = ix;
        *pdy = iy;
    }
}

int magnet_settle(const mag_rect *r, int n, int px, int py, int *tx, int *ty)
{
    int i, best = -1;
    float best_d = 0.0f;
    if (magnet_hit(r, n, px, py) >= 0) return -1;
    for (i = 0; i < n; i++) {
        float d;
        if (magnet_weight(&r[i]) <= 0.0f) continue;
        d = gap(&r[i], px, py);
        if (d > (float)MAG_SETTLE_PX) continue;
        if (best < 0 || d < best_d) { best = i; best_d = d; }
    }
    if (best < 0) return -1;
    *tx = (r[best].left + r[best].right) / 2;
    *ty = (r[best].top + r[best].bottom) / 2;
    return best;
}
