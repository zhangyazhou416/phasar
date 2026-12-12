/* grmova.c -- absolute pen move (port of src/grmova.f). */
#include "pgprot.h"

void grmova_(const float *x, const float *y)
{
    if (GRCIDE >= 1) {
        GRXPRE(GRCIDE) = *x * GRXSCL(GRCIDE) + GRXORG(GRCIDE);
        GRYPRE(GRCIDE) = *y * GRYSCL(GRCIDE) + GRYORG(GRCIDE);
    }
}
