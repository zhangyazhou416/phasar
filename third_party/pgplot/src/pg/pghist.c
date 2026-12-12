/* pghist.c -- histogram and related: PGHIST, PGHIS1, PGBIN, PGCIRC,
 * PGARRO, PGVECT (ports of the same-named src/pg*.f). */
#include "pgprot.h"

#include <math.h>

#define PGHIST_MAXBIN 200

/* REAL FUNCTION PGHIS1(X, NELMX, CENTER, IXV) */
float pghis1_(const float x[], const int *nelmx, const int *center,
              const int *ixv)
{
    float xn = 0.0f;
    if (*center) {
        if (*ixv > 1 && *ixv <= *nelmx) {
            xn = (x[*ixv - 2] + x[*ixv - 1]) * 0.5f;
        } else if (*ixv <= 1) {
            xn = x[0] - 0.5f * (x[1] - x[0]) *
                 (float)(3 - 2 * *ixv);
        } else if (*ixv > *nelmx) {
            xn = x[*nelmx - 1] + 0.5f * (x[*nelmx - 1] - x[*nelmx - 2]) *
                 (float)((*ixv - *nelmx) * 2 - 1);
        }
    } else {
        if (*ixv >= 1 && *ixv <= *nelmx) {
            xn = x[*ixv - 1];
        } else if (*ixv < 1) {
            xn = x[0] - (x[1] - x[0]) * (float)(1 - *ixv);
        } else if (*ixv > *nelmx) {
            xn = x[*nelmx - 1] + (x[*nelmx - 1] - x[*nelmx - 2]) *
                 (float)(*ixv - *nelmx);
        }
    }
    return xn;
}

void pghist_(const int *n, const float data[], const float *datmin,
             const float *datmax, const int *nbin, const int *pgflag)
{
    const int maxbin = PGHIST_MAXBIN;
    int num[PGHIST_MAXBIN];
    int i, ibin, nummax = 0, junk;
    float binsiz;
    float rndx, cur, prev, xlo, xhi, ylo, yhi;

    if (*n < 1 || *datmax <= *datmin || *nbin < 1 || *nbin > maxbin) {
        grwarn_("PGHIST: invalid arguments", 21);
        return;
    }
    if (pgnoto_("PGHIST", 6))
        return;
    pgbbuf_();
    for (ibin = 1; ibin <= *nbin; ibin++)
        num[ibin - 1] = 0;
    for (i = 1; i <= *n; i++) {
        ibin = (int)((data[i - 1] - *datmin) / (*datmax - *datmin) *
                     (float)*nbin + 1.0f);
        if (ibin >= 1 && ibin <= *nbin)
            num[ibin - 1]++;
    }
    for (ibin = 1; ibin <= *nbin; ibin++)
        if (num[ibin - 1] > nummax)
            nummax = num[ibin - 1];
    binsiz = (*datmax - *datmin) / (float)*nbin;
    xlo = *datmin;
    xhi = *datmax;
    ylo = 0.0f;
    rndx = 1.01f * (float)nummax;
    yhi = pgrnd_(&rndx, &junk);
    if (*pgflag % 2 == 0)
        pgenv_(&xlo, &xhi, &ylo, &yhi, (const int[]){0}, (const int[]){0});
    if (*pgflag / 2 == 0) {
        prev = 0.0f;
        xhi = *datmin;
        grmova_(datmin, (const float[]){0.0f});
        for (ibin = 1; ibin <= *nbin; ibin++) {
            cur = (float)num[ibin - 1];
            xlo = xhi;
            xhi = *datmin + (float)ibin * binsiz;
            if (cur == 0.0f) {
                /* continue */
            } else if (cur <= prev) {
                grmova_(&xlo, &cur);
                grlina_(&xhi, &cur);
            } else {
                grmova_(&xlo, &prev);
                grlina_(&xlo, &cur);
                grlina_(&xhi, &cur);
            }
            grlina_(&xhi, (const float[]){0.0f});
            prev = cur;
        }
    } else if (*pgflag / 2 == 1) {
        prev = 0.0f;
        xhi = *datmin;
        for (ibin = 1; ibin <= *nbin; ibin++) {
            cur = (float)num[ibin - 1];
            xlo = xhi;
            xhi = *datmin + (float)ibin * binsiz;
            if (cur != 0.0f)
                pgrect_(&xlo, &xhi, (const float[]){0.0f}, &cur);
        }
    } else if (*pgflag / 2 == 2) {
        prev = 0.0f;
        grmova_(datmin, (const float[]){0.0f});
        xhi = *datmin;
        for (ibin = 1; ibin <= *nbin; ibin++) {
            cur = (float)num[ibin - 1];
            xlo = xhi;
            xhi = *datmin + (float)ibin * binsiz;
            if (cur == 0.0f && prev == 0.0f) {
                grmova_(&xhi, (const float[]){0.0f});
            } else {
                grlina_(&xlo, &cur);
                if (cur != 0.0f)
                    grlina_(&xhi, &cur);
                else
                    grmova_(&xhi, &cur);
            }
            prev = cur;
        }
    }
    pgebuf_();
}

void pgcirc_(const float *xcent, const float *ycent, const float *radius)
{
    const int maxpts = 72;
    int npts, i, radpix;
    float angle;
    float x[72], y[72];

    {
        float rmax = PGXSCL(PGID) > PGYSCL(PGID) ? PGXSCL(PGID)
                                                 : PGYSCL(PGID);
        radpix = nintf_(*radius * rmax);
    }
    npts = 8;
    if (radpix < maxpts) {
        if (radpix > npts)
            npts = radpix;
    } else {
        npts = maxpts;
    }
    if (npts < 8)
        npts = 8;
    for (i = 1; i <= npts; i++) {
        angle = (float)i * 360.0f / (float)npts / 57.3f;
        x[i - 1] = *xcent + *radius * cosf(angle);
        y[i - 1] = *ycent + *radius * sinf(angle);
    }
    pgpoly_(&npts, x, y);
}

void pgarro_(const float *x1, const float *y1,
             const float *x2, const float *y2)
{
    int ahfs, fs;
    float dx, dy, xv1, xv2, yv1, yv2, xl, xr, yb, yt, dindx, dindy;
    float xinch, yinch, rinch, ca, sa, so, co, yp, xp, ym, xm, dhx, dhy;
    float px[4], py[4];
    float ahangl, ahvent, semang, ch, dh, xs1, xs2, ys1, ys2;

    pgbbuf_();
    pgqah_(&ahfs, &ahangl, &ahvent);
    pgqfs_(&fs);
    pgsfs_(&ahfs);
    dx = *x2 - *x1;
    dy = *y2 - *y1;
    pgqch_(&ch);
    pgqvsz_((const int[]){1}, &xs1, &xs2, &ys1, &ys2);
    {
        float m = fabsf(xs2 - xs1) < fabsf(ys2 - ys1)
                  ? fabsf(xs2 - xs1) : fabsf(ys2 - ys1);
        dh = ch * m / 40.0f;
    }
    pgmove_(x2, y2);
    if (dh > 0.0f) {
        if (dx != 0.0f || dy != 0.0f) {
            pgqvp_((const int[]){1}, &xv1, &xv2, &yv1, &yv2);
            pgqwin_(&xl, &xr, &yb, &yt);
            if (xr != xl && yt != yb) {
                dindx = (xv2 - xv1) / (xr - xl);
                dindy = (yv2 - yv1) / (yt - yb);
                dhx = dh / dindx;
                dhy = dh / dindy;
                xinch = dx * dindx;
                yinch = dy * dindy;
                rinch = sqrtf(xinch * xinch + yinch * yinch);
                ca = xinch / rinch;
                sa = yinch / rinch;
                semang = ahangl / 2.0f / 57.296f;
                so = sinf(semang);
                co = -cosf(semang);
                xp = dhx * (ca * co - sa * so);
                yp = dhy * (sa * co + ca * so);
                xm = dhx * (ca * co + sa * so);
                ym = dhy * (sa * co - ca * so);
                px[0] = *x2;
                py[0] = *y2;
                px[1] = *x2 + xp;
                py[1] = *y2 + yp;
                px[2] = *x2 + 0.5f * (xp + xm) * (1.0f - ahvent);
                py[2] = *y2 + 0.5f * (yp + ym) * (1.0f - ahvent);
                px[3] = *x2 + xm;
                py[3] = *y2 + ym;
                pgpoly_((const int[]){4}, px, py);
                pgmove_(&px[2], &py[2]);
            }
        }
    }
    pgdraw_(x1, y1);
    pgmove_(x2, y2);
    pgsfs_(&fs);
    pgebuf_();
}

void pgbin_(const int *nbin, const float x[], const float data[],
            const int *center)
{
    float tx[4], ty[4];
    int ibin;
    if (*nbin < 2)
        return;
    if (pgnoto_("PGBIN", 5))
        return;
    pgbbuf_();
    if (*center) {
        tx[1] = (3.0f * x[0] - x[1]) / 2.0f;
        ty[1] = data[0];
        tx[2] = (x[0] + x[1]) / 2.0f;
        ty[2] = ty[1];
        grvct0_((const int[]){2}, (const int[]){0}, (const int[]){2},
                &tx[1], &ty[1]);
        for (ibin = 2; ibin <= *nbin - 1; ibin++) {
            tx[0] = tx[2];
            tx[1] = tx[0];
            tx[2] = (x[ibin - 1] + x[ibin]) / 2.0f;
            ty[0] = ty[2];
            ty[1] = data[ibin - 1];
            ty[2] = ty[1];
            grvct0_((const int[]){2}, (const int[]){0}, (const int[]){3},
                    tx, ty);
        }
        tx[0] = tx[2];
        tx[1] = tx[0];
        tx[2] = (3.0f * x[*nbin - 1] - x[*nbin - 2]) / 2.0f;
        ty[0] = ty[2];
        ty[1] = data[*nbin - 1];
        ty[2] = ty[1];
        grvct0_((const int[]){2}, (const int[]){0}, (const int[]){3},
                tx, ty);
    } else {
        tx[1] = x[0];
        ty[1] = data[0];
        tx[2] = x[1];
        ty[2] = ty[1];
        grvct0_((const int[]){2}, (const int[]){0}, (const int[]){2},
                &tx[1], &ty[1]);
        for (ibin = 2; ibin <= *nbin; ibin++) {
            tx[0] = tx[2];
            tx[1] = tx[0];
            if (ibin == *nbin)
                tx[2] = 2.0f * x[*nbin - 1] - x[*nbin - 2];
            else
                tx[2] = x[ibin];
            ty[0] = ty[2];
            ty[1] = data[ibin - 1];
            ty[2] = ty[1];
            grvct0_((const int[]){2}, (const int[]){0}, (const int[]){3},
                    tx, ty);
        }
    }
    pgebuf_();
}

/* Statement-function equivalents of pgvect.f.  Plain C helpers: the
 * nested-function form is a GCC extension that Apple clang rejects. */
static float pgv_xf(const float tr[], int i, int j)
{
    return tr[0] + tr[1] * i + tr[2] * j;
}

static float pgv_yf(const float tr[], int i, int j)
{
    return tr[3] + tr[4] * i + tr[5] * j;
}

void pgvect_(const float a[], const float b[], const int *idim,
             const int *jdim, const int *i1, const int *i2,
             const int *j1, const int *j2, const float *c,
             const int *nc, const float tr[], const float *blank)
{
    int i, j;
    float x, y, x1, y1, x2, y2;
    float cc = *c;
    (void)x; (void)y;

    if (*i1 < 1 || *i2 > *idim || *i1 >= *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 >= *j2)
        return;
    if (cc == 0.0f) {
        for (j = *j1; j <= *j2; j++) {
            for (i = *i1; i <= *i2; i++) {
                if (a[(j - 1) * *idim + (i - 1)] != *blank &&
                    b[(j - 1) * *idim + (i - 1)] != *blank) {
                    float av = a[(j - 1) * *idim + (i - 1)];
                    float bv = b[(j - 1) * *idim + (i - 1)];
                    float v = sqrtf(av * av + bv * bv);
                    if (v > cc)
                        cc = v;
                }
            }
        }
        if (cc == 0.0f)
            return;
        {
            float s1 = sqrtf(tr[1] * tr[1] + tr[2] * tr[2]);
            float s2 = sqrtf(tr[4] * tr[4] + tr[5] * tr[5]);
            float smin = s1 < s2 ? s1 : s2;
            cc = smin / cc;
        }
    }
    pgbbuf_();
    for (j = *j1; j <= *j2; j++) {
        for (i = *i1; i <= *i2; i++) {
            float av = a[(j - 1) * *idim + (i - 1)];
            float bv = b[(j - 1) * *idim + (i - 1)];
            if (!(av == *blank && bv == *blank)) {
                if (*nc < 0) {
                    x2 = pgv_xf(tr, i, j);
                    y2 = pgv_yf(tr, i, j);
                    x1 = x2 - av * cc;
                    y1 = y2 - bv * cc;
                } else if (*nc == 0) {
                    x2 = pgv_xf(tr, i, j) + 0.5f * av * cc;
                    y2 = pgv_yf(tr, i, j) + 0.5f * bv * cc;
                    x1 = x2 - av * cc;
                    y1 = y2 - bv * cc;
                } else {
                    x1 = pgv_xf(tr, i, j);
                    y1 = pgv_yf(tr, i, j);
                    x2 = x1 + av * cc;
                    y2 = y1 + bv * cc;
                }
                pgarro_(&x1, &y1, &x2, &y2);
            }
        }
    }
    pgebuf_();
}
