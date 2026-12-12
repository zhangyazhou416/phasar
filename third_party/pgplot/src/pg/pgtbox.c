/* pgtbox.c -- time/angle-labelled frame (port of src/pgtbox.f:
 * PGTBOX + support routines PGTBX1..PGTBX7).
 *
 * Character-buffer gymnastics follow the original 1-based logic with
 * local indices; FIELD/TMP/TEXT buffers are blank-initialized like the
 * Fortran CHARACTER assignments. */
#include <stdio.h>
#include "pgprot.h"
#include "pgstr.h"
#include "pgsys.h"

#include <math.h>
#include <string.h>

#define PGTBX_MAXTIK 1000

static void pgtbx1_(const char *axis, int *doday, int *dopara,
                    const float *tmin, const float *tmax,
                    float *tick, int *nsub, int *tscale);
static void pgtbx2_(float tock, int nticks, const float ticks[],
                    const int nsubs[], float *tick, int *nsub, int *itick);
static void pgtbx3_(int doday, int npl, int tscale, float tints,
                    int nticmx, int nticks, const float ticks[],
                    const int nsubs[], int itick, char axis, int dopara,
                    const char *str, int str_len, float *tick, int *nsub);
static void pgtbx4_(int doday, const char *suptyp, char axis, int convtl,
                    int first, float tmin, float tmax, int tscale,
                    float tick, int do2, int dopara, int mod24);
static void pgtbx5_(int doday, float tsec, char *asign, int *d, int *h,
                    int *m, float *s);
static void pgtbx6_(int doday, int mod24, int tscale, int dd, int hh,
                    int mm, float ss, int ival[], float *rval,
                    int writ[]);
static void pgtbx7_(const char *suptyp, char signf, char asign,
                    const int ival[], float rval, const int writ[],
                    int sprec, int do2, char *text, int *tlen, int *last);

/* ---- PGTBOX ---- */
void pgtbox_(const char *xopt, const float *xtick, const int *nxsub,
             const char *yopt, const float *ytick, const int *nysub,
             int xopt_len, int yopt_len)
{
    float xtickd = *xtick, ytickd = *ytick;
    float xmin, xmax, ymin, ymax;
    int nxsud = *nxsub, nysud = *nysub;
    char xxopt[15 + 1], yyopt[15 + 1];
    char suptyp[4 + 1];
    int xtime = 0, ytime = 0, first, dodayx, dodayy, do2, dopara, mod24;
    int ipt, tscalx = 0, tscaly = 0;

    pgqwin_(&xmin, &xmax, &ymin, &ymax);

    /* X axis */
    grtoup_(xxopt, xopt, (int)sizeof(xxopt), xopt_len);
    if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'Z')) {
        if (fabsf(xmax - xmin) < 0.001f) {
            grwarn_("PGTBOX: X-axis time interval too small "
                    "(< 1 ms) for time labels", 58);
        } else {
            xtime = 1;
            dodayx = 1;
            if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'Y') ||
                pgstr_index_c(xxopt, (int)sizeof(xxopt), 'D'))
                dodayx = 0;
            dopara = 1;
            pgtbx1_("X", &dodayx, &dopara, &xmin, &xmax, &xtickd,
                    &nxsud, &tscalx);
        }
    }

    /* Y axis */
    grtoup_(yyopt, yopt, (int)sizeof(yyopt), yopt_len);
    if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'Z')) {
        if (fabsf(ymax - ymin) < 0.001f) {
            grwarn_("PGTBOX: Y-axis time interval too small "
                    "(< 1ms) for time labels", 57);
        } else {
            ytime = 1;
            dodayy = 1;
            if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'Y') ||
                pgstr_index_c(yyopt, (int)sizeof(yyopt), 'D'))
                dodayy = 0;
            dopara = 1;
            if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'V'))
                dopara = 0;
            pgtbx1_("Y", &dodayy, &dopara, &ymin, &ymax, &ytickd,
                    &nysud, &tscaly);
        }
    }

    /* Strip L/N/M when time labelling (PGBOX must not write numbers). */
    if (xtime) {
        ipt = pgstr_index_c(xxopt, (int)sizeof(xxopt), 'L');
        if (ipt) xxopt[ipt - 1] = ' ';
        ipt = pgstr_index_c(xxopt, (int)sizeof(xxopt), 'N');
        if (ipt) xxopt[ipt - 1] = ' ';
        ipt = pgstr_index_c(xxopt, (int)sizeof(xxopt), 'M');
        if (ipt) xxopt[ipt - 1] = ' ';
    }
    if (ytime) {
        ipt = pgstr_index_c(yyopt, (int)sizeof(yyopt), 'L');
        if (ipt) yyopt[ipt - 1] = ' ';
        ipt = pgstr_index_c(yyopt, (int)sizeof(yyopt), 'N');
        if (ipt) yyopt[ipt - 1] = ' ';
        ipt = pgstr_index_c(yyopt, (int)sizeof(yyopt), 'M');
        if (ipt) yyopt[ipt - 1] = ' ';
    }

    pgbox_(xxopt, &xtickd, &nxsud, yyopt, &ytickd, &nysud,
           (int)sizeof(xxopt), (int)sizeof(yyopt));

    /* Time labels */
    grtoup_(xxopt, xopt, (int)sizeof(xxopt), xopt_len);
    if (xtime && (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'N') ||
                  pgstr_index_c(xxopt, (int)sizeof(xxopt), 'M'))) {
        first = 1;
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'F'))
            first = 0;
        strcpy(suptyp, "NONE");
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'D'))
            strcpy(suptyp, " DMS");
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'H'))
            strcpy(suptyp, "DHMS");
        do2 = 1;
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'O'))
            do2 = 0;
        dopara = 1;
        mod24 = 0;
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'X'))
            mod24 = 1;
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'N'))
            pgtbx4_(dodayx, suptyp, 'X', 1, first, xmin, xmax, tscalx,
                    xtickd, do2, dopara, mod24);
        if (pgstr_index_c(xxopt, (int)sizeof(xxopt), 'M'))
            pgtbx4_(dodayx, suptyp, 'X', 0, first, xmin, xmax, tscalx,
                    xtickd, do2, dopara, mod24);
    }

    grtoup_(yyopt, yopt, (int)sizeof(yyopt), yopt_len);
    if (ytime && (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'N') ||
                  pgstr_index_c(yyopt, (int)sizeof(yyopt), 'M'))) {
        first = 1;
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'F'))
            first = 0;
        strcpy(suptyp, "NONE");
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'D'))
            strcpy(suptyp, " DMS");
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'H'))
            strcpy(suptyp, "DHMS");
        dopara = 1;
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'V'))
            dopara = 0;
        do2 = 1;
        if (dopara && pgstr_index_c(yyopt, (int)sizeof(yyopt), 'O'))
            do2 = 0;
        mod24 = 0;
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'X'))
            mod24 = 1;
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'N'))
            pgtbx4_(dodayy, suptyp, 'Y', 1, first, ymin, ymax, tscaly,
                    ytickd, do2, dopara, mod24);
        if (pgstr_index_c(yyopt, (int)sizeof(yyopt), 'M'))
            pgtbx4_(dodayy, suptyp, 'Y', 0, first, ymin, ymax, tscaly,
                    ytickd, do2, dopara, mod24);
    }
}

/* ---- PGTBX1 ---- */
static void pgtbx1_(const char *axis, int *doday, int *dopara,
                    const float *tmin, const float *tmax,
                    float *tick, int *nsub, int *tscale)
{
    static const float ticks1[19] = { 0.001f, 0.002f, 0.005f,
        0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.5f,
        1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 10.0f, 15.0f, 20.0f, 30.0f };
    static const int nsubs1[19] = { 4, 4, 2, 4, 4, 2, 4, 4, 2,
                                    4, 4, 3, 4, 5, 3, 2, 3, 2, 3 };
    static const float ticks2[10] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f,
                                      6.0f, 10.0f, 15.0f, 20.0f, 30.0f };
    static const int nsubs2[10] = { 4, 4, 3, 4, 5, 3, 2, 3, 2, 3 };
    static const float ticks3[6] = { 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 12.0f };
    static const int nsubs3[6] = { 4, 4, 3, 4, 3, 2 };
    static const float ticks4[8] = { 1.0f, 2.0f, 3.0f, 4.0f,
                                     5.0f, 6.0f, 8.0f, 9.0f };
    static const int nsubs4[8] = { 4, 4, 3, 4, 5, 3, 4, 3 };
    const int nticmx = 8;
    float tock, tock2, tint, tints, tmins, tmaxs;
    int npl, ntick, itick = 0, strlen_;
    char str[15 + 1];

    (void)axis;
    if (fabsf(*tmin) < 24.0f * 3600.0f && fabsf(*tmax) < 24.0f * 3600.0f)
        *doday = 0;

    tint = fabsf(*tmax - *tmin);
    *tick = fabsf(*tick);
    if (*tick != 0.0f) {
        if (*tick >= tint) {
            grwarn_("PGTBX1: user given tick bigger than time "
                    "interval; will auto-tick", 60);
            *tick = 0.0f;
        } else if (*tick < 0.001f) {
            grwarn_("PGTBX1: user given tick too small (< 1 ms); "
                    "will auto-tick", 60);
            *tick = 0.0f;
        } else {
            if (fmodf(*tick, 60.0f) != 0.0f)
                *tscale = 1;
            else if (fmodf(*tick, 3600.0f) != 0.0f)
                *tscale = 60;
            else if (!*doday)
                *tscale = 3600;
            else if (fmodf(*tick, 24.0f * 3600.0f) != 0.0f)
                *tscale = 3600;
            else
                *tscale = 24 * 3600;
            if (*nsub == 0)
                *nsub = 2;
            return;
        }
    }

    if (tint <= 5 * 60)
        *tscale = 1;
    else if (tint <= 5 * 3600)
        *tscale = 60;
    else {
        if (!*doday) {
            *tscale = 3600;
        } else {
            if (tint <= 5 * 24 * 3600)
                *tscale = 3600;
            else
                *tscale = 3600 * 24;
        }
    }

    tints = tint / (float)*tscale;
    if (*tscale == 1) {
        if (*dopara) {
            if (tints <= 0.01f) {
                ntick = 4;
                strcpy(str, "60.423");
                strlen_ = 6;
            } else if (tints <= 0.1f) {
                ntick = 5;
                strcpy(str, "60.42");
                strlen_ = 5;
            } else if (tints <= 1.0f) {
                ntick = 6;
                strcpy(str, "60.4");
                strlen_ = 4;
            } else {
                ntick = 6;
                strcpy(str, "60s");
                strlen_ = 3;
            }
        } else {
            ntick = 6;
            strcpy(str, " ");
            strlen_ = 1;
        }
        tock = tints / (float)ntick;
        pgtbx2_(tock, 19, ticks1, nsubs1, tick, nsub, &itick);
        pgtbx3_(*doday, 0, *tscale, tints, nticmx, 19, ticks1, nsubs1,
                itick, 'X', *dopara, str, strlen_, tick, nsub);
    } else if (*tscale == 60) {
        ntick = 6;
        tock = tints / (float)ntick;
        pgtbx2_(tock, 10, ticks2, nsubs2, tick, nsub, &itick);
        if (*dopara) {
            strcpy(str, "42m");
            strlen_ = 3;
        } else {
            strcpy(str, " ");
            strlen_ = 1;
        }
        pgtbx3_(*doday, 0, *tscale, tints, nticmx, 10, ticks2, nsubs2,
                itick, 'X', *dopara, str, strlen_, tick, nsub);
    } else {
        if (*tscale == 3600 && *doday) {
            ntick = 6;
            tock = tints / (float)ntick;
            pgtbx2_(tock, 6, ticks3, nsubs3, tick, nsub, &itick);
            if (*dopara) {
                strcpy(str, "42h");
                strlen_ = 3;
            } else {
                strcpy(str, " ");
                strlen_ = 1;
            }
            pgtbx3_(*doday, 0, *tscale, tints, nticmx, 6, ticks3, nsubs3,
                    itick, 'X', *dopara, str, strlen_, tick, nsub);
        } else {
            if (*dopara) {
                tmins = fabsf(*tmin) / (float)*tscale;
                tmaxs = fabsf(*tmax) / (float)*tscale;
                {
                    int mm = nintf_(tints > tmins ? (tints > tmaxs ? tints
                                                                  : tmaxs)
                                                   : (tmins > tmaxs ? tmins
                                                                    : tmaxs));
                    pgnpl_((const int[]){-1}, &mm, &npl);
                }
                if (npl <= 3)
                    ntick = 6;
                else if (npl == 4)
                    ntick = 5;
                else
                    ntick = 4;
                strcpy(str, "345678912");
                memset(str + npl, ' ', (size_t)(10 - npl));
                str[npl] = 'd';
                strlen_ = npl + 1;
            } else {
                strcpy(str, " ");
                strlen_ = 1;
                ntick = 6;
            }
            tock = tints / (float)ntick;
            {
                int mm = nintf_(tock);
                pgnpl_((const int[]){-1}, &mm, &npl);
            }
            tock2 = tock / powf(10.0f, (float)(npl - 1));
            pgtbx2_(tock2, 8, ticks4, nsubs4, tick, nsub, &itick);
            *tick = *tick * powf(10.0f, (float)(npl - 1));
            pgtbx3_(*doday, npl, *tscale, tints, nticmx, 8, ticks4,
                    nsubs4, itick, 'X', *dopara, str, strlen_, tick, nsub);
        }
    }
    *tick = *tick * (float)*tscale;
}

/* ---- PGTBX2 ---- */
static void pgtbx2_(float tock, int nticks, const float ticks[],
                    const int nsubs[], float *tick, int *nsub, int *itick)
{
    int i, nsubd = *nsub;
    float dmin = 1.0e30f, diff;

    for (i = 1; i <= nticks; i++) {
        diff = fabsf(tock - ticks[i - 1]);
        if (diff < dmin) {
            *tick = ticks[i - 1];
            if (nsubd == 0)
                *nsub = nsubs[i - 1];
            *itick = i;
            dmin = diff;
        }
    }
}

/* ---- PGTBX3 ---- */
static void pgtbx3_(int doday, int npl, int tscale, float tints,
                    int nticmx, int nticks, const float ticks[],
                    const int nsubs[], int itick, char axis, int dopara,
                    const char *str, int str_len, float *tick, int *nsub)
{
    int ntick;
    float lens, lenx, leny;

    pglen_((const int[]){4}, str, &lenx, &leny, str_len);
    lens = lenx;
    if ((dopara && axis == 'Y') || (!dopara && axis == 'X'))
        lens = leny;

    if (tscale == 1 || tscale == 60 || (tscale == 3600 && doday)) {
        ntick = (int)(tints / *tick);
        if (itick < nticks &&
            ((dopara && (lens / (float)tscale) > 0.9f * *tick) ||
             ntick > nticmx)) {
            if (ticks[itick] < tints) {
                *nsub = nsubs[itick];
                *tick = ticks[itick];
            }
        }
    } else {
        ntick = (int)(tints / *tick);
        if ((dopara && (lens / (float)tscale) > 0.9f * *tick) ||
            ntick > nticmx) {
            if (itick < nticks) {
                if (ticks[itick] * powf(10.0f, (float)(npl - 1)) < tints) {
                    *nsub = nsubs[itick];
                    *tick = ticks[itick] * powf(10.0f, (float)(npl - 1));
                }
            } else {
                if (ticks[0] * powf(10.0f, (float)npl) < tints) {
                    *nsub = nsubs[0];
                    *tick = ticks[0] * powf(10.0f, (float)npl);
                }
            }
        }
    }
}

/* ---- PGTBX5 ---- */
static void pgtbx5_(int doday, float tsec, char *asign, int *d, int *h,
                    int *m, float *s)
{
    int it;
    *asign = ' ';
    if (tsec < 0.0f)
        *asign = '-';
    /* Fortran: S = MOD(ABS(TSEC),60.0) */
    *s = fmodf(fabsf(tsec), 60.0f);
    it = nintf_(fabsf(tsec) - *s) / 60;
    *m = it % 60;
    it = (it - *m) / 60;
    if (doday) {
        *h = it % 24;
        *d = (it - *h) / 24;
    } else {
        *h = it;
        *d = 0;
    }
}

/* ---- PGTBX6 ---- */
static void pgtbx6_(int doday, int mod24, int tscale, int dd, int hh,
                    int mm, float ss, int ival[], float *rval,
                    int writ[])
{
    int wm;
    ival[0] = dd;
    ival[1] = hh;
    ival[2] = mm;
    *rval = ss;
    if (tscale > 1) {
        wm = nintf_(ss / 60.0f);
        ival[2] += wm;
        if (ival[2] == 60) {
            ival[2] = 0;
            ival[1] = ival[1] + 1;
            if (doday && ival[1] == 24) {
                ival[1] = 0;
                ival[0] = ival[0] + 1;
            }
        }
    }
    if (mod24)
        ival[1] = ival[1] % 24;
    if (tscale == 1) {
        writ[0] = doday;
        writ[1] = 1;
        writ[2] = 1;
        writ[3] = 1;
    } else if (tscale == 60) {
        writ[0] = doday;
        writ[1] = 1;
        writ[2] = 1;
        *rval = 0.0f;
        writ[3] = 0;
    } else if (tscale == 3600) {
        writ[0] = doday;
        writ[1] = 1;
        ival[2] = 0;
        writ[2] = 0;
        *rval = 0.0f;
        writ[3] = 0;
    } else if (tscale == 3600 * 24) {
        writ[0] = 1;
        ival[1] = 0;
        writ[1] = 0;
        ival[2] = 0;
        writ[2] = 0;
        *rval = 0.0f;
        writ[3] = 0;
    }
}

/* ---- PGTBX7 ---- */
static void pgtbx7_(const char *suptyp, char signf, char asign,
                    const int ival[], float rval, const int writ[],
                    int sprec, int do2, char *text, int *tlen, int *last)
{
    int flen, fst, fmax, trlen[3], suppnt, tmpnt, tlen2, ir1, ir2, ip;
    char field[30 + 1], tmp[100 + 1];
    char bsl = '\\';
    char super[4][3][12];
    int i, j;

    for (j = 0; j < 3; j++)
        for (i = 0; i < 4; i++)
            memset(super[i][j], 0, sizeof(super[i][j]));

    *tlen = 0;
    memset(text, ' ', 80);

    strcpy(super[0][0], "\\ud\\d");
    strcpy(super[1][0], "\\uh\\d");
    strcpy(super[2][0], "\\um\\d");
    strcpy(super[3][0], "\\us\\d");
    strcpy(super[0][1], "\\u\\(2199)\\d");
    strcpy(super[1][1], "\\u\\(2729)\\d");
    strcpy(super[2][1], "\\u\\(2727)\\d");
    strcpy(super[3][1], "\\u\\(2728)\\d");
    strcpy(super[0][2], "\\u \\d");
    strcpy(super[1][2], "\\u \\d");
    strcpy(super[2][2], "\\u \\d");
    strcpy(super[3][2], "\\u \\d");

    if (strcmp(suptyp, "DHMS") == 0)
        suppnt = 0;
    else if (strcmp(suptyp, " DMS") == 0)
        suppnt = 1;
    else
        suppnt = 2;

    trlen[0] = 5;
    trlen[1] = 11;
    trlen[2] = 5;

    /* Days field */
    if (writ[0]) {
        *last = *tlen + 1;
        memset(field, ' ', sizeof(field));
        pgnpl_((const int[]){0}, &ival[0], &flen);
        snprintf(field, 7, "%6d", ival[0]);
        fmax = 6;
        fst = fmax - flen + 1;
        tmpnt = 2;
        if (signf == 'D' && asign != ' ')
            tmpnt = 1;
        /* TMP = ASIGN//FIELD(FST:6)//SUPER(1) */
        {
            int p = 0;
            tmp[p++] = asign;
            memcpy(tmp + p, field + fst - 1, (size_t)(fmax - fst + 1));
            p += fmax - fst + 1;
            memcpy(tmp + p, super[0][suppnt], (size_t)trlen[suppnt]);
            p += trlen[suppnt];
            tmp[p] = '\0';
            tlen2 = (2 - tmpnt) + flen + trlen[suppnt];
        }
        memcpy(text + *tlen, tmp + tmpnt - 1, (size_t)tlen2);
        *tlen += tlen2;
    }

    /* Hours field */
    if (writ[1]) {
        *last = *tlen + 1;
        memset(field, ' ', sizeof(field));
        pgnpl_((const int[]){0}, &ival[1], &flen);
        snprintf(field, 7, "%6d", ival[1]);
        fmax = 6;
        fst = fmax - flen + 1;
        if (do2 && flen == 1) {
            flen++;
            fst--;
            field[fst - 1] = '0';
        }
        tmpnt = 2;
        if (signf == 'H' && asign != ' ')
            tmpnt = 1;
        {
            int p = 0;
            tmp[p++] = asign;
            memcpy(tmp + p, field + fst - 1, (size_t)(fmax - fst + 1));
            p += fmax - fst + 1;
            memcpy(tmp + p, super[1][suppnt], (size_t)trlen[suppnt]);
            p += trlen[suppnt];
            tmp[p] = '\0';
            tlen2 = (2 - tmpnt) + flen + trlen[suppnt];
        }
        memcpy(text + *tlen, tmp + tmpnt - 1, (size_t)tlen2);
        *tlen += tlen2;
    }

    /* Minutes field */
    if (writ[2]) {
        *last = *tlen + 1;
        memset(field, ' ', sizeof(field));
        /* WRITE(FIELD,'(I2,A)') IVAL(3), SUPER(3)(1:TRLEN) */
        {
            char tmpf[32];
            int ml = snprintf(tmpf, sizeof(tmpf), "%2d", ival[2]);
            (void)ml;
            memcpy(field, tmpf, 2);
            memcpy(field + 2, super[2][suppnt], (size_t)trlen[suppnt]);
        }
        fmax = 2 + trlen[suppnt];
        fst = 1;
        if (field[fst - 1] == ' ') {
            if (do2)
                field[fst - 1] = '0';
            else
                fst++;
        }
        flen = fmax - fst + 1;
        tmpnt = 2;
        if (signf == 'M' && asign != ' ')
            tmpnt = 1;
        {
            int p = 0;
            tmp[p++] = asign;
            memcpy(tmp + p, field + fst - 1, (size_t)(fmax - fst + 1));
            p += fmax - fst + 1;
            tmp[p] = '\0';
            tlen2 = (2 - tmpnt) + flen;
        }
        memcpy(text + *tlen, tmp + tmpnt - 1, (size_t)tlen2);
        *tlen += tlen2;
    }

    /* Seconds field */
    if (writ[3]) {
        *last = *tlen + 1;
        memset(field, ' ', sizeof(field));
        fst = 1;
        if (sprec >= 1) {
            char backb[3];
            backb[0] = bsl;
            backb[1] = 'b';
            backb[2] = '\0';
            ir1 = (int)rval;                 /* INT: truncation */
            ir2 = nintf_((rval - (float)ir1) *
                         powf(10.0f, (float)sprec));
            /* WRITE(FIELD,'(I2,A1,A,I<n>)') IR1,'.',backb+super,IR2 */
            {
                char tmpf[64];
                int ml = snprintf(tmpf, sizeof(tmpf), "%2d.",
                                  ir1);
                (void)ml;
                memcpy(field, tmpf, 2);
                field[2] = '.';
                memcpy(field + 3, backb, 2);
                memcpy(field + 5, super[3][suppnt], (size_t)trlen[suppnt]);
                switch (sprec) {
                case 1:
                    snprintf(field + 5 + trlen[suppnt], 2, "%1d", ir2);
                    break;
                case 2:
                    snprintf(field + 5 + trlen[suppnt], 3, "%2d", ir2);
                    break;
                default:
                    snprintf(field + 5 + trlen[suppnt], 4, "%3d", ir2);
                    break;
                }
            }
            ip = 5 + trlen[suppnt] + 1;      /* 1-based */
            if (field[ip - 1] == ' ')
                field[ip - 1] = '0';
            if (field[ip] == ' ')
                field[ip] = '0';
            fmax = 1 + 2 + sprec;
            /* Extend FMAX to cover backspace + superscript string
             * (original line 1422: FMAX = FMAX + 2 + TRLEN(SUPPNT)) */
            fmax = fmax + 2 + trlen[suppnt];
        } else {
            char tmpf[32];
            int ml = snprintf(tmpf, sizeof(tmpf), "%2d", nintf_(rval));
            (void)ml;
            memcpy(field, tmpf, 2);
            memcpy(field + 2, super[3][suppnt], (size_t)trlen[suppnt]);
            fmax = 0;
        }
        fmax = fmax + 2 + trlen[suppnt];
        if (field[fst - 1] == ' ') {
            if (do2)
                field[fst - 1] = '0';
            else
                fst++;
        }
        flen = fmax - fst + 1;
        tmpnt = 2;
        if (signf == 'S' && asign != ' ')
            tmpnt = 1;
        {
            int p = 0;
            tmp[p++] = asign;
            memcpy(tmp + p, field + fst - 1, (size_t)(fmax - fst + 1));
            p += fmax - fst + 1;
            tmp[p] = '\0';
            tlen2 = (3 - tmpnt) + flen;
        }
        memcpy(text + *tlen, tmp + tmpnt - 1, (size_t)tlen2);
        *tlen += tlen2;
    }

    /* Trailing blank when no superscripting wanted */
    if (*tlen >= 5 && text[*tlen - 5] == bsl && text[*tlen - 4] == 'u' &&
        text[*tlen - 3] == ' ' && text[*tlen - 2] == bsl &&
        text[*tlen - 1] == 'd')
        *tlen -= 5;
}

/* ---- PGTBX4 ---- */
static void pgtbx4_(int doday, const char *suptyp, char axis, int convtl,
                    int first, float tmin, float tmax, int tscale,
                    float tick, int do2, int dopara, int mod24)
{
    const int maxtik = PGTBX_MAXTIK;
    static float ss[PGTBX_MAXTIK], tfrac[PGTBX_MAXTIK];
    static int dd[PGTBX_MAXTIK], hh[PGTBX_MAXTIK], mm[PGTBX_MAXTIK];
    float time_, xlen, ylen, coord, fjust = 0.0f, rval, disp = 0.0f;
    float xlen2, ylen2;
    int is, sd, nt, izero = 0, ipos = 0, ineg = 0, it, i, j, k, sprec;
    int jst[2], jend[2], tlen, last = 0, ival[3], ivalo[3], ivalz[3];
    int ivalf[3], ivall[3] = {0, 0, 0}, npass, inc, ddl, hhl, mml;
    char asign[PGTBX_MAXTIK], asignl, signf, text[80 + 1], axloc[2 + 1];
    int writ[4];

    (void)xlen2; (void)ylen2; (void)ddl; (void)hhl; (void)mml;

    pgbbuf_();

    sd = 1;
    if (tmax < tmin)
        sd = -1;
    is = 1;
    if (tmin < 0.0f)
        is = -1;

    nt = (int)(tmin / tick);
    if (is * sd == 1 && fabsf(tmin) > fabsf((float)nt) * tick)
        nt = nt + sd;
    time_ = (float)nt * tick;
    if ((sd == 1 && (time_ < tmin || time_ > tmax)) ||
        (sd == -1 && (time_ > tmin || time_ < tmax)))
        return;

    it = 1;
    for (;;) {
        if ((sd == 1 && time_ > (tmax + 1.0e-5f)) ||
            (sd == -1 && time_ < (tmax - 1.0e-5f)))
            break;
        if (it > maxtik) {
            grwarn_("PGTBX4: storage exhausted -- you have"
                    "asked for far too many ticks", 63);
            break;
        }
        pgtbx5_(doday, time_, &asign[it - 1], &dd[it - 1], &hh[it - 1],
                &mm[it - 1], &ss[it - 1]);
        tfrac[it - 1] = (time_ - tmin) / (tmax - tmin);
        if (nt == 0)
            izero = it;
        nt = nt + sd;
        time_ = (float)nt * tick;
        it++;
    }
    it--;

    sprec = 0;
    if (tscale == 1) {
        if (tick < 0.01f)
            sprec = 3;
        else if (tick < 0.1f)
            sprec = 2;
        else if (tick < 1.0f)
            sprec = 1;
    }

    /* First tick label */
    pgtbx6_(doday, mod24, tscale, dd[0], hh[0], mm[0], ss[0], ivalf,
            &rval, writ);
    signf = 'H';
    if (doday)
        signf = 'D';
    pgtbx7_(suptyp, signf, asign[0], ivalf, rval, writ, sprec, do2,
            text, &tlen, &last);

    if (axis == 'X') {
        if (convtl) {
            strcpy(axloc, "B");
            disp = strcmp(suptyp, "NONE") != 0 ? 1.4f : 1.2f;
        } else {
            strcpy(axloc, "T");
            disp = 0.7f;
        }
    } else if (axis == 'Y') {
        if (convtl) {
            strcpy(axloc, "LV");
            if (dopara)
                strcpy(axloc, "L");
            disp = 0.7f;
        } else {
            if (dopara) {
                strcpy(axloc, "R");
                disp = strcmp(suptyp, "NONE") != 0 ? 1.7f : 1.9f;
            } else {
                strcpy(axloc, "RV");
                if (asign[0] != '-' && tmin * tmax < 0.0f) {
                    char tmp[80 + 2];
                    int ml = snprintf(tmp, sizeof(tmp), " -%.*s",
                                      tlen, text);
                    (void)ml;
                    pglen_((const int[]){2}, tmp, &xlen, &ylen, ml);
                } else {
                    char tmp[80 + 2];
                    int ml = snprintf(tmp, sizeof(tmp), " %.*s",
                                      tlen, text);
                    (void)ml;
                    pglen_((const int[]){2}, tmp, &xlen, &ylen, ml);
                }
                pgqcs_((const int[]){2}, &xlen2, &ylen2);
                disp = xlen / xlen2;
            }
        }
    }

    if (first) {
        pglen_((const int[]){5}, text + last - 1, &xlen, &ylen,
               tlen - last + 1);
        if (axis == 'X') {
            coord = tfrac[0] + xlen / 2.0f;
            fjust = 1.0f;
        } else if (axis == 'Y') {
            if (dopara) {
                coord = tfrac[0] + ylen / 2.0f;
                fjust = 1.0f;
            } else {
                fjust = 1.0f;
                coord = tfrac[0];
            }
        }
        pgmtxt_(axloc, &disp, &coord, &fjust, text, (int)strlen(axloc),
                tlen);
    }
    if (it == 1)
        return;

    signf = 'H';
    if (doday)
        signf = 'D';

    if (axis == 'X') {
        fjust = 0.5f;
    } else if (axis == 'Y') {
        if (dopara)
            fjust = 0.5f;
        else
            fjust = 1.0f;
    }

    ipos = 0;
    ineg = 0;
    if (izero != 0) {
        j = izero - 1;
        if (j >= 1) {
            if (asign[j - 1] == '-')
                ineg = j;
            else if (asign[j - 1] == ' ')
                ipos = j;
        }
        j = izero + 1;
        if (j <= it) {
            if (asign[j - 1] == '-')
                ineg = j;
            else if (asign[j - 1] == ' ')
                ipos = j;
        }
    }

    if (izero != 0 && izero != 1) {
        pgtbx6_(doday, mod24, tscale, dd[izero - 1], hh[izero - 1],
                mm[izero - 1], ss[izero - 1], ivalz, &rval, writ);
        if (asign[izero - 2] == ' ')
            asign[izero - 1] = '-';
        pgtbx7_(suptyp, signf, asign[izero - 1], ivalz, rval, writ,
                sprec, do2, text, &tlen, &last);
        coord = tfrac[izero - 1];
        pgmtxt_(axloc, &disp, &coord, &fjust, text, (int)strlen(axloc),
                tlen);
    }

    if (izero == 0) {
        if (sd * is == -1) {
            if ((sd == -1 && time_ <= 0.0f) ||
                (sd == 1 && time_ >= 0.0f))
                time_ = 0.0f;
            pgtbx5_(doday, time_, &asignl, &ddl, &hhl, &mml, &ss[0]);
            /* use scratch: the original passes SSL to PGTBX6 */
            {
                float ssl = ss[0];
                pgtbx6_(doday, mod24, tscale, ddl, hhl, mml, ssl, ivall,
                        &rval, writ);
            }
        }
    }

    jst[1] = 0;
    jend[1] = 0;
    npass = 1;
    if (izero == 0) {
        if (is * sd == 1) {
            jst[0] = 1;
            jend[0] = it;
        } else {
            jst[0] = it;
            jend[0] = 1;
        }
    } else {
        if (ineg == 0 || ipos == 0) {
            jst[0] = izero;
            jend[0] = it;
            if (izero == it)
                jend[0] = 1;
        } else {
            npass = 2;
            jst[0] = izero;
            jend[0] = 1;
            jst[1] = izero;
            jend[1] = it;
        }
    }

    for (i = 1; i <= npass; i++) {
        for (k = 1; k <= 3; k++) {
            ivalo[k - 1] = ivalz[k - 1];
            if (izero == 0) {
                ivalo[k - 1] = ivall[k - 1];
                if (jst[i - 1] == 1)
                    ivalo[k - 1] = ivalf[k - 1];
            }
        }
        inc = 1;
        if (jend[i - 1] < jst[i - 1])
            inc = -1;
        for (j = jst[i - 1]; (inc > 0) ? (j <= jend[i - 1])
                                       : (j >= jend[i - 1]); j += inc) {
            if (j != 1 && j != izero) {
                pgtbx6_(doday, mod24, tscale, dd[j - 1], hh[j - 1],
                        mm[j - 1], ss[j - 1], ival, &rval, writ);
                for (k = 1; k <= 3; k++)
                    if (ival[k - 1] == ivalo[k - 1])
                        writ[k - 1] = 0;
                pgtbx7_(suptyp, signf, asign[j - 1], ival, rval, writ,
                        sprec, do2, text, &tlen, &last);
                coord = tfrac[j - 1];
                pgmtxt_(axloc, &disp, &coord, &fjust, text,
                        (int)strlen(axloc), tlen);
                for (k = 1; k <= 3; k++)
                    ivalo[k - 1] = ival[k - 1];
            }
        }
    }
    pgebuf_();
}
