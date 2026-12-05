/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * mkicon: draws the application icon procedurally and writes a
 * multi-resolution .ico file (BMP DIB entries, 32-bit BGRA). The artwork is
 * pure geometry from icon_art.h, so it is original to the project and
 * carries no third-party rights. C runtime only.
 *
 * Usage: mkicon <output.ico>
 */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <stdio.h>
#include <stdlib.h>

#include "icon_art.h"

#define SS 8   /* supersampling per axis */

/* Renders a size x size icon into bgra, rows stored bottom-up as in a DIB. */
static void render(int size, unsigned char *bgra)
{
    double margin = size <= 16 ? 0.0 : size <= 32 ? 0.03 : 0.06;
    for (int py = 0; py < size; py++) {
        for (int px = 0; px < size; px++) {
            double bg = 0, fg = 0;
            for (int sy = 0; sy < SS; sy++) {
                for (int sx = 0; sx < SS; sx++) {
                    double x = (px + (sx + 0.5) / SS) / size;
                    double y = (py + (sy + 0.5) / SS) / size;
                    double d = sd_round_rect(x, y, 0.5, 0.5, 0.5 - margin, 0.5 - margin, icon_radius);
                    if (d <= 0) {
                        bg += 1;
                        if (sd_mark(x, y, size) <= 0) fg += 1;
                    }
                }
            }
            bg /= SS * SS;
            fg /= SS * SS;
            double t = (double)py / (size > 1 ? size - 1 : 1);
            double c[3];
            double k = bg > 0 ? fg / bg : 0;   /* white share inside the square */
            for (int i = 0; i < 3; i++) {
                c[i] = icon_top[i] + (icon_bottom[i] - icon_top[i]) * t;
                c[i] = c[i] * (1 - k) + k;
            }
            unsigned char *p = bgra + ((size_t)(size - 1 - py) * size + px) * 4;
            p[0] = (unsigned char)(c[2] * 255 + 0.5);
            p[1] = (unsigned char)(c[1] * 255 + 0.5);
            p[2] = (unsigned char)(c[0] * 255 + 0.5);
            p[3] = (unsigned char)(bg * 255 + 0.5);
        }
    }
}

static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }
static void put32(FILE *f, unsigned long v)
{
    put16(f, (unsigned)(v & 0xFFFF));
    put16(f, (unsigned)((v >> 16) & 0xFFFF));
}

int main(int argc, char **argv)
{
    static const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 256};
    const int count = (int)(sizeof sizes / sizeof sizes[0]);
    unsigned long bytes[8];
    unsigned long offset;
    FILE *f;

    if (argc != 2) {
        fprintf(stderr, "usage: mkicon <output.ico>\n");
        return 2;
    }
    f = fopen(argv[1], "wb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    offset = 6 + 16UL * (unsigned long)count;
    for (int i = 0; i < count; i++) {
        unsigned long s = (unsigned long)sizes[i];
        unsigned long mask_row = ((s + 31) / 32) * 4;
        bytes[i] = 40 + s * s * 4 + mask_row * s;
    }
    put16(f, 0);                      /* reserved */
    put16(f, 1);                      /* type: icon */
    put16(f, (unsigned)count);
    for (int i = 0; i < count; i++) {
        int s = sizes[i];
        fputc(s >= 256 ? 0 : s, f);   /* width, 0 means 256 */
        fputc(s >= 256 ? 0 : s, f);
        fputc(0, f);                  /* palette */
        fputc(0, f);
        put16(f, 1);                  /* planes */
        put16(f, 32);                 /* bits per pixel */
        put32(f, bytes[i]);
        put32(f, offset);
        offset += bytes[i];
    }
    for (int i = 0; i < count; i++) {
        unsigned long s = (unsigned long)sizes[i];
        unsigned long mask_len = ((s + 31) / 32) * 4 * s;
        unsigned char *px = (unsigned char *)calloc(s * s, 4);
        if (!px) {
            fclose(f);
            return 1;
        }
        render(sizes[i], px);
        put32(f, 40);                 /* BITMAPINFOHEADER */
        put32(f, s);
        put32(f, s * 2);              /* height covers image and mask */
        put16(f, 1);
        put16(f, 32);
        put32(f, 0);
        put32(f, s * s * 4);
        put32(f, 0);
        put32(f, 0);
        put32(f, 0);
        put32(f, 0);
        fwrite(px, 4, (size_t)(s * s), f);
        for (unsigned long k = 0; k < mask_len; k++) fputc(0, f);   /* AND mask: alpha rules */
        free(px);
    }
    if (fclose(f) != 0) return 1;
    return 0;
}
