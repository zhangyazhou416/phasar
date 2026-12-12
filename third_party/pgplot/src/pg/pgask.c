/* pgask.c -- control prompting (port of src/pgask.f). */
#include "pgprot.h"

void pgask_(const int *flag)
{
    char type[16];
    if (pgnoto_("PGASK", 5))
        return;
    if (*flag) {
        grqtyp_(type, &PGPRMP(PGID), (int)sizeof(type));
    } else {
        PGPRMP(PGID) = 0;
    }
}
