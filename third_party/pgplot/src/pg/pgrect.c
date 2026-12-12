/* pgrect.c -- draw rectangle (port of src/pgrect.f). */
#include "pgprot.h"

void pgrect_(const float *x1, const float *x2,
             const float *y1, const float *y2)
{
    float xp[4], yp[4];

    pgbbuf_();
    if (PGFAS(PGID) == 2) {
        grmova_(x1, y1);
        grlina_(x1, y2);
        grlina_(x2, y2);
        grlina_(x2, y1);
        grlina_(x1, y1);
    } else if (PGFAS(PGID) == 3 || PGFAS(PGID) == 4) {
        const int four = 4;
        xp[0] = *x1; xp[1] = *x1; xp[2] = *x2; xp[3] = *x2;
        yp[0] = *y1; yp[1] = *y2; yp[2] = *y2; yp[3] = *y1;
        pghtch_(&four, xp, yp, (const float[]){0.0f});
        if (PGFAS(PGID) == 4)
            pghtch_(&four, xp, yp, (const float[]){90.0f});
    } else {
        grrect_(x1, y1, x2, y2);
        grmova_(x1, y1);
    }
    pgebuf_();
}
