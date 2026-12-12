/* grprom.c -- prompt user for next page (port of src/grprom.f). */
#include "pgprot.h"

void grprom_(void)
{
    char junk[16];
    int l;
    grgcom_(junk, "Type <RETURN> for next page: ", &l,
            (int)sizeof(junk), 28);
}
