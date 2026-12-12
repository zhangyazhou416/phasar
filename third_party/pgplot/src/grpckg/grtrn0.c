/* grtrn0.c -- set transform without selecting (port of src/grtrn0.f). */
#include "pgprot.h"

void grtrn0_(const float *xorg, const float *yorg,
             const float *xscale, const float *yscale)
{
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[16];

    GRXORG(GRCIDE) = *xorg;
    GRXSCL(GRCIDE) = *xscale;
    GRYORG(GRCIDE) = *yorg;
    GRYSCL(GRCIDE) = *yscale;
    if (GRGCAP(GRCIDE)[1] == 'X') {
        rbuf[0] = *xorg;
        rbuf[1] = *xscale;
        rbuf[2] = *yorg;
        rbuf[3] = *yscale;
        nbuf = 4;
        grexec_(&GRGTYP, (const int[]){27}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
}
