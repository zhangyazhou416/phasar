/* pgbbuf.c -- begin buffering output (port of src/pgbbuf.f). */
#include "pgprot.h"

void pgbbuf_(void)
{
    if (!pgnoto_("PGBBUF", 6))
        PGBLEV(PGID) = PGBLEV(PGID) + 1;
}
