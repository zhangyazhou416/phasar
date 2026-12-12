/* pgqvp.c -- inquire viewport size/position (port of src/pgqvp.f). */
#include "pgprot.h"

static void pgq_units(const int *units, float *sx, float *sy)
{
    if (*units == 0) {
        *sx = PGXSZ(PGID);
        *sy = PGYSZ(PGID);
    } else if (*units == 1) {
        *sx = PGXPIN(PGID);
        *sy = PGYPIN(PGID);
    } else if (*units == 2) {
        *sx = PGXPIN(PGID) / 25.4f;
        *sy = PGYPIN(PGID) / 25.4f;
    } else if (*units == 3) {
        *sx = 1.0f;
        *sy = 1.0f;
    } else {
        grwarn_("Illegal value for parameter UNITS in routine PGQVP", 54);
        *sx = PGXSZ(PGID);
        *sy = PGYSZ(PGID);
    }
}

void pgqvp_(const int *units, float *x1, float *x2, float *y1, float *y2)
{
    float sx, sy;
    (void)pgnoto_("PGQVP", 5);
    pgq_units(units, &sx, &sy);
    *x1 = PGXVP(PGID) / sx;
    *x2 = (PGXVP(PGID) + PGXLEN(PGID)) / sx;
    *y1 = PGYVP(PGID) / sy;
    *y2 = (PGYVP(PGID) + PGYLEN(PGID)) / sy;
}

void pgqvsz_(const int *units, float *x1, float *x2, float *y1, float *y2)
{
    float sx, sy;
    if (pgnoto_("PGQVSZ", 6)) {
        *x1 = 0.0f; *x2 = 0.0f; *y1 = 0.0f; *y2 = 0.0f;
        return;
    }
    pgq_units(units, &sx, &sy);
    *x1 = 0.0f;
    *x2 = PGXSZ(PGID) / sx;
    *y1 = 0.0f;
    *y2 = PGYSZ(PGID) / sy;
}

void pgqwin_(float *x1, float *x2, float *y1, float *y2)
{
    (void)pgnoto_("PGQWIN", 6);
    *x1 = PGXBLC(PGID);
    *x2 = PGXTRC(PGID);
    *y1 = PGYBLC(PGID);
    *y2 = PGYTRC(PGID);
}
