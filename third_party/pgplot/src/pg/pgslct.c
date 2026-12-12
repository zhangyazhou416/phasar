/* pgslct.c -- select a graphics device (port of src/pgslct.f). */
#include "pgprot.h"

void pgslct_(const int *id)
{
    if (*id < 1 || *id > PGMAXD) {
        grwarn_("PGSLCT: invalid argument", 23);
    } else if (PGDEVS(*id) != 1) {
        grwarn_("PGSLCT: requested device is not open", 34);
    } else {
        PGID = *id;
        grslct_(&PGID);
    }
}
