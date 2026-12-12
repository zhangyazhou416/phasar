/* pgpoly.c -- draw polygon (port of src/pgpoly.f). */
#include "pgprot.h"

#define PGPOLY_MAXOUT 1000

void pgpoly_(const int *n, const float xpts[], const float ypts[])
{
    static const int maxout = PGPOLY_MAXOUT;
    float qx[PGPOLY_MAXOUT], qy[PGPOLY_MAXOUT];
    float rx[PGPOLY_MAXOUT], ry[PGPOLY_MAXOUT];
    float xl, xh, yl, yh;
    int clip;
    int n1 = 0, n2 = 0, n3 = 0, n4 = 0;
    int i;

    if (pgnoto_("PGPOLY", 6))
        return;
    if (*n < 1)
        return;
    if (PGFAS(PGID) == 2 || *n < 3) {
        pgbbuf_();
        grmova_(&xpts[*n - 1], &ypts[*n - 1]);
        for (i = 1; i <= *n; i++)
            grlina_(&xpts[i - 1], &ypts[i - 1]);
    } else if (PGFAS(PGID) == 3) {
        pgbbuf_();
        pghtch_(n, xpts, ypts, (const float[]){0.0f});
    } else if (PGFAS(PGID) == 4) {
        pgbbuf_();
        pghtch_(n, xpts, ypts, (const float[]){0.0f});
        pghtch_(n, xpts, ypts, (const float[]){90.0f});
    } else {
        clip = 0;
        xl = PGXBLC(PGID) < PGXTRC(PGID) ? PGXBLC(PGID) : PGXTRC(PGID);
        xh = PGXBLC(PGID) > PGXTRC(PGID) ? PGXBLC(PGID) : PGXTRC(PGID);
        yl = PGYBLC(PGID) < PGYTRC(PGID) ? PGYBLC(PGID) : PGYTRC(PGID);
        yh = PGYBLC(PGID) > PGYTRC(PGID) ? PGYBLC(PGID) : PGYTRC(PGID);
        for (i = 1; i <= *n; i++) {
            if (xpts[i - 1] < xl || xpts[i - 1] > xh ||
                ypts[i - 1] < yl || ypts[i - 1] > yh) {
                clip = 1;
                break;
            }
        }
        pgbbuf_();
        if (!clip) {
            grfa_(n, xpts, ypts);
        } else {
            grpocl_(n, xpts, ypts, (const int[]){1}, &xl, &maxout,
                    &n1, qx, qy);
            if (n1 > maxout)
                goto toocomplex;
            if (n1 < 3)
                goto done;
            grpocl_(&n1, qx, qy, (const int[]){2}, &xh, &maxout,
                    &n2, rx, ry);
            if (n2 > maxout)
                goto toocomplex;
            if (n2 < 3)
                goto done;
            grpocl_(&n2, rx, ry, (const int[]){3}, &yl, &maxout,
                    &n3, qx, qy);
            if (n3 > maxout)
                goto toocomplex;
            if (n3 < 3)
                goto done;
            grpocl_(&n3, qx, qy, (const int[]){4}, &yh, &maxout,
                    &n4, rx, ry);
            if (n4 > maxout)
                goto toocomplex;
            if (n4 > 0)
                grfa_(&n4, rx, ry);
            goto done;
        toocomplex:
            grwarn_("PGPOLY: polygon is too complex", 27);
        done:;
        }
    }
    grmova_(&xpts[0], &ypts[0]);
    pgebuf_();
}
