/* grsize.c -- inquire plot size (port of src/grsize.f). */
#include "pgprot.h"

void grsize_(const int *ident, float *xszdef, float *yszdef,
             float *xszmax, float *yszmax, float *xperin, float *yperin)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[1];

    grslct_(ident);
    grexec_(&GRGTYP, (const int[]){6}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    *xszdef = rbuf[1];
    *yszdef = rbuf[3];
    grexec_(&GRGTYP, (const int[]){2}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    *xszmax = rbuf[1];
    *yszmax = rbuf[3];
    *xperin = GRPXPI(GRCIDE);
    *yperin = GRPYPI(GRCIDE);
}
