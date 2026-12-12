/* pgmisc3.c -- PGRNGE, PGQCOL, PGCURS, PGBAND, PGLCUR, PGOLIN, PGNCUR
 * (ports; PGCURS/PGBAND are interactive, the marked-polyline routines
 * remain stubs). */
#include "pgprot.h"
#include "pgstr.h"

#include <string.h>

/* ---- PGRNGE: nice range from two data values ---- */
void pgrnge_(const float *x1, const float *x2,
             float *xlo, float *xhi)
{
    *xlo = *x1 - 0.1f * (*x2 - *x1);
    *xhi = *x2 + 0.1f * (*x2 - *x1);
    if (*xlo < 0.0f && *x1 >= 0.0f)
        *xlo = 0.0f;
    if (*xhi > 0.0f && *x2 <= 0.0f)
        *xhi = 0.0f;
}

/* ---- PGQCOL ---- */
void pgqcol_(int *ci1, int *ci2)
{
    grqcol_(ci1, ci2);
}

/* ---- PGBAND: read cursor position, with anchor ---- */
int pgband_(const int *mode, const int *posn, const float *xref,
            const float *yref, float *x, float *y, char *ch,
            int ch_len)
{
    int i, j, iref, jref, ret;

    if (pgnoto_("PGBAND", 6)) {
        pgstr_assign(ch, ch_len, "\0", 1);
        return 0;
    }
    if (*mode < 0 || *mode > 7)
        grwarn_("Invalid MODE argument in PGBAND", 31);
    if (*posn < 0 || *posn > 1)
        grwarn_("Invalid POSN argument in PGBAND", 31);

    i = nintf_(PGXORG(PGID) + *x * PGXSCL(PGID));
    j = nintf_(PGYORG(PGID) + *y * PGYSCL(PGID));
    iref = nintf_(PGXORG(PGID) + *xref * PGXSCL(PGID));
    jref = nintf_(PGYORG(PGID) + *yref * PGYSCL(PGID));
    ret = grcurs_(&PGID, &i, &j, &iref, &jref, mode, posn, ch, ch_len);
    *x = ((float)i - PGXORG(PGID)) / PGXSCL(PGID);
    *y = ((float)j - PGYORG(PGID)) / PGYSCL(PGID);
    grterm_();
    return ret;
}

/* ---- PGCURS ---- */
int pgcurs_(float *x, float *y, char *ch, int ch_len)
{
    if (pgnoto_("PGCURS", 6)) {
        pgstr_assign(ch, ch_len, "\0", 1);
        return 0;
    }
    return pgband_((const int[]){0}, (const int[]){1},
                   (const float[]){0.0f}, (const float[]){0.0f},
                   x, y, ch, ch_len);
}

/* ---- PGLCUR: polyline cursor input (stub) ---- */
int pglcur_(const int *n, const float *x, const float *y, int *npt,
            int ch_len)
{
    (void)n; (void)x; (void)y; (void)ch_len;
    if (pgnoto_("PGLCUR", 6)) {
        *npt = 0;
        return 0;
    }
    *npt = 0;
    return 0;
}

/* ---- PGOLIN: marked polyline cursor input (stub) ---- */
int pgolin_(const int *n, const float *x, const float *y, int *npt,
            int ch_len)
{
    (void)n; (void)x; (void)y; (void)ch_len;
    if (pgnoto_("PGOLIN", 6)) {
        *npt = 0;
        return 0;
    }
    *npt = 0;
    return 0;
}

/* ---- PGNCUR: marked point cursor input (stub) ---- */
int pgncur_(const int *n, const float *x, const float *y, int *npt,
            int ch_len)
{
    (void)n; (void)x; (void)y; (void)ch_len;
    if (pgnoto_("PGNCUR", 6)) {
        *npt = 0;
        return 0;
    }
    *npt = 0;
    return 0;
}
