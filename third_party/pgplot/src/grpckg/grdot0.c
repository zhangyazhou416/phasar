/* grdot0.c -- draw single dot (port of src/grdot0.f). */
#include "pgprot.h"

void grdot0_(const float *x, const float *y)
{
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[1];

    GRXPRE(GRCIDE) = *x;
    GRYPRE(GRCIDE) = *y;
    if (*x < GRXMIN(GRCIDE))
        return;
    if (*x > GRXMAX(GRCIDE))
        return;
    if (*y < GRYMIN(GRCIDE))
        return;
    if (*y > GRYMAX(GRCIDE))
        return;
    if (!GRPLTD(GRCIDE))
        grbpic_();
    if (GRWIDT(GRCIDE) > 1) {
        grlin3_(x, y, x, y);
    } else {
        rbuf[0] = *x;
        rbuf[1] = *y;
        nbuf = 2;
        grexec_(&GRGTYP, (const int[]){13}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
}
