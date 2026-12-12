/* grclos.c -- close workstation (port of src/grclos.f). */
#include "pgprot.h"

void grclos_(void)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[1];

    if (GRCIDE < 1)
        return;
    grsci_((const int[]){1});
    grterm_();
    grepic_();
    GRSTAT(GRCIDE) = 0;
    GRCIDE = 0;
    grexec_(&GRGTYP, (const int[]){10}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
}
