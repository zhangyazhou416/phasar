/* grinit.c -- GRPCKG initialization (port of src/grinit.f). */
#include "pgprot.h"
#include "pgfont.h"

#include <string.h>

void grinit_(void)
{
    static int init = 1;   /* SAVE INIT / DATA INIT /.TRUE./ */

    if (init) {
        int i;
        for (i = 1; i <= GRIMAX; i++)
            GRSTAT(i) = 0;
        grsy00_();
        init = 0;
    }
}
