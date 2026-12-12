/* pgswin.c -- set window (port of src/pgswin.f). */
#include "pgprot.h"

void pgswin_(const float *x1, const float *x2,
             const float *y1, const float *y2)
{
    if (pgnoto_("PGSWIN", 6))
        return;
    if (*x1 == *x2) {
        grwarn_("invalid x limits in PGSWIN: X1 = X2.", 33);
    } else if (*y1 == *y2) {
        grwarn_("invalid y limits in PGSWIN: Y1 = Y2.", 33);
    } else {
        PGXBLC(PGID) = *x1;
        PGXTRC(PGID) = *x2;
        PGYBLC(PGID) = *y1;
        PGYTRC(PGID) = *y2;
        pgvw_();
    }
}
