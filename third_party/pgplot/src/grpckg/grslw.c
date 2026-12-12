/* grslw.c -- set line width (port of src/grslw.f). */
#include "pgprot.h"

void grslw_(const int *iw)
{
    int i, ithick, nbuf;
    float rbuf[1];
    int lchr = 0;
    char chr[32];

    if (GRCIDE < 1) {
        grwarn_("GRSLW - no graphics device is active.", 37);
        return;
    }
    i = *iw;
    if (i < 1 || i > 201) {
        grwarn_("GRSLW - invalid line-width requested.", 37);
        i = 1;
    }
    if (i == (GRWIDT(GRCIDE) < 0 ? -GRWIDT(GRCIDE) : GRWIDT(GRCIDE)))
        return;
    ithick = 0;
    if (GRGCAP(GRCIDE)[4] == 'T')
        ithick = 1;
    if (ithick == 1 && GRPLTD(GRCIDE)) {
        rbuf[0] = (float)i;
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){22}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
    GRWIDT(GRCIDE) = i;
    if (ithick == 1)
        GRWIDT(GRCIDE) = -i;
}
