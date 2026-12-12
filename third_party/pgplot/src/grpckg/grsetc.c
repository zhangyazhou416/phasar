/* grsetc.c -- set character size (port of src/grsetc.f). */
#include "pgprot.h"

void grsetc_(const int *ident, const float *xsize)
{
    grslct_(ident);
    if (*xsize <= 0.0f)
        GRCFAC(*ident) = 1.0f;
    else
        GRCFAC(*ident) = *xsize / GRCXSZ;
}
