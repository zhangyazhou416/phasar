/* grpage.c -- advance plot to new page (port of src/grpage.f). */
#include "pgprot.h"

void grpage_(void)
{
    float rbuf[6];
    int nbuf, lchr = 0;
    char chr[1];

    grterm_();
    gretxt_();
    grepic_();
    if (!GRADJU(GRCIDE)) {
        grexec_(&GRGTYP, (const int[]){6}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        GRXMXA(GRCIDE) = (int)(rbuf[1] + 0.5f);
        GRYMXA(GRCIDE) = (int)(rbuf[3] + 0.5f);
    }
}
