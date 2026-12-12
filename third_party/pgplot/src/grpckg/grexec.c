/* grexec.c -- device handler dispatch (port of the generated
 * drivers/grexec.f jump table; NDEV and the per-slot variant modes
 * now come from the pg_driver registry). */
#include "pgprot.h"
#include "pgplot/driver.h"

#include <stdio.h>

void grexec_(const int *idev, const int *ifunc, float *rbuf, int *nbuf,
             char *chr, int *lchr, int chr_cap)
{
    int mode = 1;

    if (*idev == 0) {
        /* Query: return the number of registered device slots. */
        rbuf[0] = (float)pg_driver_count;
        *nbuf = 1;
        return;
    }
    if (*idev < 1 || *idev > pg_driver_count) {
        char msg[32];
        int ml = snprintf(msg, sizeof(msg), "%d", *idev);
        grwarn_("Unknown device code in GREXEC:", 29);
        grwarn_(msg, ml);
        return;
    }
    /* Variant selector: 1-based position within the run of consecutive
     * slots sharing this driver function (the generated table passed an
     * explicit constant per slot; we derive it from the registry). */
    {
        const pg_driver *self = pg_driver_table[*idev - 1];
        int i, base = 0;
        for (i = *idev - 2; i >= 0; i--) {
            if (pg_driver_table[i]->fn != self->fn)
                break;
            base++;
        }
        mode = base + 1;
    }
    pg_driver_table[*idev - 1]->fn(ifunc, rbuf, nbuf, chr, lchr,
                                   chr_cap, &mode);
}
