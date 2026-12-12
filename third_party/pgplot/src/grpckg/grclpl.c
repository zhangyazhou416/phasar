/* grclpl.c -- line clip against the plot area (port of src/grclpl.f). */
#include "pgprot.h"

void grclpl_(float *x0p, float *y0p, float *x1p, float *y1p, int *vis)
{
    float xmin = GRXMIN(GRCIDE);
    float ymin = GRYMIN(GRCIDE);
    float xmax = GRXMAX(GRCIDE);
    float ymax = GRYMAX(GRCIDE);
    float x0 = *x0p, y0 = *y0p, x1 = *x1p, y1 = *y1p;
    int c0, c1;

    grclip_(&x0, &y0, &xmin, &xmax, &ymin, &ymax, &c0);
    grclip_(&x1, &y1, &xmin, &xmax, &ymin, &ymax, &c1);
    while (c0 != 0 || c1 != 0) {
        int c;
        float x, y;
        if ((c0 & c1) != 0) {
            *vis = 0;
            return;
        }
        c = c0;
        if (c == 0)
            c = c1;
        if (c & 1) {
            y = y0 + (y1 - y0) * (xmin - x0) / (x1 - x0);
            x = xmin;
        } else if (c & 2) {
            y = y0 + (y1 - y0) * (xmax - x0) / (x1 - x0);
            x = xmax;
        } else if (c & 4) {
            x = x0 + (x1 - x0) * (ymin - y0) / (y1 - y0);
            y = ymin;
        } else { /* (c & 8) */
            x = x0 + (x1 - x0) * (ymax - y0) / (y1 - y0);
            y = ymax;
        }
        if (c == c0) {
            x0 = x;
            y0 = y;
            grclip_(&x0, &y0, &xmin, &xmax, &ymin, &ymax, &c0);
        } else {
            x1 = x;
            y1 = y;
            grclip_(&x1, &y1, &xmin, &xmax, &ymin, &ymax, &c1);
        }
    }
    /* Fortran updates the end-points in place; grlin0/grlin3 rely on
     * receiving the clipped coordinates here. */
    *x0p = x0;
    *y0p = y0;
    *x1p = x1;
    *y1p = y1;
    *vis = 1;
}
