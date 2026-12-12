/* grqci.c -- inquire color index (port of src/grqci.f). */
#include "pgprot.h"

void grqci_(int *c)
{
    if (GRCIDE < 1) {
        grwarn_("GRQCI - no graphics device is active.", 37);
        *c = 1;
    } else {
        *c = GRCCOL(GRCIDE);
    }
}
