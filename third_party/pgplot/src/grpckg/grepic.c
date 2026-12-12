/* grepic.c -- end picture (port of src/grepic.f). */
#include "pgprot.h"

void grepic_(void)
{
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[1];

    if (GRCIDE < 1)
        return;
    if (GRPLTD(GRCIDE)) {
        rbuf[0] = 1.0f;
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){14}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
    GRPLTD(GRCIDE) = 0;
}
