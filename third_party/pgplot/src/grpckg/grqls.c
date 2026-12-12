/* grqls.c -- inquire line style (port of src/grqls.f). */
#include "pgprot.h"

void grqls_(int *istyle)
{
    if (GRCIDE < 1) {
        grwarn_("GRQLS - no graphics device is active.", 37);
        *istyle = 1;
    } else {
        *istyle = GRSTYL(GRCIDE);
    }
}
