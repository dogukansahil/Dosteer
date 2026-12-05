/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Controls guide: a large centred panel with a simple drawing of a generic
 * controller and, left and right of it, what every button does. Layered,
 * click-through, never takes focus. The bitmap is painted once per show;
 * the fade only changes the global alpha passed to UpdateLayeredWindow.
 *
 * The controller is an original, deliberately plain shape built from a few
 * bezier curves. Buttons are drawn and named by position only: chips with
 * "lt", "lb", "back" and so on, the four-dot diamond for the face buttons, a
 * plus shape for the d-pad and circles for the sticks. No maker letters,
 * symbols, colours or logos.
 */
#include "platform/win32/ui_internal.h"
#include <math.h>
#include <string.h>

/* Not in ui_gdip.h; both are exported by every gdiplus.dll. */
__declspec(dllimport) GpStatus WINAPI GdipAddPathBezier(GpPath *path, REAL x1, REAL y1, REAL x2, REAL y2,
                                                       REAL x3, REAL y3, REAL x4, REAL y4);
__declspec(dllimport) GpStatus WINAPI GdipDrawBezier(GpGraphics *g, GpPen *pen, REAL x1, REAL y1, REAL x2,
                                                    REAL y2, REAL x3, REAL y3, REAL x4, REAL y4);

#define GUIDE_CLASS  L"DosteerOverlayGuide"
#define TIMER_ID     1
#define TIMER_MS    15
#define GUIDE_FADE_IN  150
#define GUIDE_FADE_OUT 150

/* Design size at scale 1; the whole panel scales uniformly to fit. */
#define G_W          1380.0f
#define G_PAD          44.0f
#define G_HEAD_H       82.0f   /* title and subtitle */
#define G_HEAD_GAP     18.0f
#define G_BODY_H      520.0f   /* controller and label columns */
#define G_FOOT_GAP     22.0f
#define G_FOOT_H       44.0f
#define G_BOTTOM       30.0f
#define G_H          (G_PAD + G_HEAD_H + G_HEAD_GAP + G_BODY_H + G_FOOT_GAP + G_FOOT_H + G_BOTTOM)
#define G_COL_W       280.0f   /* label column */
#define G_COL_GAP      26.0f   /* column to controller area */
#define G_GLYPH_W      58.0f   /* glyph box beside a label */
#define G_GLYPH_GAP    14.0f
#define G_ROW_H        58.0f   /* rows with a second line */
#define G_ROW_H1       46.0f   /* rows of a block where no row has one */
#define G_BLOCK_GAP    10.0f
#define G_MAIN_PX      20.0f
#define G_MORE_PX      15.0f
#define G_TITLE_PX     32.0f
#define G_SUB_PX       18.0f
#define G_FOOT_PX      17.0f
#define G_CHIP_PX      16.0f
#define G_CHIP_H       26.0f
#define G_UNITS_W     462.0f   /* controller drawing width in its own units */

#define G_FIT_W        0.80f   /* most of the work area the panel may take */
#define G_FIT_H        0.90f

enum { GL_CHIP, GL_FACE, GL_DPAD, GL_STICK };

typedef struct {
    int   btn[4];
    int   nbtn;
    float aux, auy;          /* anchor in controller units (left side negative x) */
    int   elbow;             /* leader: across, then straight down to the anchor */
    float rowy;              /* where the labels would like to sit, controller units */
} guide_block_def;

static const guide_block_def left_defs[] = {
    { { PAD_LT }, 1, -182.0f, -118.0f, 0, -150.0f },
    { { PAD_LB }, 1, -200.0f, -72.0f, 0, -104.0f },
    { { PAD_BACK }, 1, -34.0f, -40.0f, 1, -58.0f },
    { { PAD_LSTICK }, 1, -152.0f, -14.0f, 0, -10.0f },
    { { PAD_UP, PAD_LEFT, PAD_RIGHT, PAD_DOWN }, 4, -96.0f, 34.0f, 0, 40.0f },
};
static const guide_block_def right_defs[] = {
    { { PAD_RT }, 1, 182.0f, -118.0f, 0, -150.0f },
    { { PAD_RB }, 1, 200.0f, -72.0f, 0, -104.0f },
    { { PAD_START }, 1, 34.0f, -40.0f, 1, -58.0f },
    { { PAD_NORTH, PAD_WEST, PAD_EAST, PAD_SOUTH }, 4, 156.0f, -14.0f, 0, -14.0f },
    { { PAD_RSTICK }, 1, 87.0f, 53.0f, 0, 60.0f },
};
#define NDEFS 5

typedef struct {
    int   btn[4];
    int   nrows;
    int   elbow;
    float pitch;             /* row height, panel px */
    float top;               /* first row top, panel px */
    float want;              /* preferred centre y, panel px */
    float ax, ay;            /* anchor, panel px */
} guide_block;

static HWND       guide_hwnd;
static ui_canvas  guide_cv;
static DWORD      guide_t0;
static int        guide_state;      /* 0 hidden, 1 shown or fading in, 2 fading out */
static int        guide_x, guide_y, guide_n;
static HMONITOR   guide_mon;
static float      guide_scale;
static guide_item guide_items[PAD_BUTTON_COUNT];

/* ---- Helpers ---------------------------------------------------------------- */

static const wchar_t *button_name(int b)
{
    switch (b) {
    case PAD_LB:     return L"lb";
    case PAD_RB:     return L"rb";
    case PAD_LT:     return L"lt";
    case PAD_RT:     return L"rt";
    case PAD_BACK:   return L"back";
    case PAD_START:  return L"start";
    default:         return L"";
    }
}

static int glyph_kind(int b)
{
    switch (b) {
    case PAD_SOUTH: case PAD_EAST: case PAD_WEST: case PAD_NORTH: return GL_FACE;
    case PAD_UP: case PAD_DOWN: case PAD_LEFT: case PAD_RIGHT:    return GL_DPAD;
    case PAD_LSTICK: case PAD_RSTICK:                             return GL_STICK;
    default:                                                      return GL_CHIP;
    }
}

static const guide_item *find_item(const guide_item *items, int n, int b)
{
    int i;
    for (i = 0; i < n; i++)
        if (items[i].button == b && (items[i].main[0] || items[i].more[0])) return &items[i];
    return NULL;
}

/* Uniform scale that fits the design into the work area. */
static float fit_scale(float s, int work_w, int work_h)
{
    float se = s;
    if (work_w > 0 && G_W * se > G_FIT_W * (float)work_w) se = G_FIT_W * (float)work_w / G_W;
    if (work_h > 0 && G_H * se > G_FIT_H * (float)work_h) se = G_FIT_H * (float)work_h / G_H;
    if (se < 0.3f) se = 0.3f;
    return se;
}

void guide_layout_size(float s, int work_w, int work_h, int *w, int *h)
{
    float se = fit_scale(s, work_w, work_h);
    *w = (int)ceilf(G_W * se) + 1;
    *h = (int)ceilf(G_H * se) + 1;
}

static GpPen *make_pen(float width, ARGB c)
{
    GpPen *pen = NULL;
    if (GdipCreatePen1(c, width, GP_UNIT_WORLD, &pen) != GP_OK) return NULL;
    GdipSetPenStartCap(pen, GP_CAP_ROUND);
    GdipSetPenEndCap(pen, GP_CAP_ROUND);
    GdipSetPenLineJoin(pen, GP_JOIN_ROUND);
    return pen;
}

static float chip_width(const wchar_t *name, float s)
{
    return ui_text_width(NULL, name, -1, G_CHIP_PX * s, UI_W_SEMIBOLD) + 20.0f * s;
}

static void chip(GpGraphics *g, const wchar_t *name, float cx, float cy, float s)
{
    float w = chip_width(name, s), h = G_CHIP_H * s;
    ui_fill_round(g, cx - w / 2, cy - h / 2, w, h, h / 2, ui_argb(255, UI_C_RAISED));
    ui_stroke_round(g, cx - w / 2 + 0.5f, cy - h / 2 + 0.5f, w - 1, h - 1, h / 2, 1.0f, ui_argb(26, 0xFFFFFF));
    ui_text(g, name, -1, cx - w / 2, cy - h / 2, w, h, G_CHIP_PX * s, UI_W_SEMIBOLD,
            ui_argb(255, UI_C_TEXT), UI_AL_CENTER, 0);
}

/* A small plus shape with one arm lit (as in the layer hint). */
static void dpad_glyph(GpGraphics *g, float cx, float cy, float size, int dir, float s)
{
    float t = size / 3.0f, r = 2.5f * s, hs = size / 2;
    ARGB base = ui_argb(255, 0x505661), on = ui_argb(255, UI_C_ACCENT2);
    ui_fill_round(g, cx - hs, cy - t / 2, size, t, r, base);
    ui_fill_round(g, cx - t / 2, cy - hs, t, size, r, base);
    switch (dir) {
    case PAD_UP:    ui_fill_round(g, cx - t / 2, cy - hs, t, hs, r, on); break;
    case PAD_DOWN:  ui_fill_round(g, cx - t / 2, cy, t, hs, r, on); break;
    case PAD_LEFT:  ui_fill_round(g, cx - hs, cy - t / 2, hs, t, r, on); break;
    case PAD_RIGHT: ui_fill_round(g, cx, cy - t / 2, hs, t, r, on); break;
    default: break;
    }
}

static void stick_glyph(GpGraphics *g, float cx, float cy, float s)
{
    ui_stroke_circle(g, cx, cy, 13.0f * s, 1.5f * s, ui_argb(255, UI_C_FAINT));
    ui_fill_circle(g, cx, cy, 7.5f * s, ui_argb(255, UI_C_ACCENT2));
}

static void glyph(GpGraphics *g, int b, float cx, float cy, float s)
{
    switch (glyph_kind(b)) {
    case GL_FACE: {
        int face = b == PAD_NORTH ? 0 : b == PAD_EAST ? 1 : b == PAD_SOUTH ? 2 : 3;
        ui_face_glyph(g, cx, cy, 14.0f * s, face, ui_argb(255, UI_C_ACCENT2), ui_argb(255, UI_C_FAINT));
        break;
    }
    case GL_DPAD:  dpad_glyph(g, cx, cy, 26.0f * s, b, s); break;
    case GL_STICK: stick_glyph(g, cx, cy, s); break;
    default:       chip(g, button_name(b), cx, cy, s); break;
    }
}

/* ---- Controller drawing ----------------------------------------------------- */

typedef struct { float cx, cy, u; } ctl_xf;

static float CX(const ctl_xf *t, float x) { return t->cx + x * t->u; }
static float CY(const ctl_xf *t, float y) { return t->cy + y * t->u; }

/* Right half of the body outline from the top centre to the bottom centre,
 * as cubic segments (control, control, end); the left half is its mirror. */
static const float body_half[6][6] = {
    {  40, -62,   82, -82,  126, -86 },
    { 166, -90,  198, -72,  208, -30 },
    { 220,  16,  228,  86,  206, 124 },
    { 190, 152,  150, 156,  128, 132 },
    { 110, 112,  104,  86,   76,  80 },
    {  50,  74,   22,  72,    0,  72 },
};
#define BODY_TOP_Y (-62.0f)

static GpPath *body_path(const ctl_xf *t)
{
    GpPath *p = NULL;
    float x = 0, y = BODY_TOP_Y;
    int i;
    if (GdipCreatePath(GP_FILL_WINDING, &p) != GP_OK) return NULL;
    for (i = 0; i < 6; i++) {
        const float *k = body_half[i];
        GdipAddPathBezier(p, CX(t, x), CY(t, y), CX(t, k[0]), CY(t, k[1]), CX(t, k[2]), CY(t, k[3]),
                          CX(t, k[4]), CY(t, k[5]));
        x = k[4]; y = k[5];
    }
    /* back up the left side: reversed, mirrored segments */
    for (i = 5; i >= 0; i--) {
        const float *k = body_half[i];
        float ex = i > 0 ? body_half[i - 1][4] : 0, ey = i > 0 ? body_half[i - 1][5] : BODY_TOP_Y;
        GdipAddPathBezier(p, CX(t, -k[4]), CY(t, k[5]), CX(t, -k[2]), CY(t, k[3]), CX(t, -k[0]), CY(t, k[1]),
                          CX(t, -ex), CY(t, ey));
    }
    GdipClosePathFigure(p);
    return p;
}

static void draw_controller(GpGraphics *g, const ctl_xf *t, float s)
{
    GpPath *p;
    GpPen *pen;
    GpBrush *b = NULL;
    GpRectF r;
    float u = t->u;
    int side, i;
    ARGB part = ui_argb(255, 0x3A3F48), part_hi = ui_argb(36, 0xFFFFFF);

    /* triggers and shoulder bars sit behind the body */
    for (side = -1; side <= 1; side += 2) {
        float x0 = side < 0 ? -182.0f : 118.0f;
        ui_fill_round(g, CX(t, x0), CY(t, -134), 64 * u, 54 * u, 22 * u, ui_argb(255, 0x2A2E35));
        ui_stroke_round(g, CX(t, x0) + 0.5f, CY(t, -134) + 0.5f, 64 * u - 1, 54 * u - 1, 22 * u, 1.0f, part_hi);
        pen = make_pen(16 * u, ui_argb(255, 0x434852));
        if (pen) {
            float sx = (float)side;
            GdipDrawBezier(g, pen, CX(t, sx * 104), CY(t, -92), CX(t, sx * 150), CY(t, -102),
                           CX(t, sx * 192), CY(t, -92), CX(t, sx * 206), CY(t, -56));
            GdipDeletePen(pen);
        }
    }

    p = body_path(t);
    if (p) {
        r.X = CX(t, -230); r.Y = CY(t, -100); r.Width = 460 * u; r.Height = 260 * u;
        if (GdipCreateLineBrushFromRectWithAngle(&r, 0xFF30343Bu, 0xFF1B1E23u, 90.0f, TRUE, 0, &b) == GP_OK) {
            GdipFillPath(g, b, p);
            GdipDeleteBrush(b);
        }
        pen = make_pen(1.2f * s, ui_argb(52, 0xFFFFFF));
        if (pen) { GdipDrawPath(g, pen, p); GdipDeletePen(pen); }
        GdipDeletePath(p);
    }

    /* sticks: a recessed well and a cap */
    for (side = -1; side <= 1; side += 2) {
        float x = side < 0 ? -118.0f : 68.0f, y = side < 0 ? -14.0f : 34.0f;
        ui_fill_circle(g, CX(t, x), CY(t, y), 34 * u, ui_argb(255, 0x15171B));
        ui_fill_circle(g, CX(t, x), CY(t, y), 25 * u, part);
        ui_stroke_circle(g, CX(t, x), CY(t, y), 25 * u, 1.0f, part_hi);
        ui_stroke_circle(g, CX(t, x), CY(t, y), 15 * u, 1.2f * s, ui_argb(255, 0x2C3037));
    }

    /* d-pad */
    {
        float cx = CX(t, -68), cy = CY(t, 34), a = 27 * u, w = 17 * u;
        ui_fill_round(g, cx - a, cy - w / 2, a * 2, w, 4 * u, part);
        ui_fill_round(g, cx - w / 2, cy - a, w, a * 2, 4 * u, part);
        ui_fill_circle(g, cx, cy, 4 * u, ui_argb(255, 0x2C3037));
    }

    /* face buttons: four plain circles */
    {
        static const float dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
        for (i = 0; i < 4; i++) {
            float x = CX(t, 118 + dx[i] * 25), y = CY(t, -14 + dy[i] * 25);
            ui_fill_circle(g, x, y, 12 * u, part);
            ui_stroke_circle(g, x, y, 12 * u, 1.0f, part_hi);
        }
    }

    /* back and start: small pills */
    for (side = -1; side <= 1; side += 2) {
        float x = (float)side * 34.0f;
        ui_fill_round(g, CX(t, x - 13), CY(t, -40), 26 * u, 12 * u, 6 * u, part);
    }
}

/* ---- Layout ----------------------------------------------------------------- */

/* Places blocks top to bottom near their anchors without overlapping and
 * inside [lo, hi]. Blocks come sorted by anchor y. */
static void place_blocks(guide_block *bl, int n, float gap, float lo, float hi)
{
    int i;
    for (i = 0; i < n; i++) {
        float h = (float)bl[i].nrows * bl[i].pitch;
        float top = bl[i].want - h / 2;
        if (i > 0) {
            float prev = bl[i - 1].top + (float)bl[i - 1].nrows * bl[i - 1].pitch + gap;
            if (top < prev) top = prev;
        }
        if (top < lo) top = lo;
        bl[i].top = top;
    }
    for (i = n - 1; i >= 0; i--) {
        float h = (float)bl[i].nrows * bl[i].pitch;
        float limit = i == n - 1 ? hi : bl[i + 1].top - gap;
        if (bl[i].top + h > limit) bl[i].top = limit - h;
    }
    /* still too tall: pack from the top */
    if (n && bl[0].top < lo) {
        float y = lo;
        for (i = 0; i < n; i++) { bl[i].top = y; y += (float)bl[i].nrows * bl[i].pitch + gap; }
    }
}

static int make_blocks(const guide_block_def *defs, const guide_item *items, int n, const ctl_xf *t,
                       float s, guide_block *out)
{
    int i, k, nb = 0;
    for (i = 0; i < NDEFS; i++) {
        guide_block *b = &out[nb];
        int two = 0;
        memset(b, 0, sizeof *b);
        for (k = 0; k < defs[i].nbtn; k++) {
            const guide_item *it = find_item(items, n, defs[i].btn[k]);
            if (!it) continue;
            b->btn[b->nrows++] = defs[i].btn[k];
            if (it->more[0]) two = 1;
        }
        if (!b->nrows) continue;
        b->pitch = (two ? G_ROW_H : G_ROW_H1) * s;
        b->elbow = defs[i].elbow;
        b->ax = CX(t, defs[i].aux);
        b->ay = CY(t, defs[i].auy);
        b->want = CY(t, defs[i].rowy);
        nb++;
    }
    return nb;
}

/* ---- Paint ------------------------------------------------------------------ */

static void paint_row(GpGraphics *g, const guide_item *it, int btn, int right, float colx, float cy, float s)
{
    wchar_t mainw[GUIDE_LABEL_MAX], morew[GUIDE_LABEL_MAX];
    float gw = G_GLYPH_W * s, gap = G_GLYPH_GAP * s, colw = G_COL_W * s;
    float tw = colw - gw - gap, tx, gx;
    float mh = 28.0f * s, oh = 22.0f * s;
    int al = right ? UI_AL_LEFT : UI_AL_RIGHT;

    if (right) { gx = colx + gw / 2; tx = colx + gw + gap; }
    else       { gx = colx + colw - gw / 2; tx = colx; }
    glyph(g, btn, gx, cy, s);

    ui_utf8_to_w(it->main, mainw, GUIDE_LABEL_MAX);
    ui_utf8_to_w(it->more, morew, GUIDE_LABEL_MAX);
    if (morew[0]) {
        ui_text(g, mainw, -1, tx, cy - mh + 2.0f * s, tw, mh, G_MAIN_PX * s, UI_W_SEMIBOLD,
                ui_argb(255, UI_C_TEXT), al, 0);
        ui_text(g, morew, -1, tx, cy + 2.0f * s, tw, oh, G_MORE_PX * s, UI_W_REGULAR,
                ui_argb(255, UI_C_MUTED), al, 0);
    } else {
        ui_text(g, mainw, -1, tx, cy - mh / 2, tw, mh, G_MAIN_PX * s, UI_W_SEMIBOLD,
                ui_argb(255, UI_C_TEXT), al, 0);
    }
}

static void paint_side(GpGraphics *g, const guide_item *items, int n, guide_block *bl, int nb, int right,
                       float colx, float s)
{
    float colw = G_COL_W * s;
    float edge = right ? colx : colx + colw;          /* column edge facing the controller */
    float dir = right ? -1.0f : 1.0f;                 /* towards the controller */
    float bx = edge + dir * 12.0f * s;                /* bracket / leader start */
    ARGB line = ui_argb(80, 0xC9D1DC), dot = ui_argb(255, UI_C_ACCENT2);
    float lw = 1.3f * s;
    int i, k;

    for (i = 0; i < nb; i++) {
        const guide_block *b = &bl[i];
        float y0 = b->top + b->pitch / 2, y1 = b->top + ((float)b->nrows - 0.5f) * b->pitch;
        float my = (y0 + y1) / 2;
        for (k = 0; k < b->nrows; k++) {
            float cy = b->top + ((float)k + 0.5f) * b->pitch;
            const guide_item *it = find_item(items, n, b->btn[k]);
            if (it) paint_row(g, it, b->btn[k], right, colx, cy, s);
        }
        if (b->nrows > 1) {
            /* bracket: short ticks from each row into one vertical line */
            float tx0 = edge + dir * 2.0f * s;
            GpPointF pts[4];
            for (k = 0; k < b->nrows; k++) {
                float cy = b->top + ((float)k + 0.5f) * b->pitch;
                ui_line(g, tx0, cy, bx, cy, lw, line);
            }
            ui_line(g, bx, y0, bx, y1, lw, line);
            pts[0].X = bx;                       pts[0].Y = my;
            pts[1].X = bx + dir * 14.0f * s;     pts[1].Y = my;
            pts[2].X = b->ax;                    pts[2].Y = b->ay;
            ui_polyline(g, pts, 3, lw, line);
        } else if (b->elbow) {
            GpPointF pts[3];
            pts[0].X = edge + dir * 2.0f * s;    pts[0].Y = my;
            pts[1].X = b->ax;                    pts[1].Y = my;
            pts[2].X = b->ax;                    pts[2].Y = b->ay;
            ui_polyline(g, pts, 3, lw, line);
        } else {
            GpPointF pts[3];
            pts[0].X = edge + dir * 2.0f * s;    pts[0].Y = my;
            pts[1].X = bx + dir * 14.0f * s;     pts[1].Y = my;
            pts[2].X = b->ax;                    pts[2].Y = b->ay;
            ui_polyline(g, pts, 3, lw, line);
        }
        ui_fill_circle(g, b->ax, b->ay, 6.5f * s, ui_argb(70, UI_C_ACCENT2));
        ui_fill_circle(g, b->ax, b->ay, 3.5f * s, dot);
    }
}

static void paint_footer(GpGraphics *g, float w, float cy, float s)
{
    /* "Hold [lb] [lt] [rt] or [back] to see more  (dot)  Press any button to close" */
    static const struct { const wchar_t *t; int is_chip; } seg[] = {
        { L"Hold", 0 }, { L"lb", 1 }, { L"lt", 1 }, { L"rt", 1 }, { L"or", 0 }, { L"back", 1 },
        { L"to see more", 0 }, { L"\x00B7", 0 }, { L"Press any button to close", 0 },
    };
    float px = G_FOOT_PX * s, sp = 9.0f * s, wide = 22.0f * s;
    float widths[8], total = 0, x;
    int i, ns = (int)(sizeof seg / sizeof seg[0]);
    for (i = 0; i < ns; i++) {
        widths[i] = seg[i].is_chip ? chip_width(seg[i].t, s)
                                   : ui_text_width(NULL, seg[i].t, -1, px, UI_W_REGULAR);
        total += widths[i] + (i < ns - 1 ? (i == 5 || i == 6 ? wide : sp) : 0);
    }
    x = (w - total) / 2;
    for (i = 0; i < ns; i++) {
        if (seg[i].is_chip) chip(g, seg[i].t, x + widths[i] / 2, cy, s);
        else ui_text(g, seg[i].t, -1, x, cy - 15.0f * s, widths[i] + 4.0f * s, 30.0f * s, px, UI_W_REGULAR,
                     ui_argb(255, UI_C_MUTED), UI_AL_LEFT, 0);
        x += widths[i] + (i == 5 || i == 6 ? wide : sp);
    }
}

void guide_paint(ui_canvas *c, const guide_item *items, int n, float s, int work_w, int work_h)
{
    GpGraphics *g = c->g;
    float se = fit_scale(s, work_w, work_h);
    float w = G_W * se, h = G_H * se, pad = G_PAD * se;
    float body_top = pad + (G_HEAD_H + G_HEAD_GAP) * se, body_h = G_BODY_H * se;
    float area_x0 = pad + (G_COL_W + G_COL_GAP) * se, area_x1 = w - pad - (G_COL_W + G_COL_GAP) * se;
    float foot_y;
    ctl_xf t;
    guide_block lb[NDEFS], rb[NDEFS];
    int nl, nr;

    if (n > PAD_BUTTON_COUNT) n = PAD_BUTTON_COUNT;
    if (n < 0 || !items) n = 0;

    /* A panel this large would show a busy window through it: nearly opaque
     * underlay first, then the usual panel (border and tone) on top. */
    ui_fill_round(g, 0, 0, (float)c->w - 1.0f, (float)c->h - 1.0f, 26.0f * se, ui_argb(200, UI_C_PANEL));
    ui_panel(g, 0, 0, (float)c->w - 1.0f, (float)c->h - 1.0f, 26.0f * se, se);

    /* title */
    ui_text(g, L"Controls", -1, pad, pad, w - pad * 2, 42.0f * se, G_TITLE_PX * se, UI_W_BOLD,
            ui_argb(255, UI_C_TEXT), UI_AL_CENTER, 0);
    ui_text(g, L"Shoulders click like a mouse, triggers change tabs, the d-pad works like the arrow keys", -1, pad, pad + 44.0f * se, w - pad * 2,
            28.0f * se, G_SUB_PX * se, UI_W_REGULAR, ui_argb(255, UI_C_MUTED), UI_AL_CENTER, 0);

    /* controller, vertically centred on its own bounds (-140 .. 156 units) */
    t.u = (area_x1 - area_x0) / G_UNITS_W;
    t.cx = w / 2;
    t.cy = body_top + body_h / 2 - 8.0f * t.u;
    draw_controller(g, &t, se);

    nl = make_blocks(left_defs, items, n, &t, se, lb);
    nr = make_blocks(right_defs, items, n, &t, se, rb);
    place_blocks(lb, nl, G_BLOCK_GAP * se, body_top, body_top + body_h);
    place_blocks(rb, nr, G_BLOCK_GAP * se, body_top, body_top + body_h);
    paint_side(g, items, n, lb, nl, 0, pad, se);
    paint_side(g, items, n, rb, nr, 1, w - pad - G_COL_W * se, se);

    /* footer */
    foot_y = body_top + body_h + G_FOOT_GAP * se;
    ui_line(g, pad, foot_y, w - pad, foot_y, 1.0f, ui_argb(30, 0xFFFFFF));
    paint_footer(g, w, foot_y + (h - foot_y) / 2 - 2.0f * se, se);
}

/* ---- Window ------------------------------------------------------------------ */

static int guide_alpha(DWORD now)
{
    int t = (int)(now - guide_t0);
    if (guide_state == 2) {
        if (t >= GUIDE_FADE_OUT) return -1;
        return 255 - 255 * t / GUIDE_FADE_OUT;
    }
    if (t >= GUIDE_FADE_IN) return 255;
    return 255 * t / GUIDE_FADE_IN;
}

static LRESULT CALLBACK guide_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_TIMER && wp == TIMER_ID) {
        int a = guide_alpha(GetTickCount());
        if (a < 0) {
            KillTimer(h, TIMER_ID);
            ShowWindow(h, SW_HIDE);
            guide_state = 0;
        } else {
            ui_present(h, &guide_cv, guide_x, guide_y, a);
            if (a >= 255 && guide_state == 1) KillTimer(h, TIMER_ID);
        }
        return 0;
    }
    return ui_overlay_defproc(h, m, wp, lp);
}

void guide_show(const guide_item *items, int n)
{
    HMONITOR mon;
    RECT wa;
    float s;
    int w, h, ww, wh;

    if (!guide_hwnd) return;
    if (!items || n < 0) n = 0;
    if (n > PAD_BUTTON_COUNT) n = PAD_BUTTON_COUNT;

    mon = ui_foreground_monitor();
    s = ui_monitor_scale(mon);
    if (guide_state != 0 && mon == guide_mon && s == guide_scale && n == guide_n &&
        (n == 0 || memcmp(guide_items, items, (size_t)n * sizeof *items) == 0)) {
        if (guide_state == 2) {              /* shown again while fading out */
            int a = guide_alpha(GetTickCount());
            if (a < 0) a = 0;
            guide_state = 1;
            guide_t0 = GetTickCount() - (DWORD)(GUIDE_FADE_IN * a / 255);
            SetTimer(guide_hwnd, TIMER_ID, TIMER_MS, NULL);
        }
        return;
    }

    ui_work_area(mon, &wa);
    ww = wa.right - wa.left;
    wh = wa.bottom - wa.top;
    guide_layout_size(s, ww, wh, &w, &h);
    if (!ui_canvas_init(&guide_cv, w, h)) return;
    ui_canvas_clear(&guide_cv);
    guide_paint(&guide_cv, items, n, s, ww, wh);

    guide_mon = mon;
    guide_scale = s;
    guide_n = n;
    if (n) memcpy(guide_items, items, (size_t)n * sizeof *items);
    guide_x = wa.left + (ww - w) / 2;
    guide_y = wa.top + (wh - h) / 2;

    if (guide_state == 0) {
        guide_t0 = GetTickCount();
        guide_state = 1;
        ui_present(guide_hwnd, &guide_cv, guide_x, guide_y, 0);
    } else {
        if (guide_state == 2) {              /* new content while fading out: fade back in from here */
            int a = guide_alpha(GetTickCount());
            if (a < 0) a = 0;
            guide_state = 1;
            guide_t0 = GetTickCount() - (DWORD)(GUIDE_FADE_IN * a / 255);
        }
        ui_present(guide_hwnd, &guide_cv, guide_x, guide_y, guide_alpha(GetTickCount()));
    }
    ui_show_topmost(guide_hwnd);
    SetTimer(guide_hwnd, TIMER_ID, TIMER_MS, NULL);
}

void guide_hide(void)
{
    if (!guide_hwnd || guide_state != 1) return;
    {
        /* start the fade out from the current alpha */
        int a = guide_alpha(GetTickCount());
        guide_state = 2;
        guide_t0 = GetTickCount() - (DWORD)(GUIDE_FADE_OUT * (255 - a) / 255);
    }
    SetTimer(guide_hwnd, TIMER_ID, TIMER_MS, NULL);
}

int guide_visible(void)
{
    return guide_state == 1;
}

int ui_guide_init(void)
{
    if (!ui_register(GUIDE_CLASS, guide_proc)) return 0;
    guide_hwnd = ui_create_overlay(GUIDE_CLASS);
    return guide_hwnd != NULL;
}

void ui_guide_shutdown(void)
{
    if (guide_hwnd) DestroyWindow(guide_hwnd);
    guide_hwnd = NULL;
    guide_state = 0;
    ui_canvas_free(&guide_cv);
}
