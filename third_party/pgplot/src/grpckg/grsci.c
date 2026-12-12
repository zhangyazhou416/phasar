/* grsci.c -- set color index (port of src/grsci.f). */
#include "pgprot.h"

void grsci_(const int *ic)
{
    int color, ic1, ic2, nbuf;
    float rbuf[6];
    int lchr = 0;
    char chr[1];

    if (GRCIDE < 1) {
        grwarn_("GRSCI - no graphics device is active.", 37);
        return;
    }
    ic1 = GRMNCI(GRCIDE);
    ic2 = GRMXCI(GRCIDE);
    color = *ic;
    if (color < ic1 || color > ic2)
        color = 1;
    if (color == GRCCOL(GRCIDE))
        return;
    if (GRPLTD(GRCIDE)) {
        rbuf[0] = (float)color;
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){15}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
    GRCCOL(GRCIDE) = color;
}
