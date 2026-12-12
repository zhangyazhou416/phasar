/* pgbox1.c -- PGRND and PGBOX1 helpers (ports of src/pgrnd.f and
 * src/pgbox1.f). */
#include "pgprot.h"

#include <math.h>

/* REAL FUNCTION PGRND(X, NSUB) */
float pgrnd_(const float *x, int *nsub)
{
    static const float nice[3] = { 2.0f, 5.0f, 10.0f };
    float frac, pwr, xlog, xx;
    int i, ilog;

    if (*x == 0.0f) {
        *nsub = 2;
        return 0.0f;
    }
    xx = fabsf(*x);
    xlog = log10f(xx);
    ilog = (int)xlog;                    /* Fortran assignment truncates */
    if (xlog < 0.0f)
        ilog = ilog - 1;
    pwr = powf(10.0f, (float)ilog);
    frac = xx / pwr;
    i = 3;
    if (frac <= nice[1])
        i = 2;
    if (frac <= nice[0])
        i = 1;
    *nsub = 5;
    if (i == 1)
        *nsub = 2;
    return (*x < 0.0f ? -1.0f : 1.0f) * pwr * nice[i - 1];
}

void pgbox1_(const float *xa, const float *xb, const float *xd,
             int *i1, int *i2)
{
    float xlo, xhi;
    xlo = (*xa / *xd < *xb / *xd) ? *xa / *xd : *xb / *xd;
    xhi = (*xa / *xd > *xb / *xd) ? *xa / *xd : *xb / *xd;
    *i1 = (int)(xlo >= 0.0f ? xlo + 0.5f : xlo - 0.5f);
    if ((float)*i1 < xlo)
        *i1 = *i1 + 1;
    *i2 = (int)(xhi >= 0.0f ? xhi + 0.5f : xhi - 0.5f);
    if ((float)*i2 > xhi)
        *i2 = *i2 - 1;
}
