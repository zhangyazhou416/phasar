/* grrect.c -- device rectangle (port of src/grrect.f). */
#include "pgprot.h"

void grrect_(const float *x0, const float *y0,
             const float *x1, const float *y1)
{
    float xll, yll, xur, yur;
    float xmin, ymin, xmax, ymax;
    const int absxy = 0;

    if (GRCIDE < 1)
        return;
    grtxy0_(&absxy, x0, y0, &xll, &yll);
    grtxy0_(&absxy, x1, y1, &xur, &yur);
    xmin = xll < xur ? xll : xur;
    xmax = xll > xur ? xll : xur;
    ymin = yll < yur ? yll : yur;
    ymax = yll > yur ? yll : yur;
    grrec0_(&xmin, &ymin, &xmax, &ymax);
}
