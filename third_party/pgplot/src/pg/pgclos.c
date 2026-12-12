/* pgclos.c -- close the selected graphics device
 * (port of src/pgclos.f). */
#include "pgprot.h"
#include "pgstr.h"

void pgclos_(void)
{
    char defstr[16];

    if (!pgnoto_("PGCLOS", 6)) {
        char type[16];
        int inter;
        grterm_();
        if (PGPRMP(PGID)) {
            grqcap_(defstr, (int)sizeof(defstr));
            if (defstr[7] == 'V')   /* DEFSTR(8:8) */
                grprom_();
        }
        grclos_();
        PGDEVS(PGID) = 0;
        PGID = 0;
        (void)type;
        (void)inter;
    }
}
