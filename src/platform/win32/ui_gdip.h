/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Minimal declarations for the GDI+ flat API. gdiplus.dll ships with every
 * supported Windows version, but the SDK only has C++ headers for it, so the
 * few functions the overlays use are declared here for plain C.
 */
#ifndef UI_GDIP_H
#define UI_GDIP_H

#include <windows.h>

typedef int   GpStatus;
typedef float REAL;
typedef DWORD ARGB;

typedef void GpGraphics;
typedef void GpImage;
typedef void GpBitmap;
typedef void GpPen;
typedef void GpBrush;
typedef void GpPath;
typedef void GpFont;
typedef void GpFontFamily;
typedef void GpFontCollection;
typedef void GpStringFormat;

typedef struct { REAL X, Y; } GpPointF;
typedef struct { REAL X, Y, Width, Height; } GpRectF;

typedef struct {
    UINT32 GdiplusVersion;
    void  *DebugEventCallback;
    BOOL   SuppressBackgroundThread;
    BOOL   SuppressExternalCodecs;
} GdiplusStartupInput;

#define GP_OK 0

#define GP_PIXEL_32BPP_ARGB  0x0026200A
#define GP_PIXEL_32BPP_PARGB 0x000E200B

#define GP_SMOOTH_ANTIALIAS   4
#define GP_PIXOFF_HALF        4
#define GP_COMPOSITE_DEFAULT  0   /* plain sRGB blending, same as the DWM compositor */
#define GP_INTERP_HIGHQ_BICUBIC 7
#define GP_TEXT_ANTIALIAS_GRID 3   /* grayscale, hinted: safe on alpha surfaces */
#define GP_TEXT_ANTIALIAS      4
#define GP_TEXT_CLEARTYPE_GRID 5
#define GP_UNIT_WORLD   0
#define GP_UNIT_PIXEL   2
#define GP_FILL_ALTERNATE 0
#define GP_FILL_WINDING   1
#define GP_FONT_REGULAR 0
#define GP_FONT_BOLD    1
#define GP_CAP_ROUND    2
#define GP_JOIN_ROUND   2

#define GP_ALIGN_NEAR   0
#define GP_ALIGN_CENTER 1
#define GP_ALIGN_FAR    2
#define GP_TRIM_ELLIPSIS_CHAR 3
#define GP_SFF_NOWRAP     0x00001000
#define GP_SFF_NOCLIP     0x00004000
#define GP_SFF_MEASURE_TRAILING 0x00000800

#define GPAPI __declspec(dllimport) GpStatus WINAPI

GPAPI GdiplusStartup(ULONG_PTR *token, const GdiplusStartupInput *input, void *output);
__declspec(dllimport) void WINAPI GdiplusShutdown(ULONG_PTR token);

GPAPI GdipCreateBitmapFromScan0(INT w, INT h, INT stride, INT format, BYTE *scan0, GpBitmap **bmp);
GPAPI GdipDisposeImage(GpImage *img);
GPAPI GdipGetImageGraphicsContext(GpImage *img, GpGraphics **g);
GPAPI GdipCreateFromHDC(HDC dc, GpGraphics **g);
GPAPI GdipDeleteGraphics(GpGraphics *g);
GPAPI GdipFlush(GpGraphics *g, INT intention);
GPAPI GdipGraphicsClear(GpGraphics *g, ARGB color);
GPAPI GdipSetSmoothingMode(GpGraphics *g, INT mode);
GPAPI GdipSetPixelOffsetMode(GpGraphics *g, INT mode);
GPAPI GdipSetCompositingQuality(GpGraphics *g, INT q);
GPAPI GdipSetInterpolationMode(GpGraphics *g, INT mode);
GPAPI GdipSetTextRenderingHint(GpGraphics *g, INT hint);
GPAPI GdipDrawImageRectI(GpGraphics *g, GpImage *img, INT x, INT y, INT w, INT h);

GPAPI GdipCreatePen1(ARGB color, REAL width, INT unit, GpPen **pen);
GPAPI GdipDeletePen(GpPen *pen);
GPAPI GdipSetPenStartCap(GpPen *pen, INT cap);
GPAPI GdipSetPenEndCap(GpPen *pen, INT cap);
GPAPI GdipSetPenLineJoin(GpPen *pen, INT join);

GPAPI GdipCreateSolidFill(ARGB color, GpBrush **brush);
GPAPI GdipCreateLineBrushFromRectWithAngle(const GpRectF *rect, ARGB c1, ARGB c2, REAL angle,
                                           BOOL scalable, INT wrap, GpBrush **brush);
GPAPI GdipDeleteBrush(GpBrush *brush);

GPAPI GdipDrawLine(GpGraphics *g, GpPen *pen, REAL x1, REAL y1, REAL x2, REAL y2);
GPAPI GdipDrawLines(GpGraphics *g, GpPen *pen, const GpPointF *pts, INT count);
GPAPI GdipFillRectangle(GpGraphics *g, GpBrush *brush, REAL x, REAL y, REAL w, REAL h);
GPAPI GdipFillEllipse(GpGraphics *g, GpBrush *brush, REAL x, REAL y, REAL w, REAL h);
GPAPI GdipDrawEllipse(GpGraphics *g, GpPen *pen, REAL x, REAL y, REAL w, REAL h);
GPAPI GdipFillPolygon(GpGraphics *g, GpBrush *brush, const GpPointF *pts, INT count, INT fill);

GPAPI GdipCreatePath(INT fill, GpPath **path);
GPAPI GdipDeletePath(GpPath *path);
GPAPI GdipAddPathArc(GpPath *path, REAL x, REAL y, REAL w, REAL h, REAL start, REAL sweep);
GPAPI GdipAddPathLine(GpPath *path, REAL x1, REAL y1, REAL x2, REAL y2);
GPAPI GdipClosePathFigure(GpPath *path);
GPAPI GdipFillPath(GpGraphics *g, GpBrush *brush, GpPath *path);
GPAPI GdipDrawPath(GpGraphics *g, GpPen *pen, GpPath *path);

GPAPI GdipCreateFontFamilyFromName(const WCHAR *name, GpFontCollection *coll, GpFontFamily **family);
GPAPI GdipGetGenericFontFamilySansSerif(GpFontFamily **family);
GPAPI GdipDeleteFontFamily(GpFontFamily *family);
GPAPI GdipCreateFont(const GpFontFamily *family, REAL em, INT style, INT unit, GpFont **font);
GPAPI GdipDeleteFont(GpFont *font);

GPAPI GdipCreateStringFormat(INT flags, LANGID lang, GpStringFormat **format);
GPAPI GdipDeleteStringFormat(GpStringFormat *format);
GPAPI GdipSetStringFormatAlign(GpStringFormat *format, INT align);
GPAPI GdipSetStringFormatLineAlign(GpStringFormat *format, INT align);
GPAPI GdipSetStringFormatTrimming(GpStringFormat *format, INT trimming);
GPAPI GdipDrawString(GpGraphics *g, const WCHAR *text, INT length, const GpFont *font,
                     const GpRectF *layout, const GpStringFormat *format, const GpBrush *brush);
GPAPI GdipMeasureString(GpGraphics *g, const WCHAR *text, INT length, const GpFont *font,
                        const GpRectF *layout, const GpStringFormat *format, GpRectF *bounds,
                        INT *fitted, INT *lines);

GPAPI GdipSaveImageToFile(GpImage *img, const WCHAR *file, const CLSID *encoder, const void *params);

#undef GPAPI

#endif
