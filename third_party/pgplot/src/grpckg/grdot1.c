/* grdot1.c -- draw dots at points (port of src/grdot1.f).
 * The original EQUIVALENCEs XP/YP over RBUF(1:2); the same buffer is
 * used explicitly here. */
#include "pgprot.h"

void grdot1_(const int *points, const float x[], const float y[])
{
    int i, nbuf, lchr = 0;
    float rbuf[2];
    float xp, yp;
    char chr[1];

    if (!GRPLTD(GRCIDE))
        grbpic_();
    if (GRWIDT(GRCIDE) <= 1) {
        nbuf = 2;
        for (i = 1; i <= *points; i++) {
            xp = x[i - 1] * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
            yp = y[i - 1] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
            if (xp >= GRXMIN(GRCIDE) && xp <= GRXMAX(GRCIDE) &&
                yp >= GRYMIN(GRCIDE) && yp <= GRYMAX(GRCIDE)) {
                rbuf[0] = xp;
                rbuf[1] = yp;
                grexec_(&GRGTYP, (const int[]){13}, rbuf, &nbuf, chr,
                        &lchr, (int)sizeof(chr));
            }
        }
    } else {
        for (i = 1; i <= *points; i++) {
            xp = x[i - 1] * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
            yp = y[i - 1] * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
            if (xp >= GRXMIN(GRCIDE) && xp <= GRXMAX(GRCIDE) &&
                yp >= GRYMIN(GRCIDE) && yp <= GRYMAX(GRCIDE)) {
                grlin3_(&xp, &yp, &xp, &yp);
            }
        }
    }
    GRXPRE(GRCIDE) = xp;
    GRYPRE(GRCIDE) = yp;
}
