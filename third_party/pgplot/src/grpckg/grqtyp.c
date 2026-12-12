/* grqtyp.c -- inquire device type (port of src/grqtyp.f). */
#include "pgprot.h"
#include "pgstr.h"

void grqtyp_(char *type, int *inter, int type_len)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[32];
    int i;

    if (GRCIDE < 1) {
        grwarn_("GRQTYP - no graphics device is active.", 36);
        pgstr_assign(type, type_len, "NULL", 4);
        *inter = 0;
    } else {
        grexec_(&GRGTYP, (const int[]){1}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        /* LCHR = INDEX(CHR,' ') -- 1-based; 0 if none found. */
        i = 0;
        while (i < lchr && chr[i] != ' ')
            i++;
        lchr = i;             /* Fortran INDEX -> 1-based; see below */
        /* TYPE = CHR(:LCHR): if no blank found INDEX returns 0 and
         * Fortran CHR(:0) is an empty string; reproduce by using the
         * full string when INDEX==0. */
        if (lchr == 0)
            lchr = lchr;      /* keep 0 -> empty assignment below */
        pgstr_assign(type, type_len, chr, lchr == 0 ? 0 : lchr);
        *inter = (GRGCAP(GRCIDE)[0] == 'I');
    }
}
