/* pgcons.c -- PGCONS, PGCONB, PGCONF (ports of the same-named src/pg*.f).
 * Fast cell-based contouring without tracing. */
#include <stdlib.h>
#include "pgstr.h"
#include "pgprot.h"

void pgcons_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float c[], const int *nc, const float tr[])
{
    static const int idelt[6] = { 0, -1, -1, 0, 0, -1 };
    static const int ioff[8] = { -2, -2, -1, -1, 0, 0, 1, 1 };
    static const int joff[8] = { 0, -1, -2, 1, -2, 1, -1, 0 };
    int i, ic, icorn, j, k, npt;
    int itmp, jtmp, ilo = 0, itot = 0, ienc;
    float ctr, delta, dval[5], xx, yy, x[4], y[4];

    if (pgnoto_("PGCONS", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 >= *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 >= *j2)
        return;
    if (*nc == 0)
        return;
    pgbbuf_();
    for (j = *j1 + 1; j <= *j2; j++) {
        for (i = *i1 + 1; i <= *i2; i++) {
            dval[0] = a[(j - 1) * *idim + (i - 2)];
            dval[1] = a[(j - 2) * *idim + (i - 2)];
            dval[2] = a[(j - 2) * *idim + (i - 1)];
            dval[3] = a[(j - 1) * *idim + (i - 1)];
            dval[4] = dval[0];
            for (ic = 1; ic <= abs(*nc); ic++) {
                ctr = c[ic - 1];
                npt = 0;
                for (icorn = 1; icorn <= 4; icorn++) {
                    if ((dval[icorn - 1] < ctr && dval[icorn] < ctr) ||
                        (dval[icorn - 1] >= ctr && dval[icorn] >= ctr))
                        continue;
                    npt++;
                    delta = (ctr - dval[icorn - 1]) /
                            (dval[icorn] - dval[icorn - 1]);
                    if (icorn == 1 || icorn == 3) {
                        xx = (float)(i + idelt[icorn]);
                        yy = (float)(j + idelt[icorn - 1]) +
                             delta * (float)(idelt[icorn] - idelt[icorn - 1]);
                    } else {
                        xx = (float)(i + idelt[icorn]) +
                             delta * (float)(idelt[icorn + 1] - idelt[icorn]);
                        yy = (float)(j + idelt[icorn - 1]);
                    }
                    x[npt - 1] = tr[0] + tr[1] * xx + tr[2] * yy;
                    y[npt - 1] = tr[3] + tr[4] * xx + tr[5] * yy;
                }
                if (npt == 2) {
                    pgmove_(&x[0], &y[0]);
                    pgdraw_(&x[1], &y[1]);
                } else if (npt == 4) {
                    itot = 0;
                    ilo = 0;
                    for (k = 1; k <= 8; k++) {
                        itmp = i + ioff[k - 1];
                        jtmp = j + joff[k - 1];
                        if (itmp < *i1 || itmp > *i2) continue;
                        if (jtmp < *j1 || jtmp > *j2) continue;
                        itot++;
                        if (a[(jtmp - 1) * *idim + (itmp - 1)] < ctr)
                            ilo++;
                    }
                    ienc = 1;
                    if (ilo < itot / 2)
                        ienc = -1;
                    if ((ienc < 0 && dval[0] < ctr) ||
                        (ienc > 0 && dval[0] >= ctr)) {
                        pgmove_(&x[0], &y[0]);
                        pgdraw_(&x[1], &y[1]);
                    } else {
                        pgmove_(&x[1], &y[1]);
                        pgdraw_(&x[0], &y[0]);
                    }
                }
            }
        }
    }
    pgebuf_();
}

void pgconb_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float c[], const int *nc, const float tr[],
             const float *blank)
{
    static const int idelt[6] = { 0, -1, -1, 0, 0, -1 };
    static const int ioff[8] = { -2, -2, -1, -1, 0, 0, 1, 1 };
    static const int joff[8] = { 0, -1, -2, 1, -2, 1, -1, 0 };
    int i, ic, icorn, j, k, npt;
    int itmp, jtmp, ilo = 0, itot = 0, ienc;
    float ctr, delta, dval[5], xx, yy, x[4], y[4];

    if (pgnoto_("PGCONB", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 >= *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 >= *j2)
        return;
    if (*nc == 0)
        return;
    pgbbuf_();
    for (j = *j1 + 1; j <= *j2; j++) {
        for (i = *i1 + 1; i <= *i2; i++) {
            dval[0] = a[(j - 1) * *idim + (i - 2)];
            dval[1] = a[(j - 2) * *idim + (i - 2)];
            dval[2] = a[(j - 2) * *idim + (i - 1)];
            dval[3] = a[(j - 1) * *idim + (i - 1)];
            dval[4] = dval[0];
            if (dval[0] == *blank || dval[1] == *blank ||
                dval[2] == *blank || dval[3] == *blank)
                continue;
            for (ic = 1; ic <= abs(*nc); ic++) {
                ctr = c[ic - 1];
                npt = 0;
                for (icorn = 1; icorn <= 4; icorn++) {
                    if ((dval[icorn - 1] < ctr && dval[icorn] < ctr) ||
                        (dval[icorn - 1] >= ctr && dval[icorn] >= ctr))
                        continue;
                    npt++;
                    delta = (ctr - dval[icorn - 1]) /
                            (dval[icorn] - dval[icorn - 1]);
                    if (icorn == 1 || icorn == 3) {
                        xx = (float)(i + idelt[icorn]);
                        yy = (float)(j + idelt[icorn - 1]) +
                             delta * (float)(idelt[icorn] - idelt[icorn - 1]);
                    } else {
                        xx = (float)(i + idelt[icorn]) +
                             delta * (float)(idelt[icorn + 1] - idelt[icorn]);
                        yy = (float)(j + idelt[icorn - 1]);
                    }
                    x[npt - 1] = tr[0] + tr[1] * xx + tr[2] * yy;
                    y[npt - 1] = tr[3] + tr[4] * xx + tr[5] * yy;
                }
                if (npt == 2) {
                    pgmove_(&x[0], &y[0]);
                    pgdraw_(&x[1], &y[1]);
                } else if (npt == 4) {
                    itot = 0;
                    ilo = 0;
                    for (k = 1; k <= 8; k++) {
                        itmp = i + ioff[k - 1];
                        jtmp = j + joff[k - 1];
                        if (itmp < *i1 || itmp > *i2) continue;
                        if (jtmp < *j1 || jtmp > *j2) continue;
                        itot++;
                        if (a[(jtmp - 1) * *idim + (itmp - 1)] < ctr)
                            ilo++;
                    }
                    ienc = 1;
                    if (ilo < itot / 2)
                        ienc = -1;
                    if ((ienc < 0 && dval[0] < ctr) ||
                        (ienc > 0 && dval[0] >= ctr)) {
                        pgmove_(&x[0], &y[0]);
                        pgdraw_(&x[1], &y[1]);
                    } else {
                        pgmove_(&x[1], &y[1]);
                        pgdraw_(&x[0], &y[0]);
                    }
                }
            }
        }
    }
    pgebuf_();
}

void pgconf_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *c1, const float *c2, const float tr[])
{
    static const int idelt[6] = { 0, -1, -1, 0, 0, -1 };
    int i, j, ic, npt, lev;
    float dval[5], x[8], y[8], delta, xx, yy, c, r;

    if (pgnoto_("PGCONF", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 >= *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 >= *j2)
        return;
    if (*c1 >= *c2)
        return;
    pgbbuf_();
    for (j = *j1 + 1; j <= *j2; j++) {
        for (i = *i1 + 1; i <= *i2; i++) {
            dval[0] = a[(j - 1) * *idim + (i - 2)];
            dval[1] = a[(j - 2) * *idim + (i - 2)];
            dval[2] = a[(j - 2) * *idim + (i - 1)];
            dval[3] = a[(j - 1) * *idim + (i - 1)];
            dval[4] = dval[0];
            npt = 0;
            for (ic = 1; ic <= 4; ic++) {
                if (dval[ic - 1] >= *c1 && dval[ic - 1] < *c2) {
                    npt++;
                    xx = (float)(i + idelt[ic]);
                    yy = (float)(j + idelt[ic - 1]);
                    x[npt - 1] = tr[0] + tr[1] * xx + tr[2] * yy;
                    y[npt - 1] = tr[3] + tr[4] * xx + tr[5] * yy;
                }
                r = dval[ic] - dval[ic - 1];
                if (r == 0.0f) continue;
                for (lev = 1; lev <= 2; lev++) {
                    if (r > 0.0f)
                        c = lev == 1 ? *c1 : *c2;
                    else
                        c = lev == 1 ? *c2 : *c1;
                    delta = (c - dval[ic - 1]) / r;
                    if (delta > 0.0f && delta < 1.0f) {
                        if (ic == 1 || ic == 3) {
                            xx = (float)(i + idelt[ic]);
                            yy = (float)(j + idelt[ic - 1]) +
                                 delta * (float)(idelt[ic] - idelt[ic - 1]);
                        } else {
                            xx = (float)(i + idelt[ic]) +
                                 delta * (float)(idelt[ic + 1] - idelt[ic]);
                            yy = (float)(j + idelt[ic - 1]);
                        }
                        npt++;
                        x[npt - 1] = tr[0] + tr[1] * xx + tr[2] * yy;
                        y[npt - 1] = tr[3] + tr[4] * xx + tr[5] * yy;
                    }
                }
            }
            if (npt >= 3)
                pgpoly_(&npt, x, y);
        }
    }
    pgebuf_();
}

/* ---- PGCONL: contour labelling ---- */
extern void pgcl_(const int *k, const float *x, const float *y,
                  const float *z);

void pgconl_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *c, const float tr[], const char *label,
             const int *intval, const int *minint, int label_len)
{
    int i;
    float cl[1];
    if (pgnoto_("PGCONL", 6))
        return;
    for (i = 0; i < 6; i++)
        pg_pg.trans[i] = tr[i];
    pg_pg.pgcint = *intval;
    pg_pg.pgcmin = *minint;
    pgstr_assign(pg_pg.pgclab, sizeof(pg_pg.pgclab), label, label_len);
    cl[0] = *c;
    pgconx_(a, idim, jdim, i1, i2, j1, j2, cl, (const int[]){1}, pgcl_);
}
