/* grscrl.c -- scroll the plot surface (port of src/grscrl.f). */
#include "pgprot.h"

#include <math.h>

void grscrl_(const int *dx, const int *dy)
{
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[8];

    if (GRCIDE < 1)
        return;
    if (!GRPLTD(GRCIDE))
        return;
    if (GRGCAP(GRCIDE)[10] == 'S') {
        rbuf[0] = (float)GRXMIN(GRCIDE);
        rbuf[1] = (float)GRYMIN(GRCIDE);
        rbuf[2] = (float)GRXMAX(GRCIDE);
        rbuf[3] = (float)GRYMAX(GRCIDE);
        rbuf[4] = (float)*dx;
        rbuf[5] = (float)*dy;
        nbuf = 6;
        grexec_(&GRGTYP, (const int[]){30}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    } else {
        grwarn_("Device does not support scrolling", 33);
    }
}
