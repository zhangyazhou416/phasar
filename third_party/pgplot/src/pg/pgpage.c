/* pgpage.c -- advance to new page (port of src/pgpage.f). */
#include "pgprot.h"

void pgpage_(void)
{
    char str[16];
    int inter;
    float dum1, dum2, xs, ys, xvp1, xvp2, yvp1, yvp2;

    if (pgnoto_("PGPAGE", 6))
        return;
    if (PGROWS(PGID)) {
        PGNXC(PGID) = PGNXC(PGID) + 1;
        if (PGNXC(PGID) > PGNX(PGID)) {
            PGNXC(PGID) = 1;
            PGNYC(PGID) = PGNYC(PGID) + 1;
            if (PGNYC(PGID) > PGNY(PGID))
                PGNYC(PGID) = 1;
        }
    } else {
        PGNYC(PGID) = PGNYC(PGID) + 1;
        if (PGNYC(PGID) > PGNY(PGID)) {
            PGNYC(PGID) = 1;
            PGNXC(PGID) = PGNXC(PGID) + 1;
            if (PGNXC(PGID) > PGNX(PGID))
                PGNXC(PGID) = 1;
        }
    }
    if (PGNXC(PGID) == 1 && PGNYC(PGID) == 1) {
        if (PGADVS(PGID) == 1 && PGPRMP(PGID)) {
            grterm_();
            grprom_();
        }
        grpage_();
        if (!PGPFIX(PGID)) {
            pgqvp_((const int[]){0}, &xvp1, &xvp2, &yvp1, &yvp2);
            grsize_(&PGID, &xs, &ys, &dum1, &dum2,
                    &PGXPIN(PGID), &PGYPIN(PGID));
            PGXSZ(PGID) = xs / (float)PGNX(PGID);
            PGYSZ(PGID) = ys / (float)PGNY(PGID);
            pgsch_(&PGCHSZ(PGID));
            pgsvp_(&xvp1, &xvp2, &yvp1, &yvp2);
        }
        grqtyp_(str, &inter, (int)sizeof(str));
        if (inter)
            grbpic_();
    }
    PGXOFF(PGID) = PGXVP(PGID) + (float)(PGNXC(PGID) - 1) * PGXSZ(PGID);
    PGYOFF(PGID) = PGYVP(PGID) +
                   (float)(PGNY(PGID) - PGNYC(PGID)) * PGYSZ(PGID);
    pgvw_();
    PGADVS(PGID) = 1;
    grterm_();
}
