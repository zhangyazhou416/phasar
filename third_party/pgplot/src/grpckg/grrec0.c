/* grrec0.c -- fill rectangle (port of src/grrec0.f). */
#include "pgprot.h"

#include <math.h>

void grrec0_(const float *x0p, const float *y0p,
             const float *x1p, const float *y1p)
{
    float xmin, xmax, ymin, ymax, y, dy;
    int ls, lw, i, nlines, nbuf, lchr = 0;
    float rbuf[6];
    char chr[32];

    xmin = *x0p;
    xmax = *x1p;
    ymin = *y0p;
    ymax = *y1p;
    if (xmin < GRXMIN(GRCIDE))
        xmin = GRXMIN(GRCIDE);
    if (xmax > GRXMAX(GRCIDE))
        xmax = GRXMAX(GRCIDE);
    if (ymin < GRYMIN(GRCIDE))
        ymin = GRYMIN(GRCIDE);
    if (ymax > GRYMAX(GRCIDE))
        ymax = GRYMAX(GRCIDE);
    if (xmin > xmax)
        return;
    if (ymin > ymax)
        return;
    if (GRGCAP(GRCIDE)[5] == 'R') {
        /* Hardware rectangle fill. */
        if (!GRPLTD(GRCIDE))
            grbpic_();
        rbuf[0] = xmin;
        rbuf[1] = ymin;
        rbuf[2] = xmax;
        rbuf[3] = ymax;
        nbuf = 4;
        grexec_(&GRGTYP, (const int[]){24}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        return;
    } else if (GRGCAP(GRCIDE)[3] == 'A') {
        /* Hardware area fill: the rectangle as a 4-point polygon. */
        if (!GRPLTD(GRCIDE))
            grbpic_();
        rbuf[0] = 4.0f;
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        rbuf[0] = xmin;
        rbuf[1] = ymin;
        grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        rbuf[0] = xmax;
        rbuf[1] = ymin;
        grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        rbuf[0] = xmax;
        rbuf[1] = ymax;
        grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        rbuf[0] = xmin;
        rbuf[1] = ymax;
        grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        return;
    }
    /* Software fill: horizontal strokes at device resolution. */
    grqls_(&ls);
    grqlw_(&lw);
    {
        const int one = 1;
        grsls_(&one);
        grslw_(&one);
    }
    grexec_(&GRGTYP, (const int[]){3}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    dy = rbuf[2];
    /* INTEGER NLINES = ABS(...) -- Fortran assignment truncates. */
    nlines = (int)fabsf((ymax - ymin) / dy);
    y = ymin - dy / 2.0f;
    for (i = 1; i <= nlines; i++) {
        y += dy;
        GRXPRE(GRCIDE) = xmin;
        GRYPRE(GRCIDE) = y;
        grlin0_(&xmax, &y);
    }
    grsls_(&ls);
    grslw_(&lw);
}
