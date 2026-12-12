/* grqcr.c -- inquire color representation (port of src/grqcr.f). */
#include "pgprot.h"

void grqcr_(const int *ci, float *cr, float *cg, float *cb)
{
    int k = *ci, nbuf;
    float rbuf[6];
    int lchr = 0;
    char chr[1];

    *cr = 1.0f;
    *cg = 1.0f;
    *cb = 1.0f;
    if (GRCIDE < 1) {
        grwarn_("GRQCR: no plot device is open.", 28);
    } else if (GRGCAP(GRCIDE)[8] != 'Y') {
        if (k == 0) {
            *cr = 0.0f;
            *cg = 0.0f;
            *cb = 0.0f;
        }
    } else {
        if (k < GRMNCI(GRCIDE) || *ci > GRMXCI(GRCIDE)) {
            grwarn_("GRQCR: invalid color index.", 26);
            k = 1;
        }
        rbuf[0] = (float)k;
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){29}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        if (nbuf < 4) {
            grwarn_("GRSCR: device driver error", 25);
        } else {
            *cr = rbuf[1];
            *cg = rbuf[2];
            *cb = rbuf[3];
        }
    }
}
