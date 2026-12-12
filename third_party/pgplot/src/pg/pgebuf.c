/* pgebuf.c -- end buffering (port of src/pgebuf.f). */
#include "pgprot.h"

void pgebuf_(void)
{
    if (!pgnoto_("PGEBUF", 6)) {
        PGBLEV(PGID) = PGBLEV(PGID) - 1;
        if (PGBLEV(PGID) < 0)
            PGBLEV(PGID) = 0;
        if (PGBLEV(PGID) == 0)
            grterm_();
    }
}
