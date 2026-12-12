/* grtxy0.c -- transform world/device coords (port of src/grtxy0.f). */
#include "pgprot.h"

void grtxy0_(const int *absxy, const float *x, const float *y,
             float *xt, float *yt)
{
    if (*absxy) {
        *xt = *x;
        *yt = *y;
    } else {
        *xt = *x * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
        *yt = *y * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
    }
}
