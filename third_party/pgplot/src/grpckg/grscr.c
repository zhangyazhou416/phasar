/* grscr.c -- set color representation (port of src/grscr.f). */
#include "pgprot.h"

void grscr_(const int *ci, const float *cr, const float *cg,
            const float *cb)
{
    float rbuf[6];
    int nbuf;
    int lchr = 0;
    char chr[1];

    if (GRCIDE < 1) {
        grwarn_("GRSCR - Specified workstation is not open.", 44);
    } else if (*cr < 0.0f || *cg < 0.0f || *cb < 0.0f ||
               *cr > 1.0f || *cg > 1.0f || *cb > 1.0f) {
        grwarn_("GRSCR - Colour is outside range [0,1].", 37);
    } else if (*ci >= GRMNCI(GRCIDE) && *ci <= GRMXCI(GRCIDE)) {
        rbuf[0] = (float)*ci;
        rbuf[1] = *cr;
        rbuf[2] = *cg;
        rbuf[3] = *cb;
        nbuf = 4;
        grexec_(&GRGTYP, (const int[]){21}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        if (*ci == GRCCOL(GRCIDE)) {
            rbuf[0] = (float)*ci;
            nbuf = 1;
            grexec_(&GRGTYP, (const int[]){15}, rbuf, &nbuf, chr, &lchr,
                    (int)sizeof(chr));
        }
    }
}
