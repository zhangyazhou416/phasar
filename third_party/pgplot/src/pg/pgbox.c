/* pgbox.c -- labeled frame around viewport (port of src/pgbox.f).
 * Statement functions RANGE/IRANGE become static helpers. */
#include "pgprot.h"
#include "pgstr.h"

#include <math.h>
#include <string.h>

static int rng_range(float a, float b, float c)
{
    return (a < b && b < c) || (c < b && b < a);
}

static int rng_irange(float a, float b, float c)
{
    return (a <= b && b <= c) || (c <= b && b <= a);
}

/* Fortran INDEX over a blank-padded fixed string. */
static int findex(const char *s, int n, char ch)
{
    int i;
    for (i = 0; i < n; i++)
        if (s[i] == ch)
            return i + 1;
    return 0;
}

void pgbox_(const char *xopt, const float *xtick, const int *nxsub,
            const char *yopt, const float *ytick, const int *nysub,
            int xopt_len, int yopt_len)
{
    static const float tab[9] = { 0.00000f, 0.30103f, 0.47712f,
        0.60206f, 0.69897f, 0.77815f, 0.84510f, 0.90309f, 0.95424f };
    char clbl[20 + 1];
    char opt[64 + 1];
    int xopta, xoptb, xoptc, xoptg, xoptn, xoptm, xoptt, xopts;
    int yopta, yoptb, yoptc, yoptg, yoptn, yoptm, yoptt, yopts;
    int xopti, yopti, yoptv, xoptl, yoptl, xoptp, yoptp;
    int major, xoptls, yoptls;
    float utab[9];
    int i, i1, i2, j, nc, np, nv, ki, clip;
    int nsubx, nsuby, jmax, xnform, ynform;
    float tikl, tikl1, tikl2, xc, yc;
    float xint, xint2, xval, yint, yint2, yval;
    float a = 0.0f, b = 0.0f, c = 0.0f;
    float xndsp, xmdsp, yndsp, ymdsp, ynvdsp, ymvdsp;
    float xblc, xtrc, yblc, ytrc;

    (void)a; (void)b; (void)c;
    if (pgnoto_("PGBOX", 5))
        return;
    pgbbuf_();
    pgqwin_(&xblc, &xtrc, &yblc, &ytrc);

    /* Decode options. */
    grtoup_(opt, xopt, (int)sizeof(opt), xopt_len);
    xopta = findex(opt, (int)sizeof(opt), 'A') &&
            rng_range(yblc, 0.0f, ytrc);
    xoptb = findex(opt, (int)sizeof(opt), 'B') != 0;
    xoptc = findex(opt, (int)sizeof(opt), 'C') != 0;
    xoptg = findex(opt, (int)sizeof(opt), 'G') != 0;
    xopti = findex(opt, (int)sizeof(opt), 'I') != 0;
    xoptl = findex(opt, (int)sizeof(opt), 'L') != 0;
    xoptm = findex(opt, (int)sizeof(opt), 'M') != 0;
    xoptn = findex(opt, (int)sizeof(opt), 'N') != 0;
    xopts = findex(opt, (int)sizeof(opt), 'S') != 0;
    xoptt = findex(opt, (int)sizeof(opt), 'T') != 0;
    xoptp = findex(opt, (int)sizeof(opt), 'P') != 0 && !xopti;
    xnform = 0;
    if (findex(opt, (int)sizeof(opt), '1')) xnform = 1;
    if (findex(opt, (int)sizeof(opt), '2')) xnform = 2;
    grtoup_(opt, yopt, (int)sizeof(opt), yopt_len);
    yopta = findex(opt, (int)sizeof(opt), 'A') &&
            rng_range(xblc, 0.0f, xtrc);
    yoptb = findex(opt, (int)sizeof(opt), 'B') != 0;
    yoptc = findex(opt, (int)sizeof(opt), 'C') != 0;
    yoptg = findex(opt, (int)sizeof(opt), 'G') != 0;
    yopti = findex(opt, (int)sizeof(opt), 'I') != 0;
    yoptl = findex(opt, (int)sizeof(opt), 'L') != 0;
    yoptn = findex(opt, (int)sizeof(opt), 'N') != 0;
    yoptm = findex(opt, (int)sizeof(opt), 'M') != 0;
    yopts = findex(opt, (int)sizeof(opt), 'S') != 0;
    yoptt = findex(opt, (int)sizeof(opt), 'T') != 0;
    yoptv = findex(opt, (int)sizeof(opt), 'V') != 0;
    yoptp = findex(opt, (int)sizeof(opt), 'P') != 0 && !yopti;
    ynform = 0;
    if (findex(opt, (int)sizeof(opt), '1')) ynform = 1;
    if (findex(opt, (int)sizeof(opt), '2')) ynform = 2;

    xndsp = 1.2f; xmdsp = 0.7f; yndsp = 0.7f; ymdsp = 1.2f;
    ynvdsp = 0.7f; ymvdsp = 0.7f;
    if (xopti) { xndsp += 0.3f; xmdsp += 0.3f; }
    if (yopti) {
        yndsp += 0.3f; ymdsp += 0.3f;
        ynvdsp += 0.3f; ymvdsp += 0.3f;
    }

    pgqclp_(&clip);
    pgsclp_((const int[]){0});

    /* Draw box. */
    if (xoptb) {
        grmova_(&xblc, &yblc);
        grlina_(&xtrc, &yblc);
    }
    if (yoptc) {
        grmova_(&xtrc, &yblc);
        grlina_(&xtrc, &ytrc);
    }
    if (xoptc) {
        grmova_(&xtrc, &ytrc);
        grlina_(&xblc, &ytrc);
    }
    if (yoptb) {
        grmova_(&xblc, &ytrc);
        grlina_(&xblc, &yblc);
    }

    /* Draw axes if required. */
    if (xopta && !xoptg) {
        grmova_(&xblc, (const float[]){0.0f});
        grlina_(&xtrc, (const float[]){0.0f});
    }
    if (yopta && !yoptg) {
        grmova_((const float[]){0.0f}, &yblc);
        grlina_((const float[]){0.0f}, &ytrc);
    }

    /* X tick marks. */
    tikl1 = PGXSP(PGID) * 0.6f * (ytrc - yblc) / PGYLEN(PGID);
    if (xopti)
        tikl1 = -tikl1;
    tikl2 = tikl1 * 0.5f;

    utab[0] = 0.0f;
    if (xoptl) {
        xint = (xtrc - xblc) >= 0 ? 1.0f : -1.0f;
        nsubx = 1;
        for (j = 2; j <= 9; j++) {
            utab[j - 1] = tab[j - 1];
            if (xint < 0.0f)
                utab[j - 1] = 1.0f - tab[j - 1];
        }
    } else if (*xtick == 0.0f) {
        float t1 = 7.0f * PGXSP(PGID) / PGXLEN(PGID);
        float t2 = t1 < 0.20f ? t1 : 0.20f;
        float t3 = t2 > 0.05f ? t2 : 0.05f;
        xint = t3 * (xtrc - xblc);
        xint = pgrnd_(&xint, &nsubx);
    } else {
        xint = fsign2(*xtick, xtrc - xblc);
        nsubx = *nxsub > 1 ? *nxsub : 1;
    }
    if (!xopts)
        nsubx = 1;
    xint2 = xint / (float)nsubx;
    xoptls = xoptl && xopts && fabsf(xtrc - xblc) < 2.0f;

    /* Draw X grid. */
    if (xoptg) {
        pgbox1_(&xblc, &xtrc, &xint, &i1, &i2);
        for (i = i1; i <= i2; i++) {
            float xi = (float)i * xint;
            grmova_(&xi, &yblc);
            grlina_(&xi, &ytrc);
        }
    }

    /* Draw X ticks. */
    if (xoptt || xopts) {
        pgbox1_(&xblc, &xtrc, &xint2, &i1, &i2);
        jmax = 1;
        if (xoptl && xopts)
            jmax = 9;
        if (xoptb) {
            for (i = i1 - 1; i <= i2; i++) {
                for (j = 1; j <= jmax; j++) {
                    major = (i % nsubx == 0) && xoptt && j == 1;
                    tikl = tikl2;
                    if (major)
                        tikl = tikl1;
                    xval = (float)(i + utab[j - 1]) * xint2;
                    if (rng_irange(xblc, xval, xtrc)) {
                        if (xoptp && major) {
                            grmova_(&xval, &(float){yblc - tikl2});
                        } else {
                            grmova_(&xval, &yblc);
                        }
                        grlina_(&xval, &(float){yblc + tikl});
                    }
                }
            }
        }
        if (xopta) {
            for (i = i1 - 1; i <= i2; i++) {
                for (j = 1; j <= jmax; j++) {
                    major = (i % nsubx == 0) && xoptt && j == 1;
                    tikl = tikl2;
                    if (major)
                        tikl = tikl1;
                    xval = (float)(i + utab[j - 1]) * xint2;
                    if (rng_irange(xblc, xval, xtrc)) {
                        grmova_(&xval, &(float){-tikl});
                        grlina_(&xval, &(float){tikl});
                    }
                }
            }
        }
        if (xoptc) {
            for (i = i1 - 1; i <= i2; i++) {
                for (j = 1; j <= jmax; j++) {
                    major = (i % nsubx == 0) && xoptt && j == 1;
                    tikl = tikl2;
                    if (major)
                        tikl = tikl1;
                    xval = (float)(i + utab[j - 1]) * xint2;
                    if (rng_irange(xblc, xval, xtrc)) {
                        grmova_(&xval, &(float){ytrc - tikl});
                        grlina_(&xval, &ytrc);
                    }
                }
            }
        }
    }

    /* Write X labels. */
    if (xoptn || xoptm) {
        pgbox1_(&xblc, &xtrc, &xint, &i1, &i2);
        np = (int)log10f(fabsf(xint)) - 4;
        nv = nintf_(xint / powf(10.0f, (float)np));
        while ((i1 * nv) / nv != i1) {
            np++;
            nv = nintf_(xint / powf(10.0f, (float)np));
        }
        for (i = i1; i <= i2; i++) {
            xc = ((float)i * xint - xblc) / (xtrc - xblc);
            if (xoptl) {
                int vv = nintf_((float)i * xint);
                pgnumb_((const int[]){1}, &vv, &xnform, clbl, &nc,
                        (int)sizeof(clbl));
            } else {
                int vv = i * nv;
                pgnumb_(&vv, &np, &xnform, clbl, &nc, (int)sizeof(clbl));
            }
            if (xoptn)
                pgmtxt_("B", &xndsp, &xc, (const float[]){0.5f},
                        clbl, 1, nc);
            if (xoptm)
                pgmtxt_("T", &xmdsp, &xc, (const float[]){0.5f},
                        clbl, 1, nc);
        }
    }

    /* Extra X labels for log axes. */
    if (xoptls) {
        pgbox1_(&xblc, &xtrc, &xint2, &i1, &i2);
        for (i = i1 - 1; i <= i2; i++) {
            for (j = 2; j <= 5; j += 3) {
                xval = (float)(i + utab[j - 1]) * xint2;
                xc = (xval - xblc) / (xtrc - xblc);
                ki = i;
                if (xtrc < xblc)
                    ki++;
                if (rng_irange(xblc, xval, xtrc)) {
                    int vv = nintf_((float)ki * xint2);
                    pgnumb_(&j, &vv, &xnform, clbl, &nc, (int)sizeof(clbl));
                    if (xoptn)
                        pgmtxt_("B", &xndsp, &xc, (const float[]){0.5f},
                                clbl, 1, nc);
                    if (xoptm)
                        pgmtxt_("T", &xmdsp, &xc, (const float[]){0.5f},
                                clbl, 1, nc);
                }
            }
        }
    }

    /* Y tick marks. */
    tikl1 = PGXSP(PGID) * 0.6f * (xtrc - xblc) / PGXLEN(PGID);
    if (yopti)
        tikl1 = -tikl1;
    tikl2 = tikl1 * 0.5f;

    utab[0] = 0.0f;
    if (yoptl) {
        yint = (ytrc - yblc) >= 0 ? 1.0f : -1.0f;
        nsuby = 1;
        for (j = 2; j <= 9; j++) {
            utab[j - 1] = tab[j - 1];
            if (yint < 0.0f)
                utab[j - 1] = 1.0f - tab[j - 1];
        }
    } else if (*ytick == 0.0f) {
        float t1 = 7.0f * PGXSP(PGID) / PGYLEN(PGID);
        float t2 = t1 < 0.20f ? t1 : 0.20f;
        float t3 = t2 > 0.05f ? t2 : 0.05f;
        yint = t3 * (ytrc - yblc);
        yint = pgrnd_(&yint, &nsuby);
    } else {
        yint = fsign2(*ytick, ytrc - yblc);
        nsuby = *nysub > 1 ? *nysub : 1;
    }
    if (!yopts)
        nsuby = 1;
    yint2 = yint / (float)nsuby;
    yoptls = yoptl && yopts && fabsf(ytrc - yblc) < 2.0f;

    /* Draw Y grid. */
    if (yoptg) {
        pgbox1_(&yblc, &ytrc, &yint, &i1, &i2);
        for (i = i1; i <= i2; i++) {
            float yi = (float)i * yint;
            grmova_(&xblc, &yi);
            grlina_(&xtrc, &yi);
        }
    }

    /* Draw Y ticks. */
    if (yoptt || yopts) {
        pgbox1_(&yblc, &ytrc, &yint2, &i1, &i2);
        jmax = 1;
        if (yoptl && yopts)
            jmax = 9;
        if (yoptb) {
            for (i = i1 - 1; i <= i2; i++) {
                for (j = 1; j <= jmax; j++) {
                    major = (i % nsuby == 0) && yoptt && j == 1;
                    tikl = tikl2;
                    if (major)
                        tikl = tikl1;
                    yval = (float)(i + utab[j - 1]) * yint2;
                    if (rng_irange(yblc, yval, ytrc)) {
                        if (yoptp && major) {
                            grmova_(&(float){xblc - tikl2}, &yval);
                        } else {
                            grmova_(&xblc, &yval);
                        }
                        grlina_(&(float){xblc + tikl}, &yval);
                    }
                }
            }
        }
        if (yopta) {
            for (i = i1 - 1; i <= i2; i++) {
                for (j = 1; j <= jmax; j++) {
                    major = (i % nsuby == 0) && yoptt && j == 1;
                    tikl = tikl2;
                    if (major)
                        tikl = tikl1;
                    yval = (float)(i + utab[j - 1]) * yint2;
                    if (rng_irange(yblc, yval, ytrc)) {
                        grmova_(&(float){-tikl}, &yval);
                        grlina_(&(float){tikl}, &yval);
                    }
                }
            }
        }
        if (yoptc) {
            for (i = i1 - 1; i <= i2; i++) {
                for (j = 1; j <= jmax; j++) {
                    major = (i % nsuby == 0) && yoptt && j == 1;
                    tikl = tikl2;
                    if (major)
                        tikl = tikl1;
                    yval = (float)(i + utab[j - 1]) * yint2;
                    if (rng_irange(yblc, yval, ytrc)) {
                        grmova_(&(float){xtrc - tikl}, &yval);
                        grlina_(&xtrc, &yval);
                    }
                }
            }
        }
    }

    /* Write Y labels. */
    if (yoptn || yoptm) {
        pgbox1_(&yblc, &ytrc, &yint, &i1, &i2);
        np = (int)log10f(fabsf(yint)) - 4;
        nv = nintf_(yint / powf(10.0f, (float)np));
        while ((i1 * nv) / nv != i1) {
            np++;
            nv = nintf_(yint / powf(10.0f, (float)np));
        }
        for (i = i1; i <= i2; i++) {
            yc = ((float)i * yint - yblc) / (ytrc - yblc);
            if (yoptl) {
                int vv = nintf_((float)i * yint);
                pgnumb_((const int[]){1}, &vv, &ynform, clbl, &nc,
                        (int)sizeof(clbl));
            } else {
                int vv = i * nv;
                pgnumb_(&vv, &np, &ynform, clbl, &nc, (int)sizeof(clbl));
            }
            if (yoptv) {
                if (yoptn)
                    pgmtxt_("LV", &ynvdsp, &yc, (const float[]){1.0f},
                            clbl, 2, nc);
                if (yoptm)
                    pgmtxt_("RV", &ymvdsp, &yc, (const float[]){0.0f},
                            clbl, 2, nc);
            } else {
                if (yoptn)
                    pgmtxt_("L", &yndsp, &yc, (const float[]){0.5f},
                            clbl, 1, nc);
                if (yoptm)
                    pgmtxt_("R", &ymdsp, &yc, (const float[]){0.5f},
                            clbl, 1, nc);
            }
        }
    }

    /* Extra Y labels for log axes. */
    if (yoptls) {
        pgbox1_(&yblc, &ytrc, &yint2, &i1, &i2);
        for (i = i1 - 1; i <= i2; i++) {
            for (j = 2; j <= 5; j += 3) {
                yval = (float)(i + utab[j - 1]) * yint2;
                yc = (yval - yblc) / (ytrc - yblc);
                ki = i;
                if (yblc > ytrc)
                    ki++;
                if (rng_irange(yblc, yval, ytrc)) {
                    int vv = nintf_((float)ki * yint2);
                    pgnumb_(&j, &vv, &ynform, clbl, &nc, (int)sizeof(clbl));
                    if (yoptv) {
                        if (yoptn)
                            pgmtxt_("LV", &ynvdsp, &yc,
                                    (const float[]){1.0f}, clbl, 2, nc);
                        if (yoptm)
                            pgmtxt_("RV", &ymvdsp, &yc,
                                    (const float[]){0.0f}, clbl, 2, nc);
                    } else {
                        if (yoptn)
                            pgmtxt_("L", &yndsp, &yc, (const float[]){0.5f},
                                    clbl, 1, nc);
                        if (yoptm)
                            pgmtxt_("R", &ymdsp, &yc, (const float[]){0.5f},
                                    clbl, 1, nc);
                    }
                }
            }
        }
    }

    pgsclp_(&clip);
    pgebuf_();
}
