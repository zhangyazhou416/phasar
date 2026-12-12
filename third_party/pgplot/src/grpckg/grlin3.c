/* grlin3.c -- thick lines as parallel strokes (port of src/grlin3.f). */
#include "pgprot.h"

#include <math.h>

void grlin3_(const float *x0p, const float *y0p,
             const float *x1p, const float *y1p)
{
    int k, linewt = GRWIDT(GRCIDE);
    float dx, dy, hk, off, pxk, pyk, rsqurd, vlen, vx, vy, vxk, vyk;
    float xs0, xs1, ys0, ys1, spix, spiy;
    float x0 = *x0p, y0 = *y0p, x1 = *x1p, y1 = *y1p;
    int vis;

    rsqurd = (float)((linewt - 1) * (linewt - 1)) * 0.25f;
    dx = x1 - x0;
    dy = y1 - y0;
    vlen = sqrtf(dx * dx + dy * dy);
    spix = GRPXPI(GRCIDE) * 0.005f;
    spiy = GRPYPI(GRCIDE) * 0.005f;
    if (vlen == 0.0f) {
        vx = spix;
        vy = 0.0f;
    } else {
        vx = dx / vlen * spix;
        vy = dy / vlen * spiy;
    }
    off = (float)(linewt - 1) * 0.5f;
    for (k = 1; k <= linewt; k++) {
        pxk = vy * off;
        pyk = -(vx * off);
        hk = sqrtf(fabsf(rsqurd - off * off));
        vxk = vx * hk;
        vyk = vy * hk;
        xs1 = x1 + pxk + vxk;
        ys1 = y1 + pyk + vyk;
        xs0 = x0 + pxk - vxk;
        ys0 = y0 + pyk - vyk;
        grclpl_(&xs1, &ys1, &xs0, &ys0, &vis);
        if (vis)
            grlin2_(&xs1, &ys1, &xs0, &ys0);
        off -= 1.0f;
    }
}
