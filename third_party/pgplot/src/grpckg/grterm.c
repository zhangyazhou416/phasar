/* grterm.c -- terminate plot (flush; port of src/grterm.f). */
#include "pgprot.h"

void grterm_(void)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[1];

    if (GRCIDE >= 1)
        grexec_(&GRGTYP, (const int[]){16}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
}
