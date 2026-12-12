/* grlin2.c -- draw device line (port of src/grlin2.f). */
#include "pgprot.h"

void grlin2_(const float *x0, const float *y0,
             const float *x1, const float *y1)
{
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[1];

    if (!GRPLTD(GRCIDE))
        grbpic_();
    rbuf[0] = *x0;
    rbuf[1] = *y0;
    rbuf[2] = *x1;
    rbuf[3] = *y1;
    nbuf = 4;
    grexec_(&GRGTYP, (const int[]){12}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
}
