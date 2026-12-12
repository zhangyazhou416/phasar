/* pgvstd.c -- define standard viewport (port of src/pgvstd.f). */
#include "pgprot.h"

void pgvstd_(void)
{
    float xleft, xright, ybot, ytop, r;
    if (pgnoto_("PGVSIZ", 6))
        return;
    r = 4.0f * PGYSP(PGID);
    xleft  = r / PGXPIN(PGID);
    xright = xleft + (PGXSZ(PGID) - 2.0f * r) / PGXPIN(PGID);
    ybot   = r / PGYPIN(PGID);
    ytop   = ybot + (PGYSZ(PGID) - 2.0f * r) / PGYPIN(PGID);
    pgvsiz_(&xleft, &xright, &ybot, &ytop);
}
