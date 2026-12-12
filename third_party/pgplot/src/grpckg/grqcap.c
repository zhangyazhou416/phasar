/* grqcap.c -- inquire device capabilities (port of src/grqcap.f). */
#include "pgprot.h"
#include "pgstr.h"

void grqcap_(char *string, int string_len)
{
    if (GRCIDE < 1) {
        grwarn_("GRQCAP - no graphics device is active.", 37);
        pgstr_assign(string, string_len, "NNNNNNNNNNNN", 12);
    } else {
        pgstr_assign(string, string_len, GRGCAP(GRCIDE), 12);
    }
}
