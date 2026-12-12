/* grsets.c -- set size of plot surface (port of src/grsets.f). */
#include "pgprot.h"

void grsets_(const int *ident, const float *xsize, const float *ysize)
{
    int i, j, ix, iy, nbuf, lchr = 0;
    float rbuf[6];
    char chr[1];

    grslct_(ident);
    grpage_();
    if (*xsize < 0.0f || *ysize < 0.0f) {
        grexec_(&GRGTYP, (const int[]){6}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        GRXMXA(*ident) = (int)(rbuf[1] + 0.5f);
        GRYMXA(*ident) = (int)(rbuf[3] + 0.5f);
    } else {
        i = (int)(*xsize + 0.5f);
        j = (int)(*ysize + 0.5f);
        grexec_(&GRGTYP, (const int[]){2}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        ix = (int)(rbuf[1] + 0.5f);
        iy = (int)(rbuf[3] + 0.5f);
        if (ix > 0 && i > ix)
            i = ix;
        if (iy > 0 && j > iy)
            j = iy;
        GRXMXA(*ident) = i;
        GRYMXA(*ident) = j;
    }
    GRXMIN(*ident) = 0.0f;
    GRXMAX(*ident) = (float)GRXMXA(*ident);
    GRYMIN(*ident) = 0.0f;
    GRYMAX(*ident) = (float)GRYMXA(*ident);
    GRADJU(*ident) = 1;
}
