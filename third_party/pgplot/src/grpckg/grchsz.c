/* grchsz.c -- inquire character size (port of src/grchsz.f). */
#include "pgprot.h"

void grchsz_(const int *ident, float *xsize, float *ysize,
             float *xspace, float *yspace)
{
    float factor;
    grslct_(ident);
    factor = GRCSCL(*ident);
    *xsize  = GRCXSZ * factor;
    *ysize  = GRCYSZ * factor;
    *xspace = 10.0f * factor;
    *yspace = 13.0f * factor;
}
