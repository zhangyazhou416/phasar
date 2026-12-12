/* pgnoto.c -- guard: no graphics device selected
 * (port of src/pgnoto.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>
#include <string.h>

int pgnoto_(const char *rtn, int rtn_len)
{
    char text[80 + 1];
    int l;

    pginit_();
    if (PGID < 1 || PGID > PGMAXD) {
        l = snprintf(text, sizeof(text), "%.*s: no graphics device "
                     "has been selected", rtn_len, rtn);
        grwarn_(text, l);
        return 1;
    }
    if (PGDEVS(PGID) != 1) {
        l = snprintf(text, sizeof(text), "%.*s: selected graphics "
                     "device is not open", rtn_len, rtn);
        grwarn_(text, l);
        return 1;
    }
    return 0;
}
