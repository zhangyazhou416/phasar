/* grlinr.c -- relative line draw (port of src/grlinr.f). */
#include "pgprot.h"

void grlinr_(const float *dx, const float *dy)
{
    if (GRCIDE >= 1) {
        float xd = *dx * GRXSCL(GRCIDE) + GRXPRE(GRCIDE);
        float yd = *dy * GRYSCL(GRCIDE) + GRYPRE(GRCIDE);
        grlin0_(&xd, &yd);
    }
}
