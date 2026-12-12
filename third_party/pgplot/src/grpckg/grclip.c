/* grclip.c -- Cohen-Sutherland region code (port of src/grclip.f). */
#include "pgprot.h"

void grclip_(const float *x, const float *y,
             const float *xmin, const float *xmax,
             const float *ymin, const float *ymax, int *c)
{
    *c = 0;
    if (*x < *xmin) {
        *c = 1;
    } else if (*x > *xmax) {
        *c = 2;
    }
    if (*y < *ymin) {
        *c += 4;
    } else if (*y > *ymax) {
        *c += 8;
    }
}
