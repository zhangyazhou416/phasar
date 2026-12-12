/* pgerr.c -- error bars: PGERR1, PGERRX, PGERRY, PGERRB, PGTIKL
 * (ports of the same-named src/pg*.f). */
#include "pgprot.h"

void pgtikl_(const float *t, float *xl, float *yl)
{
    *xl = *t * PGXSP(PGID) * 0.15f / PGXSCL(PGID);
    *yl = *t * PGXSP(PGID) * 0.15f / PGYSCL(PGID);
}

void pgerr1_(const int *dir, const float *x, const float *y,
             const float *e, const float *t)
{
    float xtik, ytik, xx, yy;

    if (pgnoto_("PGERR1", 6))
        return;
    if (*dir < 1 || *dir > 6)
        return;
    pgbbuf_();
    pgtikl_(t, &xtik, &ytik);
    if (*dir == 5) {
        xx = *x - *e;
        yy = *y;
    } else if (*dir == 6) {
        xx = *x;
        yy = *y - *e;
    } else {
        xx = *x;
        yy = *y;
    }
    if (*t != 0.0f) {
        if (*dir == 5) {
            grmova_(&xx, &(float){yy - ytik});
            grlina_(&xx, &(float){yy + ytik});
        } else if (*dir == 6) {
            grmova_(&(float){xx - xtik}, &yy);
            grlina_(&(float){xx + xtik}, &yy);
        }
    }
    grmova_(&xx, &yy);
    if (*dir == 1 || *dir == 5) {
        xx = *x + *e;
        yy = *y;
    } else if (*dir == 2 || *dir == 6) {
        xx = *x;
        yy = *y + *e;
    } else if (*dir == 3) {
        xx = *x - *e;
        yy = *y;
    } else if (*dir == 4) {
        xx = *x;
        yy = *y - *e;
    }
    grlina_(&xx, &yy);
    if (*t != 0.0f) {
        if (*dir % 2 == 1) {
            grmova_(&xx, &(float){yy - ytik});
            grlina_(&xx, &(float){yy + ytik});
        } else {
            grmova_(&(float){xx - xtik}, &yy);
            grlina_(&(float){xx + xtik}, &yy);
        }
    }
    pgebuf_();
}

void pgerrx_(const int *n, const float x1[], const float x2[],
             const float y[], const float *t)
{
    float xtik, ytik;
    int i;
    if (pgnoto_("PGERRX", 6))
        return;
    if (*n < 1)
        return;
    pgbbuf_();
    pgtikl_(t, &xtik, &ytik);
    for (i = 1; i <= *n; i++) {
        if (*t != 0.0f) {
            grmova_(&x1[i - 1], &(float){y[i - 1] - ytik});
            grlina_(&x1[i - 1], &(float){y[i - 1] + ytik});
        }
        grmova_(&x1[i - 1], &y[i - 1]);
        grlina_(&x2[i - 1], &y[i - 1]);
        if (*t != 0.0f) {
            grmova_(&x2[i - 1], &(float){y[i - 1] - ytik});
            grlina_(&x2[i - 1], &(float){y[i - 1] + ytik});
        }
    }
    pgebuf_();
}

void pgerry_(const int *n, const float x[], const float y1[],
             const float y2[], const float *t)
{
    float xtik, ytik;
    int i;
    if (pgnoto_("PGERRY", 6))
        return;
    if (*n < 1)
        return;
    pgbbuf_();
    pgtikl_(t, &xtik, &ytik);
    for (i = 1; i <= *n; i++) {
        if (*t != 0.0f) {
            grmova_(&(float){x[i - 1] - xtik}, &y1[i - 1]);
            grlina_(&(float){x[i - 1] + xtik}, &y1[i - 1]);
        }
        grmova_(&x[i - 1], &y1[i - 1]);
        grlina_(&x[i - 1], &y2[i - 1]);
        if (*t != 0.0f) {
            grmova_(&(float){x[i - 1] - xtik}, &y2[i - 1]);
            grlina_(&(float){x[i - 1] + xtik}, &y2[i - 1]);
        }
    }
    pgebuf_();
}

void pgerrb_(const int *dir, const int *n, const float x[],
             const float y[], const float e[], const float *t)
{
    float xtik, ytik, xx, yy;
    int i;
    if (pgnoto_("PGERRB", 6))
        return;
    if (*n < 1)
        return;
    if (*dir < 1 || *dir > 6)
        return;
    pgbbuf_();
    pgtikl_(t, &xtik, &ytik);
    for (i = 1; i <= *n; i++) {
        if (*dir == 5) {
            xx = x[i - 1] - e[i - 1];
            yy = y[i - 1];
        } else if (*dir == 6) {
            xx = x[i - 1];
            yy = y[i - 1] - e[i - 1];
        } else {
            xx = x[i - 1];
            yy = y[i - 1];
        }
        if (*t != 0.0f) {
            if (*dir == 5) {
                grmova_(&xx, &(float){yy - ytik});
                grlina_(&xx, &(float){yy + ytik});
            } else if (*dir == 6) {
                grmova_(&(float){xx - xtik}, &yy);
                grlina_(&(float){xx + xtik}, &yy);
            }
        }
        grmova_(&xx, &yy);
        if (*dir == 1 || *dir == 5) {
            xx = x[i - 1] + e[i - 1];
            yy = y[i - 1];
        } else if (*dir == 2 || *dir == 6) {
            xx = x[i - 1];
            yy = y[i - 1] + e[i - 1];
        } else if (*dir == 3) {
            xx = x[i - 1] - e[i - 1];
            yy = y[i - 1];
        } else if (*dir == 4) {
            xx = x[i - 1];
            yy = y[i - 1] - e[i - 1];
        }
        grlina_(&xx, &yy);
        if (*t != 0.0f) {
            if (*dir % 2 == 1) {
                grmova_(&xx, &(float){yy - ytik});
                grlina_(&xx, &(float){yy + ytik});
            } else {
                grmova_(&(float){xx - xtik}, &yy);
                grlina_(&(float){xx + xtik}, &yy);
            }
        }
    }
    pgebuf_();
}
