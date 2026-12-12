/* grpocl.c -- polygon clip against one edge (port of src/grpocl.f).
 * SIGN(1.0,X) in Fortran returns 1.0 for X >= 0 (including +0) and
 * -1.0 for X < 0 -- reproduced by the sgn helper below. */
#include "pgprot.h"

#include <math.h>

static float fsign(float v)
{
    return v >= 0.0f ? 1.0f : -1.0f;
}

void grpocl_(const int *n, const float px[], const float py[],
             const int *edge, const float *val, const int *maxout,
             int *nout, float qx[], float qy[])
{
    int i;
    float fx, fy, sx = 0.0f, sy = 0.0f;

    *nout = 0;
    for (i = 1; i <= *n; i++) {
        if (i == 1) {
            fx = px[0];
            fy = py[0];
        } else if ((*edge == 1 || *edge == 2) &&
                   (fsign(px[i - 1] - *val) != fsign(sx - *val))) {
            (*nout)++;
            if (*nout <= *maxout) {
                qx[*nout - 1] = *val;
                qy[*nout - 1] = sy + (py[i - 1] - sy) *
                                ((*val - sx) / (px[i - 1] - sx));
            }
        } else if ((*edge == 3 || *edge == 4) &&
                   (fsign(py[i - 1] - *val) != fsign(sy - *val))) {
            (*nout)++;
            if (*nout <= *maxout) {
                qx[*nout - 1] = sx + (px[i - 1] - sx) *
                                ((*val - sy) / (py[i - 1] - sy));
                qy[*nout - 1] = *val;
            }
        }
        sx = px[i - 1];
        sy = py[i - 1];
        if ((*edge == 1 && sx >= *val) || (*edge == 2 && sx <= *val) ||
            (*edge == 3 && sy >= *val) || (*edge == 4 && sy <= *val)) {
            (*nout)++;
            if (*nout <= *maxout) {
                qx[*nout - 1] = sx;
                qy[*nout - 1] = sy;
            }
        }
    }
    if ((*edge == 1 || *edge == 2) &&
        (fsign(sx - *val) != fsign(fx - *val))) {
        (*nout)++;
        if (*nout <= *maxout) {
            qx[*nout - 1] = *val;
            qy[*nout - 1] = sy + (fy - sy) * ((*val - sx) / (fx - sx));
        }
    } else if ((*edge == 3 || *edge == 4) &&
               (fsign(sy - *val) != fsign(fy - *val))) {
        (*nout)++;
        if (*nout <= *maxout) {
            qy[*nout - 1] = *val;
            qx[*nout - 1] = sx + (fx - sx) * ((*val - sy) / (fy - sy));
        }
    }
}
