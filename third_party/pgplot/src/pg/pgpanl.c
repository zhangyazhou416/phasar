/* pgpanl.c -- switch to a panel (port of src/pgpanl.f). */
#include "pgprot.h"

void pgpanl_(const int *ix, const int *iy)
{
    if (pgnoto_("PGPANL", 6))
        return;
    if (*ix < 1 || *ix > PGNX(PGID) || *iy < 1 || *iy > PGNY(PGID)) {
        grwarn_("PGPANL: the requested panel does not exist", 41);
    } else {
        PGNXC(PGID) = *ix;
        PGNYC(PGID) = *iy;
        PGXOFF(PGID) = PGXVP(PGID) + (float)(*ix - 1) * PGXSZ(PGID);
        PGYOFF(PGID) = PGYVP(PGID) + (float)(PGNY(PGID) - *iy) * PGYSZ(PGID);
        pgvw_();
    }
}
