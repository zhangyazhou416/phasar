/* pgsch.c -- set character height (port of src/pgsch.f). */
#include "pgprot.h"

void pgsch_(const float *size)
{
    float xc, xcnew, yc, xs, ys;
    if (pgnoto_("PGSCH", 5))
        return;
    grchsz_(&PGID, &xc, &yc, &xs, &ys);
    if (PGXSZ(PGID) / PGXPIN(PGID) > PGYSZ(PGID) / PGYPIN(PGID)) {
        xcnew = *size * xc * PGYSZ(PGID) / ys / 40.0f;
    } else {
        xcnew = *size * xc * (PGXSZ(PGID) * PGYPIN(PGID) / PGXPIN(PGID))
                / ys / 40.0f;
    }
    grsetc_(&PGID, &xcnew);
    PGXSP(PGID) = xs * xcnew / xc;
    PGYSP(PGID) = ys * xcnew / xc;
    PGCHSZ(PGID) = *size;
}
