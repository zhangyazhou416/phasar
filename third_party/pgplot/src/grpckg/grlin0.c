/* grlin0.c -- master line-draw entry: clip, dash, widen
 * (port of src/grlin0.f). */
#include "pgprot.h"

#include <math.h>

void grlin0_(const float *xp, const float *yp)
{
    float x0, y0, x1, y1;
    int vis;

    x0 = GRXPRE(GRCIDE);
    y0 = GRYPRE(GRCIDE);
    x1 = *xp < 2e9f ? (*xp > -2e9f ? *xp : -2e9f) : 2e9f;
    y1 = *yp < 2e9f ? (*yp > -2e9f ? *yp : -2e9f) : 2e9f;
    GRXPRE(GRCIDE) = x1;
    GRYPRE(GRCIDE) = y1;
    grclpl_(&x0, &y0, &x1, &y1, &vis);
    if (!vis)
        return;
    if (GRDASH(GRCIDE)) {
        const int reset = 0;
        grlin1_(&x0, &y0, &x1, &y1, &reset);
    } else if (GRWIDT(GRCIDE) > 1) {
        grlin3_(&x0, &y0, &x1, &y1);
    } else {
        grlin2_(&x0, &y0, &x1, &y1);
    }
}
