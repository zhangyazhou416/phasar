/* pgvsiz.c -- set viewport (inches) (port of src/pgvsiz.f). */
#include "pgprot.h"

void pgvsiz_(const float *xleft, const float *xright,
             const float *ybot, const float *ytop)
{
    if (pgnoto_("PGVSIZ", 6))
        return;
    if (*xleft >= *xright || *ybot >= *ytop) {
        grwarn_("PGVSIZ ignored: invalid arguments", 31);
        return;
    }
    PGXLEN(PGID) = (*xright - *xleft) * PGXPIN(PGID);
    PGYLEN(PGID) = (*ytop - *ybot) * PGYPIN(PGID);
    PGXVP(PGID) = *xleft * PGXPIN(PGID);
    PGYVP(PGID) = *ybot * PGYPIN(PGID);
    PGXOFF(PGID) = PGXVP(PGID) + (float)(PGNXC(PGID) - 1) * PGXSZ(PGID);
    PGYOFF(PGID) = PGYVP(PGID) +
                   (float)(PGNY(PGID) - PGNYC(PGID)) * PGYSZ(PGID);
    pgvw_();
}
