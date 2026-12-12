/* pgend.c -- end all plots (port of src/pgend.f). */
#include "pgprot.h"

void pgend_(void)
{
    int i;
    for (i = 1; i <= PGMAXD; i++) {
        if (PGDEVS(i) == 1) {
            pgslct_(&i);
            pgclos_();
        }
    }
}
