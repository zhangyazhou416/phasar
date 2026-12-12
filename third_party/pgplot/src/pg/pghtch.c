/* pghtch.c -- hatch-fill polygon (port of src/pghtch.f). */
#include "pgprot.h"

#include <math.h>

#define PGHTCH_MAXP 32

void pghtch_(const int *n, const float x[], const float y[],
             const float *da)
{
    const int maxp = PGHTCH_MAXP;
    int np[PGHTCH_MAXP];
    int i, j, ii, jj, nmin, nmax, nx, ni, nnp;
    float angle, sepn, phase;
    float rmu[PGHTCH_MAXP], dx, dy, c, cmid, cmin, cmax, sx, sy;
    float ex, ey, delta, qx, qy, r, rmu1, rmu2, xi, yi, bx, by;
    float dh, xs1, xs2, ys1, ys2, xl, xr, yt, yb, dindx, dindy;

    if (*n < 3)
        return;
    pgqhs_(&angle, &sepn, &phase);
    angle += *da;
    if (sepn == 0.0f)
        return;
    {
        const int units = 1;
        pgqvsz_(&units, &xs1, &xs2, &ys1, &ys2);
    }
    dh = sepn * (fabsf(xs2 - xs1) < fabsf(ys2 - ys1)
                 ? fabsf(xs2 - xs1) : fabsf(ys2 - ys1)) / 100.0f;
    pgqvp_((const int[]){1}, &xs1, &xs2, &ys1, &ys2);
    pgqwin_(&xl, &xr, &yb, &yt);
    if (xr != xl && yt != yb) {
        dindx = (xs2 - xs1) / (xr - xl);
        dindy = (ys2 - ys1) / (yt - yb);
    } else {
        return;
    }
    pgbbuf_();
    dx = cosf(angle / 57.29578f);
    dy = sinf(angle / 57.29578f);
    sx = (-dh) * dy;
    sy = dh * dx;
    bx = phase * sx;
    by = phase * sy;
    cmid = dx * by - dy * bx;
    cmin = dx * y[0] * dindy - dy * x[0] * dindx;
    cmax = cmin;
    for (i = 2; i <= *n; i++) {
        c = dx * y[i - 1] * dindy - dy * x[i - 1] * dindx;
        cmin = c < cmin ? c : cmin;
        cmax = c > cmax ? c : cmax;
    }
    cmin = (cmin - cmid) / dh;
    cmax = (cmax - cmid) / dh;
    nmin = (int)cmin;           /* INT: truncation toward zero */
    if ((float)nmin < cmin)
        nmin = nmin + 1;
    nmax = (int)cmax;
    if ((float)nmax > cmax)
        nmax = nmax - 1;
    for (j = nmin; j <= nmax; j++) {
        qx = bx + (float)j * sx;
        qy = by + (float)j * sy;
        nx = 0;
        ni = *n;
        for (i = 1; i <= *n; i++) {
            ex = (x[i - 1] - x[ni - 1]) * dindx;
            ey = (y[i - 1] - y[ni - 1]) * dindy;
            delta = ex * dy - ey * dx;
            if (fabsf(delta) >= 1e-5f) {
                r = ((qx - x[ni - 1] * dindx) * dy -
                     (qy - y[ni - 1] * dindy) * dx) / delta;
                if (r > 0.0f && r <= 1.0f) {
                    if (nx < maxp)
                        nx++;
                    np[nx - 1] = nx;
                    if (fabsf(dx) > 0.5f) {
                        xi = x[ni - 1] * dindx + r * ex;
                        rmu[nx - 1] = (xi - qx) / dx;
                    } else {
                        yi = y[ni - 1] * dindy + r * ey;
                        rmu[nx - 1] = (yi - qy) / dy;
                    }
                }
            }
            ni = i;
        }
        /* sort intersections by RMU, descending (original DO 40/30) */
        for (ii = 1; ii <= nx - 1; ii++) {
            for (jj = ii + 1; jj <= nx; jj++) {
                if (rmu[np[ii - 1] - 1] < rmu[np[jj - 1] - 1]) {
                    nnp = np[ii - 1];
                    np[ii - 1] = np[jj - 1];
                    np[jj - 1] = nnp;
                }
            }
        }
        /* draw alternate segments */
        ni = 1;
        while (ni < nx) {
            rmu1 = rmu[np[ni - 1] - 1];
            rmu2 = rmu[np[ni] - 1];
            {
                float mx = (qx + rmu1 * dx) / dindx;
                float my = (qy + rmu1 * dy) / dindy;
                pgmove_(&mx, &my);
                mx = (qx + rmu2 * dx) / dindx;
                my = (qy + rmu2 * dy) / dindy;
                pgdraw_(&mx, &my);
            }
            ni += 2;
        }
    }
    pgebuf_();
}
