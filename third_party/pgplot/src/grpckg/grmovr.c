/* grmovr.c -- relative pen move (port of src/grmovr.f). */
#include "pgprot.h"

void grmovr_(const float *dx, const float *dy)
{
    if (GRCIDE >= 1) {
        GRXPRE(GRCIDE) = GRXPRE(GRCIDE) + *dx * GRXSCL(GRCIDE);
        GRYPRE(GRCIDE) = GRYPRE(GRCIDE) + *dy * GRYSCL(GRCIDE);
    }
}
