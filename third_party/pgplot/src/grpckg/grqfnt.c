/* grqfnt.c -- inquire character font (port of src/grqfnt.f). */
#include "pgprot.h"

void grqfnt_(int *if_)
{
    if (GRCIDE < 1) {
        grwarn_("GRQFNT - no graphics device is active.", 38);
        *if_ = 1;
    } else {
        *if_ = GRCFNT(GRCIDE);
    }
}
