/* pgsubp.c -- subdivide view surface into panels
 * (port of src/pgsubp.f). */
#include "pgprot.h"

void pgsubp_(const int *nxsub, const int *nysub)
{
    float ch, xfsz, yfsz;
    float xvp1, xvp2, yvp1, yvp2;

    if (pgnoto_("PGSUBP", 6))
        return;
    pgqch_(&ch);
    pgqvp_((const int[]){0}, &xvp1, &xvp2, &yvp1, &yvp2);
    xfsz = (float)PGNX(PGID) * PGXSZ(PGID);
    yfsz = (float)PGNY(PGID) * PGYSZ(PGID);
    PGROWS(PGID) = (*nxsub >= 0);
    PGNX(PGID) = (*nxsub < 0 ? -*nxsub : *nxsub);
    if (PGNX(PGID) < 1)
        PGNX(PGID) = 1;
    PGNY(PGID) = (*nysub < 0 ? -*nysub : *nysub);
    if (PGNY(PGID) < 1)
        PGNY(PGID) = 1;
    PGXSZ(PGID) = xfsz / (float)PGNX(PGID);
    PGYSZ(PGID) = yfsz / (float)PGNY(PGID);
    PGNXC(PGID) = PGNX(PGID);
    PGNYC(PGID) = PGNY(PGID);
    pgsch_(&ch);
    pgsvp_(&xvp1, &xvp2, &yvp1, &yvp2);
}
