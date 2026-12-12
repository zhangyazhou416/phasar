/* grqlw.c -- inquire line width (port of src/grqlw.f). */
#include "pgprot.h"

void grqlw_(int *iwidth)
{
    if (GRCIDE < 1) {
        grwarn_("GRQLW - no graphics device is active.", 37);
        *iwidth = 1;
    } else {
        *iwidth = GRWIDT(GRCIDE) < 0 ? -GRWIDT(GRCIDE) : GRWIDT(GRCIDE);
    }
}
