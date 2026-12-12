/* grvct0.c -- polyline/dot worker (port of src/grvct0.f). */
#include "pgprot.h"

void grvct0_(const int *mode, const int *absxy, const int *points,
             const float x[], const float y[])
{
    int i;
    float xcur, ycur;

    if (*mode == 1) {
        grtxy0_(absxy, &x[0], &y[0], &xcur, &ycur);
        grlin0_(&xcur, &ycur);
    } else if (*mode == 2) {
        grtxy0_(absxy, &x[0], &y[0], &GRXPRE(GRCIDE), &GRYPRE(GRCIDE));
    }
    if (*mode == 1 || *mode == 2) {
        for (i = 2; i <= *points; i++) {
            grtxy0_(absxy, &x[i - 1], &y[i - 1], &xcur, &ycur);
            grlin0_(&xcur, &ycur);
        }
    } else if (*mode == 3) {
        for (i = 1; i <= *points; i++) {
            grtxy0_(absxy, &x[i - 1], &y[i - 1], &xcur, &ycur);
            grdot0_(&xcur, &ycur);
        }
    }
}
