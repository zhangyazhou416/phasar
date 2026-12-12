/* grqcol.c -- inquire color-index range (port of src/grqcol.f). */
#include "pgprot.h"

void grqcol_(int *ci1, int *ci2)
{
    if (GRCIDE < 1) {
        *ci1 = 0;
        *ci2 = 0;
    } else {
        *ci1 = GRMNCI(GRCIDE);
        *ci2 = GRMXCI(GRCIDE);
    }
}
