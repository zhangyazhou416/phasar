/* pglen.c -- PGLEN and PGNPL (ports of src/pglen.f and src/pgnpl.f). */
#include "pgprot.h"
#include "pgsys.h"

#include <math.h>

void pglen_(const int *units, const char *string, float *xl, float *yl,
            int string_len)
{
    float d;
    if (pgnoto_("PGLEN", 5))
        return;
    grlen_(string, &d, string_len);
    if (*units == 0) {
        *xl = d / PGXSZ(PGID);
        *yl = d / PGYSZ(PGID);
    } else if (*units == 1) {
        *xl = d / PGXPIN(PGID);
        *yl = d / PGYPIN(PGID);
    } else if (*units == 2) {
        *xl = 25.4f * d / PGXPIN(PGID);
        *yl = 25.4f * d / PGYPIN(PGID);
    } else if (*units == 3) {
        *xl = d;
        *yl = d;
    } else if (*units == 4) {
        *xl = d / fabsf(PGXSCL(PGID));
        *yl = d / fabsf(PGYSCL(PGID));
    } else if (*units == 5) {
        *xl = d / PGXLEN(PGID);
        *yl = d / PGYLEN(PGID);
    } else {
        grwarn_("Illegal value for UNITS in routine PGLEN", 40);
    }
}

void pgnpl_(const int *nmax, const int *n, int *npl)
{
    if (*n == 0) {
        *npl = 1;
    } else {
        *npl = (int)log10f((float)(*n < 0 ? -*n : *n)) + 1;
    }
    if (*n < 0)
        *npl = *npl + 1;
    if (*nmax > 0 && *npl > *nmax)
        grwarn_("PGNPL: output conversion error likely; "
                "number too big for format", 61);
}
