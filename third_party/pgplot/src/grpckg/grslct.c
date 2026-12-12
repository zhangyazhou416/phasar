/* grslct.c -- select plot (port of src/grslct.f). */
#include "pgprot.h"

void grslct_(const int *ident)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[1];

    if (*ident <= 0 || *ident > GRIMAX || GRSTAT(*ident) == 0) {
        grwarn_("GRSLCT - invalid plot identifier.", 31);
    } else if (*ident == GRCIDE) {
        GRGTYP = GRTYPE(*ident);
    } else {
        GRCIDE = *ident;
        GRGTYP = GRTYPE(GRCIDE);
        rbuf[0] = (float)GRCIDE;
        rbuf[1] = (float)GRUNIT(GRCIDE);
        nbuf = 2;
        grexec_(&GRGTYP, (const int[]){8}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
}
