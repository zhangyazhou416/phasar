/* grbpic.c -- begin picture at a device (port of src/grbpic.f). */
#include "pgprot.h"

#include <string.h>

void grbpic_(void)
{
    float rbuf[2];
    int nbuf, lchr = 0;
    char chr[20];

    GRPLTD(GRCIDE) = 1;
    if (GRGTYP > 0) {
        rbuf[0] = (float)GRXMXA(GRCIDE);
        rbuf[1] = (float)GRYMXA(GRCIDE);
        nbuf = 2;
        grexec_(&GRGTYP, (const int[]){11}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        rbuf[0] = (float)GRCCOL(GRCIDE);
        nbuf = 1;
        grexec_(&GRGTYP, (const int[]){15}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        if (GRGCAP(GRCIDE)[4] == 'T') {
            rbuf[0] = (float)(GRWIDT(GRCIDE) < 0 ? -GRWIDT(GRCIDE)
                                                 : GRWIDT(GRCIDE));
            nbuf = 1;
            grexec_(&GRGTYP, (const int[]){22}, rbuf, &nbuf, chr, &lchr,
                    (int)sizeof(chr));
        }
        if (GRGCAP(GRCIDE)[2] == 'D') {
            rbuf[0] = (float)GRSTYL(GRCIDE);
            nbuf = 1;
            grexec_(&GRGTYP, (const int[]){19}, rbuf, &nbuf, chr, &lchr,
                    (int)sizeof(chr));
        }
    }
}
