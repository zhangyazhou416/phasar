/* grvect.c -- vector draw selector (port of src/grvect.f). */
#include "pgprot.h"

void grvect_(const int *ident, const int *mode, const int *absxy,
             const int *points, const float x[], const float y[])
{
    grslct_(ident);
    if (*mode <= 0 || *mode > 3) {
        grwarn_("GRVECT - invalid MODE parameter.", 30);
    } else if (*points > 0) {
        grvct0_(mode, absxy, points, x, y);
    }
}
