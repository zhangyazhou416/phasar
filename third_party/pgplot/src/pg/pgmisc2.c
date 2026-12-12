/* pgmisc2.c -- PGPIXL, PGFUNX, PGFUNY, PGFUNT, PGIDEN, PGLDEV,
 * PGSAVE/PGUNSA, PGSCRL, PGSHLS, PGQCR, PGAXLG, PGTICK
 * (ports of the same-named src/pg*.f). */
#include "pgprot.h"
#include <stdio.h>
#include "pgstr.h"
#include "pgsys.h"

#include <math.h>
#include <string.h>


/* ---- PGFUNX (FY: float (*)(float *)) ---- */
void pgfunx_(float (*fy)(const float *), const int *n,
             const float *xmin, const float *xmax, const int *pgflag)
{
    const int maxp = 1000;
    int i, nn;
    float y[1001], dt, dy;
    float ymin, ymax;
    float xv;

    if (*n < 1)
        return;
    dt = (*xmax - *xmin) / (float)*n;
    pgbbuf_();
    if (*pgflag != 0) {
        xv = *xmin;
        pgmove_(&xv, &(float){fy(&xv)});
        for (i = 1; i <= *n; i++) {
            xv = *xmin + (float)i * dt;
            pgdraw_(&xv, &(float){fy(&xv)});
        }
    } else {
        nn = *n < maxp ? *n : maxp;
        xv = *xmin;
        y[0] = fy(&xv);
        ymin = y[0];
        ymax = y[0];
        for (i = 1; i <= nn; i++) {
            xv = *xmin + dt * (float)i;
            y[i] = fy(&xv);
            if (y[i] < ymin) ymin = y[i];
            if (y[i] > ymax) ymax = y[i];
        }
        dy = 0.05f * (ymax - ymin);
        if (dy == 0.0f) {
            ymin -= 1.0f;
            ymax += 1.0f;
        } else {
            ymin -= dy;
            ymax += dy;
        }
        pgenv_(xmin, xmax, &ymin, &ymax, (const int[]){0}, (const int[]){0});
        xv = *xmin;
        pgmove_(&xv, &y[0]);
        for (i = 1; i <= nn; i++) {
            xv = *xmin + dt * (float)i;
            pgdraw_(&xv, &y[i]);
        }
    }
    pgebuf_();
}

/* ---- PGFUNY (FX: float (*)(float *)) ---- */
void pgfuny_(float (*fx)(const float *), const int *n,
             const float *ymin, const float *ymax, const int *pgflag)
{
    const int maxp = 1000;
    int i;
    float x[1001], y[1001], dt;
    float xmin, xmax;

    if (*n < 1 || *n > maxp) {
        grwarn_("PGFUNY: invalid arguments", 24);
        return;
    }
    pgbbuf_();
    dt = (*ymax - *ymin) / (float)*n;
    {
        float yv = *ymin;
        x[0] = fx(&yv);
    }
    y[0] = *ymin;
    xmin = x[0];
    xmax = x[0];
    for (i = 1; i <= *n; i++) {
        float yv = *ymin + dt * (float)i;
        x[i] = fx(&yv);
        y[i] = yv;
        if (x[i] < xmin) xmin = x[i];
        if (x[i] > xmax) xmax = x[i];
    }
    dt = 0.05f * (xmax - xmin);
    if (dt == 0.0f) {
        xmin -= 1.0f;
        xmax += 1.0f;
    } else {
        xmin -= dt;
        xmax += dt;
    }
    if (*pgflag == 0)
        pgenv_(&xmin, &xmax, ymin, ymax, (const int[]){0}, (const int[]){0});
    pgmove_(&x[0], &y[0]);
    for (i = 1; i <= *n; i++)
        pgdraw_(&x[i], &y[i]);
    pgebuf_();
}

/* ---- PGFUNT (FX, FY: float (*)(float *)) ---- */
void pgfunt_(float (*fx)(const float *), float (*fy)(const float *),
             const int *n, const float *tmin, const float *tmax,
             const int *pgflag)
{
    const int maxp = 1000;
    int i;
    float x[1001], y[1001], dt;
    float xmin, xmax, ymin, ymax;
    float tv;

    if (*n < 1 || *n > maxp) {
        grwarn_("PGFUNT: invalid arguments", 24);
        return;
    }
    pgbbuf_();
    dt = (*tmax - *tmin) / (float)*n;
    tv = *tmin;
    x[0] = fx(&tv);
    y[0] = fy(&tv);
    xmin = x[0]; xmax = x[0];
    ymin = y[0]; ymax = y[0];
    for (i = 1; i <= *n; i++) {
        tv = *tmin + dt * (float)i;
        x[i] = fx(&tv);
        y[i] = fy(&tv);
        if (x[i] < xmin) xmin = x[i];
        if (x[i] > xmax) xmax = x[i];
        if (y[i] < ymin) ymin = y[i];
        if (y[i] > ymax) ymax = y[i];
    }
    dt = 0.05f * (xmax - xmin);
    if (dt == 0.0f) { xmin -= 1.0f; xmax += 1.0f; }
    else { xmin -= dt; xmax += dt; }
    dt = 0.05f * (ymax - ymin);
    if (dt == 0.0f) { ymin -= 1.0f; ymax += 1.0f; }
    else { ymin -= dt; ymax += dt; }
    if (*pgflag == 0)
        pgenv_(&xmin, &xmax, &ymin, &ymax, (const int[]){0}, (const int[]){0});
    pgmove_(&x[0], &y[0]);
    for (i = 1; i <= *n; i++)
        pgdraw_(&x[i], &y[i]);
    pgebuf_();
}

/* ---- PGIDEN ---- */
void pgiden_(void)
{
    int l, m, cf, ci, lw;
    char text[64 + 1];
    float d, ch;

    pgbbuf_();
    gruser_(text, &l, (int)sizeof(text));
    /* TEXT(L+1:) = ' ' */
    memset(text + l, ' ', (size_t)(sizeof(text) - l));
    grdate_(text + l + 1, &m, (int)sizeof(text) - l - 1);
    l = l + 1 + m;
    pgqcf_(&cf);
    pgqci_(&ci);
    pgqlw_(&lw);
    pgqch_(&ch);
    pgscf_((const int[]){1});
    pgsci_((const int[]){1});
    pgslw_((const int[]){1});
    pgsch_((const float[]){0.6f});
    grlen_(text, &d, l);
    grtext_((const int[]){0}, (const float[]){0.0f}, (const int[]){1},
            &(float){PGXSZ(PGID) - d - 2.0f},
            &(float){2.0f + PGYSZ(PGID) / 130.0f}, text, l);
    pgscf_(&cf);
    pgsci_(&ci);
    pgslw_(&lw);
    pgsch_(&ch);
    pgebuf_();
}

/* ---- PGLDEV ---- */
void pgldev_(void)
{
    char gver[16 + 1];
    int l;
    char t[10 + 1], d[64 + 1];
    int i, n, tlen, dlen, inter;

    pginit_();
    pgqinf_("VERSION", gver, &l, 7, (int)sizeof(gver));
    {
        char msg[128];
        int ml = snprintf(msg, sizeof(msg),
            "PGPLOT %.*s Copyright 1997 California Institute of Technology",
            l, gver);
        grmsg_(msg, ml);
    }
    pgqndt_(&n);
    grmsg_("Interactive devices:", 20);
    for (i = 1; i <= n; i++) {
        pgqdt_(&i, t, &tlen, d, &dlen, &inter,
               (int)sizeof(t), (int)sizeof(d));
        if (tlen > 0 && inter == 1) {
            char msg[128];
            int ml = snprintf(msg, sizeof(msg), "   %.*s %.*s",
                              tlen, t, dlen, d);
            grmsg_(msg, ml);
        }
    }
    grmsg_("Non-interactive file formats:", 29);
    for (i = 1; i <= n; i++) {
        pgqdt_(&i, t, &tlen, d, &dlen, &inter,
               (int)sizeof(t), (int)sizeof(d));
        if (tlen > 0 && inter == 0) {
            char msg[128];
            int ml = snprintf(msg, sizeof(msg), "   %.*s %.*s",
                              tlen, t, dlen, d);
            grmsg_(msg, ml);
        }
    }
}

/* ---- PGSAVE / PGUNSA (original ENTRY pair -> two functions) ---- */
#define PGSAVE_MAXS 20
static int pgsave_lev = 0;
static int pgsave_cf[PGSAVE_MAXS], pgsave_ci[PGSAVE_MAXS];
static int pgsave_fs[PGSAVE_MAXS], pgsave_ls[PGSAVE_MAXS];
static int pgsave_lw[PGSAVE_MAXS], pgsave_ahfs[PGSAVE_MAXS];
static int pgsave_tbg[PGSAVE_MAXS], pgsave_clp[PGSAVE_MAXS];
static float pgsave_ch[PGSAVE_MAXS], pgsave_pos[2][PGSAVE_MAXS];
static float pgsave_ahang[PGSAVE_MAXS], pgsave_ahbarb[PGSAVE_MAXS];
static float pgsave_hsa[PGSAVE_MAXS], pgsave_hss[PGSAVE_MAXS];
static float pgsave_hsp[PGSAVE_MAXS];

void pgsave_(void)
{
    if (pgsave_lev >= PGSAVE_MAXS) {
        grwarn_("Too many unmatched calls to PGSAVE", 33);
    } else {
        int lev = ++pgsave_lev;
        pgqcf_(&pgsave_cf[lev - 1]);
        pgqch_(&pgsave_ch[lev - 1]);
        pgqci_(&pgsave_ci[lev - 1]);
        pgqfs_(&pgsave_fs[lev - 1]);
        pgqls_(&pgsave_ls[lev - 1]);
        pgqlw_(&pgsave_lw[lev - 1]);
        pgqpos_(&pgsave_pos[0][lev - 1], &pgsave_pos[1][lev - 1]);
        pgqah_(&pgsave_ahfs[lev - 1], &pgsave_ahang[lev - 1],
               &pgsave_ahbarb[lev - 1]);
        pgqtbg_(&pgsave_tbg[lev - 1]);
        pgqhs_(&pgsave_hsa[lev - 1], &pgsave_hss[lev - 1],
               &pgsave_hsp[lev - 1]);
        pgqclp_(&pgsave_clp[lev - 1]);
    }
}

void pgunsa_(void)
{
    if (pgsave_lev <= 0) {
        grwarn_("PGUNSA: nothing has been saved", 28);
    } else {
        int lev = pgsave_lev;
        pgscf_(&pgsave_cf[lev - 1]);
        pgsch_(&pgsave_ch[lev - 1]);
        pgsci_(&pgsave_ci[lev - 1]);
        pgsfs_(&pgsave_fs[lev - 1]);
        pgsls_(&pgsave_ls[lev - 1]);
        pgslw_(&pgsave_lw[lev - 1]);
        pgmove_(&pgsave_pos[0][lev - 1], &pgsave_pos[1][lev - 1]);
        pgsah_(&pgsave_ahfs[lev - 1], &pgsave_ahang[lev - 1],
               &pgsave_ahbarb[lev - 1]);
        pgstbg_(&pgsave_tbg[lev - 1]);
        pgshs_(&pgsave_hsa[lev - 1], &pgsave_hss[lev - 1],
               &pgsave_hsp[lev - 1]);
        pgsclp_(&pgsave_clp[lev - 1]);
        pgsave_lev--;
    }
}

/* ---- PGSCRL ---- */
void pgscrl_(const float *dx, const float *dy)
{
    float x1, x2, y1, y2, ddx, ddy;
    int ndx, ndy;

    if (pgnoto_("PGSCRL", 6))
        return;
    ndx = nintf_(*dx * PGXSCL(PGID));
    ndy = nintf_(*dy * PGYSCL(PGID));
    if (ndx != 0 || ndy != 0) {
        pgbbuf_();
        ddx = (float)ndx / PGXSCL(PGID);
        ddy = (float)ndy / PGYSCL(PGID);
        x1 = PGXBLC(PGID);
        x2 = PGXTRC(PGID);
        y1 = PGYBLC(PGID);
        y2 = PGYTRC(PGID);
        PGXBLC(PGID) = x1 + ddx;
        PGXTRC(PGID) = x2 + ddx;
        PGYBLC(PGID) = y1 + ddy;
        PGYTRC(PGID) = y2 + ddy;
        pgvw_();
        grscrl_(&ndx, &ndy);
        pgebuf_();
    }
}

/* ---- PGSHLS ---- */
void pgshls_(const int *ci, const float *ch, const float *cl,
             const float *cs)
{
    float cr, cg, cb;
    grxrgb_(ch, cl, cs, &cr, &cg, &cb);
    grscr_(ci, &cr, &cg, &cb);
}

/* ---- PGQCR ---- */
void pgqcr_(const int *ci, float *cr, float *cg, float *cb)
{
    grqcr_(ci, cr, cg, cb);
}

/* ---- PGAXLG + PGTICK ---- */
void pgtick_(const float *x1, const float *y1, const float *x2,
             const float *y2, const float *v, const float *tikl,
             const float *tikr, const float *disp, const float *orient,
             const char *str, int str_len)
{
    float x, y, xv1, xv2, yv1, yv2, xw1, xw2, yw1, yw2;
    float xpmm, ypmm, lenmm, angle, xch, ych;
    float tikx, tiky, fjust, d = *disp, or_;

    if (*x1 == *x2 && *y1 == *y2)
        return;
    pgqcs_((const int[]){2}, &xch, &ych);
    pgqvp_((const int[]){2}, &xv1, &xv2, &yv1, &yv2);
    pgqwin_(&xw1, &xw2, &yw1, &yw2);
    xpmm = (xw2 - xw1) / (xv2 - xv1);
    ypmm = (yw2 - yw1) / (yv2 - yv1);
    {
        float ddx = *x2 - *x1;
        float ddy = *y2 - *y1;
        float rx = ddx / xpmm;
        float ry = ddy / ypmm;
        lenmm = sqrtf(rx * rx + ry * ry);
        angle = atan2f(ry, rx) * 57.29577951f;
    }
    tikx = (*y1 - *y2) * xch * xpmm / (lenmm * ypmm);
    tiky = (*x2 - *x1) * xch * ypmm / (lenmm * xpmm);
    x = *x1 + *v * (*x2 - *x1);
    y = *y1 + *v * (*y2 - *y1);
    pgmove_(&(float){x - *tikr * tikx}, &(float){y - *tikr * tiky});
    pgdraw_(&(float){x + *tikl * tikx}, &(float){y + *tikl * tiky});
    if (grtrim_(str, str_len) < 1)
        return;
    or_ = fmodf(*orient, 360.0f);
    if (or_ < 0.0f)
        or_ += 360.0f;
    if (or_ > 45.0f && or_ <= 135.0f) {
        fjust = 0.0f;
        if (d < 0.0f)
            fjust = 1.0f;
    } else if (or_ > 135.0f && or_ <= 225.0f) {
        fjust = 0.5f;
        if (d < 0.0f)
            d -= 1.0f;
    } else if (or_ > 225.0f && or_ <= 315.0f) {
        angle += 90.0f;
        fjust = 1.0f;
        if (d < 0.0f)
            fjust = 0.0f;
    } else {
        fjust = 0.5f;
        if (d > 0.0f)
            d += 1.0f;
    }
    pgptxt_(&(float){x - d * tikx}, &(float){y - d * tiky},
            &(float){angle - or_}, &fjust, str, str_len);
}

void pgaxlg_(const char *opt, const float *x1, const float *y1,
             const float *x2, const float *y2, const float *v1,
             const float *v2, const float *step, const float *dmajl,
             const float *dmajr, const float *fmin, const float *disp,
             const float *orient, int opt_len)
{
    static const float tab[9] = { 0.00000f, 0.30103f, 0.47712f,
        0.60206f, 0.69897f, 0.77815f, 0.84510f, 0.90309f, 0.95424f };
    float v, vmin, vmax, dvmaj, dvmin;
    int i, k, k1, k2, llab, nsubt = 0, clip, form;
    int xlab, optn;
    char label[32 + 1];

    if (*x1 == *x2 && *y1 == *y2)
        return;
    if (*v1 == *v2)
        return;
    optn = pgstr_index_c(opt, opt_len, 'N') ||
           pgstr_index_c(opt, opt_len, 'n');
    form = 0;
    if (pgstr_index_c(opt, opt_len, '1')) form = 1;
    if (pgstr_index_c(opt, opt_len, '2')) form = 2;
    if (*step > 0.5f) {
        dvmaj = nintf_(*step);
    } else {
        float a = 0.20f * fabsf(*v1 - *v2);
        dvmaj = pgrnd_(&a, &nsubt);
        if (dvmaj < 1.0f)
            dvmaj = 1.0f;
    }
    dvmin = 1.0f;
    nsubt = (int)(dvmaj / dvmin);
    pgbbuf_();
    pgqclp_(&clip);
    pgsclp_((const int[]){0});
    pgmove_(x1, y1);
    pgdraw_(x2, y2);
    vmin = *v1 < *v2 ? *v1 : *v2;
    vmax = *v1 > *v2 ? *v1 : *v2;
    k1 = (int)(vmin / dvmin);            /* INT: truncation */
    if (dvmin * (float)k1 < vmin)
        k1++;
    k2 = (int)(vmax / dvmin);
    if (dvmin * (float)k2 > vmax)
        k2--;
    xlab = (k2 - k1) <= 2;
    for (k = k1; k <= k2; k++) {
        v = ((float)k * dvmin - *v1) / (*v2 - *v1);
        if (k % nsubt == 0) {
            if (optn) {
                int vv = nintf_((float)k * dvmin);
                pgnumb_((const int[]){1}, &vv, &form, label, &llab,
                        (int)sizeof(label));
            } else {
                pgstr_assign(label, (int)sizeof(label), " ", 1);
                llab = 1;
            }
            pgtick_(x1, y1, x2, y2, &v, dmajl, dmajr, disp, orient,
                    label, llab);
        } else {
            pgtick_(x1, y1, x2, y2, &v, &(float){*dmajl * *fmin},
                    &(float){*dmajr * *fmin}, (const float[]){0.0f},
                    orient, " ", 1);
        }
    }
    if (nsubt == 1) {
        for (k = k1 - 1; k <= k2 + 1; k++) {
            for (i = 2; i <= 9; i++) {
                v = ((float)k * dvmin + tab[i - 1] - *v1) / (*v2 - *v1);
                if (v >= 0.0f && v <= 1.0f) {
                    if (optn && xlab && (i == 2 || i == 5)) {
                        int vv = nintf_((float)k * dvmin);
                        pgnumb_(&i, &vv, &form, label, &llab,
                                (int)sizeof(label));
                    } else {
                        pgstr_assign(label, (int)sizeof(label), " ", 1);
                        llab = 1;
                    }
                    pgtick_(x1, y1, x2, y2, &v,
                            &(float){*dmajl * *fmin},
                            &(float){*dmajr * *fmin}, disp, orient,
                            label, llab);
                }
            }
        }
    }
    pgsclp_(&clip);
    pgebuf_();
}

/* ---- PGPIXL ---- */
void pgpixl_(const int ia[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *x1, const float *x2, const float *y1,
             const float *y2)
{
    if (pgnoto_("PGPIXL", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 > *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 > *j2) {
        grwarn_("PGPIXL: invalid range I1:I2, J1:J2", 34);
    } else {
        pgbbuf_();
        grpixl_(ia, idim, jdim, i1, i2, j1, j2, x1, x2, y1, y2);
        pgebuf_();
    }
}
