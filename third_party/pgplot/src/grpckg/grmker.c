/* grmker.c -- draw markers (port of src/grmker.f). */
#include "pgprot.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void grmker_(const int *symbol, const int *absxy, const int *n,
             const float x[], const float y[])
{
    int c, i, k, lstyle, lx, ly, lxlast, lylast, symnum, nv;
    int xygrid[300];
    float angle = 0.0f, cosa, sina, factor, ratio;
    float xcur, ycur, xorg = 0.0f, yorg = 0.0f;
    float theta, xoff[40], yoff[40], xp[40], yp[40];
    float xmin, xmax, ymin, ymax, xminx, xmaxx, yminx, ymaxx;
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[32];
    int visble;

    if (*n <= 0)
        return;
    if (GRCIDE < 1) {
        grwarn_("GRMKER - no graphics device is active.", 36);
        return;
    }
    xmin = GRXMIN(GRCIDE);
    xmax = GRXMAX(GRCIDE);
    ymin = GRYMIN(GRCIDE);
    ymax = GRYMAX(GRCIDE);
    xminx = xmin - 0.01f;
    xmaxx = xmax + 0.01f;
    yminx = ymin - 0.01f;
    ymaxx = ymax + 0.01f;
    if (GRGCAP(GRCIDE)[9] == 'M' && *symbol >= 0 && *symbol <= 31) {
        /* Hardware marker. */
        if (!GRPLTD(GRCIDE))
            grbpic_();
        rbuf[0] = (float)*symbol;
        rbuf[3] = GRCFAC(GRCIDE) / 2.5f;
        nbuf = 4;
        for (k = 1; k <= *n; k++) {
            grtxy0_(absxy, &x[k - 1], &y[k - 1], &xorg, &yorg);
            grclip_(&xorg, &yorg, &xminx, &xmaxx, &yminx, &ymaxx, &c);
            if (c == 0) {
                rbuf[1] = xorg;
                rbuf[2] = yorg;
                grexec_(&GRGTYP, (const int[]){28}, rbuf, &nbuf, chr,
                        &lchr, (int)sizeof(chr));
            }
        }
        return;
    }
    grqls_(&lstyle);
    {
        const int one = 1;
        grsls_(&one);
    }
    {
        const float z = 0.0f;
        grarea_(&GRCIDE, &z, &z, &z, &z);
    }
    factor = GRCFAC(GRCIDE) / 2.5f;
    ratio = GRPXPI(GRCIDE) / GRPYPI(GRCIDE);
    cosa = factor * cosf(angle);
    sina = factor * sinf(angle);
    if (*symbol >= 0) {
        if (*symbol > 127) {
            symnum = *symbol;
        } else {
            grsymk_(symbol, &GRCFNT(GRCIDE), &symnum);
        }
        grsyxd_(&symnum, xygrid, &(int){0});
        for (i = 1; i <= *n; i++) {
            grtxy0_(absxy, &x[i - 1], &y[i - 1], &xorg, &yorg);
            grclip_(&xorg, &yorg, &xminx, &xmaxx, &yminx, &ymaxx, &c);
            if (c != 0)
                continue;
            visble = 0;
            k = 4;
            lxlast = -64;
            lylast = -64;
            for (;;) {
                k += 2;
                lx = xygrid[k - 1];
                ly = xygrid[k];
                if (ly == -64)
                    break;
                if (lx == -64) {
                    visble = 0;
                } else {
                    if (lx != lxlast || ly != lylast) {
                        xcur = xorg + (cosa * lx - sina * ly) * ratio;
                        ycur = yorg + (sina * lx + cosa * ly);
                        if (visble) {
                            grlin0_(&xcur, &ycur);
                        } else {
                            GRXPRE(GRCIDE) = xcur;
                            GRYPRE(GRCIDE) = ycur;
                        }
                    }
                    visble = 1;
                    lxlast = lx;
                    lylast = ly;
                }
            }
        }
    } else {
        /* Regular polygon markers filled via GRFA. */
        nv = abs(*symbol);
        if (nv < 3) nv = 3;
        if (nv > 31) nv = 31;
        for (i = 1; i <= nv; i++) {
            theta = (float)(3.14159265359 * ((double)(2 * (i - 1)) /
                                             (double)nv + 0.5)) - angle;
            xoff[i - 1] = cosf(theta) * factor * ratio /
                          GRXSCL(GRCIDE) * 8.0f;
            yoff[i - 1] = sinf(theta) * factor / GRYSCL(GRCIDE) * 8.0f;
        }
        for (k = 1; k <= *n; k++) {
            grtxy0_(absxy, &x[k - 1], &y[k - 1], &xorg, &yorg);
            grclip_(&xorg, &yorg, &xminx, &xmaxx, &yminx, &ymaxx, &c);
            if (c == 0) {
                for (i = 1; i <= nv; i++) {
                    xp[i - 1] = x[k - 1] + xoff[i - 1];
                    yp[i - 1] = y[k - 1] + yoff[i - 1];
                }
                grfa_(&nv, xp, yp);
            }
        }
    }
    GRXPRE(GRCIDE) = xorg;
    GRYPRE(GRCIDE) = yorg;
    GRXMIN(GRCIDE) = xmin;
    GRXMAX(GRCIDE) = xmax;
    GRYMIN(GRCIDE) = ymin;
    GRYMAX(GRCIDE) = ymax;
    grsls_(&lstyle);
    (void)memset(chr, 0, 1);
}
