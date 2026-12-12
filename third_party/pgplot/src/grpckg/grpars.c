/* grpars.c -- parse device specification string (port of src/grpars.f). */
#include "pgprot.h"
#include "pgstr.h"
#include "pgsys.h"

#include <string.h>

int grpars_(const char *spec, char *dev, int *type, int *append,
            int spec_len, int dev_len)
{
    /* CHARACTER*32 CTYPE, UPPER */
    char ctype[32], upper[32];
    /* CHARACTER*256 DESCR */
    char descr[256];
    int l, lc, ls;
    int result = 1;
    const int appstr_len = 6;

    /* Default results. */
    pgstr_assign(dev, dev_len, " ", 1);
    *type = 0;
    *append = 0;
    pgstr_assign(ctype, (int)sizeof(ctype), " ", 1);

    /* Null string is acceptable. */
    if (spec_len < 1)
        return result;
    if (pgstr_eq(spec, spec_len, " ", 1))
        return result;

    /* Logical-name translation: GRLGTR is a VMS stub (no-op). */

    /* DESCR = SPEC (truncate/pad to 256). */
    pgstr_assign(descr, (int)sizeof(descr), spec, spec_len);

    /* Discard trailing blanks. */
    l = grtrim_(descr, (int)sizeof(descr));

    /* Find last slash in string (position LS or 0). */
    ls = l;
    while (descr[ls - 1] != '/') {
        ls--;
        if (ls <= 0)
            break;
    }

    /* Check for /APPEND qualifier; if present, look again for type. */
    if (ls > 0) {
        pgstr_assign(ctype, (int)sizeof(ctype), descr + ls, l - ls);
        grtoup_(upper, ctype, (int)sizeof(upper), (int)sizeof(ctype));
        pgstr_assign(ctype, (int)sizeof(ctype), upper, (int)sizeof(upper));
        if (pgstr_eq(ctype, (int)sizeof(ctype), "APPEND", appstr_len)) {
            *append = 1;
            l = ls - 1;
            ls = l;
            while (ls > 0 && descr[ls - 1] != '/')
                ls--;
        } else {
            *append = 0;
        }
    }

    /* If LS=0 there is no type field: use PGPLOT_TYPE. */
    if (ls == 0) {
        grgenv_("TYPE", ctype, &lc, 4, (int)sizeof(ctype));
    } else {
        pgstr_assign(ctype, (int)sizeof(ctype), descr + ls, l - ls);
        lc = l - ls;
        l = ls - 1;
    }

    /* Check for allowed type. */
    if (lc > 0) {
        grtoup_(upper, ctype, (int)sizeof(upper), (int)sizeof(ctype));
        pgstr_assign(ctype, (int)sizeof(ctype), upper, (int)sizeof(upper));
        *type = grdtyp_(ctype, (int)sizeof(ctype));
        if (*type == 0)
            grwarn_("Unrecognized device type", 24);
        if (*type == -1)
            grwarn_("Device type is ambiguous", 24);
    } else {
        *type = 0;
        grwarn_("Device type omitted", 19);
    }
    if (*type == 0)
        result += 2;

    /* Remove quotes from device if necessary. */
    if (l >= 1) {
        if (descr[0] == '"' && descr[l - 1] == '"') {
            pgstr_assign(dev, dev_len, descr + 1, l - 2);
        } else {
            pgstr_assign(dev, dev_len, descr, l);
        }
    }
    return result;
}
