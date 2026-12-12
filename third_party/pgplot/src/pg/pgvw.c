/* pgvw.c -- update window to viewport mapping (port of src/pgvw.f). */
#include "pgprot.h"

void pgvw_(void)
{
    PGXSCL(PGID) = PGXLEN(PGID) / (PGXTRC(PGID) - PGXBLC(PGID) < 0
                        ? -(PGXTRC(PGID) - PGXBLC(PGID))
                        :  (PGXTRC(PGID) - PGXBLC(PGID)));
    PGYSCL(PGID) = PGYLEN(PGID) / (PGYTRC(PGID) - PGYBLC(PGID) < 0
                        ? -(PGYTRC(PGID) - PGYBLC(PGID))
                        :  (PGYTRC(PGID) - PGYBLC(PGID)));
    if (PGXBLC(PGID) > PGXTRC(PGID))
        PGXSCL(PGID) = -PGXSCL(PGID);
    if (PGYBLC(PGID) > PGYTRC(PGID))
        PGYSCL(PGID) = -PGYSCL(PGID);
    PGXORG(PGID) = PGXOFF(PGID) - PGXBLC(PGID) * PGXSCL(PGID);
    PGYORG(PGID) = PGYOFF(PGID) - PGYBLC(PGID) * PGYSCL(PGID);
    grtrn0_(&PGXORG(PGID), &PGYORG(PGID), &PGXSCL(PGID), &PGYSCL(PGID));
    grarea_(&PGID, &PGXOFF(PGID), &PGYOFF(PGID),
            &PGXLEN(PGID), &PGYLEN(PGID));
}
