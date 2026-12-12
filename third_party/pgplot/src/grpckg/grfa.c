/* grfa.c -- fill polygon by horizontal scan (port of src/grfa.f). */
#include "pgprot.h"

#include <math.h>
#include <string.h>

#define GRFA_MAXSEC 32

/* Fortran NINT: round to nearest, ties away from zero. */
static int nintf(float v)
{
    return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

void grfa_(const int *n, const float px[], const float py[])
{
    const int maxsec = GRFA_MAXSEC;
    float x[GRFA_MAXSEC], y, ymin, ymax, dy, yd, temp;
    int i, j, nsect, lw, ls, nbuf, lchr = 0, line;
    float rbuf[6];
    char chr[32];
    int forwd;
    float s1, t1, s2, t2;

    if (GRCIDE < 1)
        return;
    if (*n < 3) {
        grwarn_("GRFA - polygon has < 3 vertices.", 31);
        return;
    }
    if (GRGCAP(GRCIDE)[3] == 'A') {
        /* Hardware area fill: opcode 20, first call is the vertex count. */
        if (!GRPLTD(GRCIDE))
            grbpic_();
        rbuf[0] = (float)*n;
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        for (i = 1; i <= *n; i++) {
            rbuf[0] = px[i - 1] * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
            rbuf[1] = py[i - 1] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
            grexec_(&GRGTYP, (const int[]){20}, rbuf, &nbuf, chr, &lchr,
                    (int)sizeof(chr));
        }
        return;
    }
    grqls_(&ls);
    grqlw_(&lw);
    {
        const int one = 1;
        grsls_(&one);
        grslw_(&one);
    }
    ymin = py[0] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
    ymax = ymin;
    for (i = 2; i <= *n; i++) {
        yd = py[i - 1] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
        ymin = yd < ymin ? yd : ymin;
        ymax = yd > ymax ? yd : ymax;
    }
    grexec_(&GRGTYP, (const int[]){3}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    dy = fabsf(rbuf[2]);
    forwd = 1;
    s1 = px[*n - 1] * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
    t1 = py[*n - 1] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
    for (line = nintf(ymin / dy); line <= nintf(ymax / dy); line++) {
        y = (float)line * dy;
        nsect = 0;
        for (i = 1; i <= *n; i++) {
            s2 = px[i - 1] * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
            t2 = py[i - 1] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
            if ((t1 < y && y <= t2) || (t1 >= y && y > t2)) {
                nsect++;
                if (nsect > maxsec) {
                    grwarn_("GRFA - polygon is too complex.", 30);
                    return;
                }
                x[nsect - 1] = s1 + (s2 - s1) * ((y - t1) / (t2 - t1));
            }
            s1 = s2;
            t1 = t2;
        }
        /* bubble sort x(1..nsect) (the original's DO 34/32 pair) */
        for (i = 2; i <= nsect; i++) {
            for (j = 1; j <= i; j++) {
                if (x[j - 1] > x[i - 1]) {
                    temp = x[j - 1];
                    x[j - 1] = x[i - 1];
                    x[i - 1] = temp;
                }
            }
        }
        GRYPRE(GRCIDE) = y;
        if (forwd) {
            for (i = 1; i <= nsect - 1; i += 2) {
                GRXPRE(GRCIDE) = x[i - 1];
                grlin0_(&x[i], &y);
            }
            forwd = 0;
        } else {
            for (i = nsect; i >= 2; i -= 2) {
                GRXPRE(GRCIDE) = x[i - 1];
                grlin0_(&x[i - 2], &y);
            }
            forwd = 1;
        }
    }
    grsls_(&ls);
    grslw_(&lw);
    (void)memset(chr, 0, 1);
}
