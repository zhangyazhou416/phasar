/* gretxt.c -- erase text screen (port of src/gretxt.f). */
#include "pgprot.h"

void gretxt_(void)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[1];

    if (GRCIDE >= 1)
        grexec_(&GRGTYP, (const int[]){18}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
}
