/* grlin1.c -- software dashed lines (port of src/grlin1.f). */
#include "pgprot.h"

#include <math.h>

/* Statement function: ADJUST(ARG1,ARG2,ALFARG) = ALFARG*(ARG2-ARG1)+ARG1 */
static float adjust(float arg1, float arg2, float alfarg)
{
    return alfarg * (arg2 - arg1) + arg1;
}

void grlin1_(const float *x0p, const float *y0p,
             const float *x1p, const float *y1p, const int *reset)
{
    int thick = GRWIDT(GRCIDE);
    float scale = sqrtf((float)(thick < 0 ? -thick : thick));
    float x0 = *x0p, y0 = *y0p, x1 = *x1p, y1 = *y1p;
    float seglen, ds, dsold, alpha1, alpha2, xp, yp, xq, yq;

    if (*reset) {
        GRPOFF(GRCIDE) = 0.0f;
        GRIPAT(GRCIDE) = 1;
    }
    seglen = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    if (seglen == 0.0f)
        return;
    ds = 0.0f;
    for (;;) {
        dsold = ds;
        alpha1 = ds / seglen;
        alpha2 = (ds + scale * GRPATN(GRCIDE, GRIPAT(GRCIDE)) -
                  GRPOFF(GRCIDE)) / seglen;
        if (alpha2 > 1.0f)
            alpha2 = 1.0f;
        if (GRIPAT(GRCIDE) % 2 != 0) {
            xp = adjust(x0, x1, alpha1);
            yp = adjust(y0, y1, alpha1);
            xq = adjust(x0, x1, alpha2);
            yq = adjust(y0, y1, alpha2);
            if (thick > 1)
                grlin3_(&xp, &yp, &xq, &yq);
            else
                grlin2_(&xp, &yp, &xq, &yq);
        }
        ds = alpha2 * seglen;
        if (alpha2 >= 1.0f) {
            GRPOFF(GRCIDE) += ds - dsold;
            return;
        }
        GRIPAT(GRCIDE) = GRIPAT(GRCIDE) % 8 + 1;
        GRPOFF(GRCIDE) = 0.0f;
    }
}
