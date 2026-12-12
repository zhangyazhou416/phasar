/* pginit.c -- initialize PGPLOT (port of src/pginit.f). */
#include "pgprot.h"

void pginit_(void)
{
    static int called = 0;   /* SAVE CALLED / DATA CALLED /0/ */
    int i;

    if (called == 0) {
        PGID = 0;
        for (i = 1; i <= PGMAXD; i++)
            PGDEVS(i) = 0;
        grinit_();
        called = 1;
    }
}
