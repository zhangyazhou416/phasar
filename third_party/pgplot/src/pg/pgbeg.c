/* pgbeg.c -- begin batch mode plot session
 * (ports of src/pgbeg.f and src/pgbegin.f -- PGBEGIN is a plain
 * alias of PGBEG). */
#include "pgprot.h"

int pgbeg_(const int *unit, const char *file, const int *nxsub,
           const int *nysub, int file_len)
{
    int ier;

    pginit_();
    pgend_();
    ier = pgopen_(file, file_len);
    if (ier > 0) {
        pgsubp_(nxsub, nysub);
        return 1;
    }
    return ier;
}

int pgbegin_(const int *unit, const char *file, const int *nxsub,
             const int *nysub, int file_len)
{
    return pgbeg_(unit, file, nxsub, nysub, file_len);
}
