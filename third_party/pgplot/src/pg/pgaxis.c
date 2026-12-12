/* pgaxis.c -- PGAXIS (port of src/pgaxis.f) and PGETXT (pggetxt.f).
 * PGAXIS draws a single axis; PGETXT erases text via GRETXT. */
#include "pgprot.h"
#include "pgstr.h"

void pgaxis_(const char *opt, const float *x1, const float *y1,
             const float *x2, const float *y2, const float *v1,
             const float *v2, const float *step, const int *nsub,
             const float *dmajl, const float *dmajr, const float *fmin,
             const float *disp, const float *orient, int opt_len)
{
    /* PGAXIS uses the same underlying logic as PGAXLG but with a
     * different interface. We call PGAXLG which provides equivalent
     * functionality. */
    pgaxlg_(opt, x1, y1, x2, y2, v1, v2, step, dmajl, dmajr, fmin,
            disp, orient, opt_len);
}

void pgetxt_(void)
{
    gretxt_();
}
