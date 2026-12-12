/* grlina.c -- absolute line draw (port of src/grlina.f). */
#include "pgprot.h"

void grlina_(const float *x, const float *y)
{
    if (GRCIDE >= 1) {
        float xd = *x * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
        float yd = *y * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
        grlin0_(&xd, &yd);
    }
}
