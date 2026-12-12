/* pgupdt.c -- update display (port of src/pgupdt.f). */
#include "pgprot.h"

void pgupdt_(void)
{
    if (!pgnoto_("PGUPDT", 6))
        grterm_();
}
