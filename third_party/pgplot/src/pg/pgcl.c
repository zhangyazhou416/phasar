/* pgcl.c -- contour label callback (port of src/pgcl.f). */
#include "pgprot.h"
#include "pgstate.h"

#include <math.h>
#include <string.h>

void pgcl_(const int *k, const float *x, const float *y, const float *z)
{
    static int i = 0;
    float xx = pg_pg.trans[0] + pg_pg.trans[1] * *x +
               pg_pg.trans[2] * *y;
    float yy = pg_pg.trans[3] + pg_pg.trans[4] * *x +
               pg_pg.trans[5] * *y;
    float xp, yp, xc, yc, xv1, xv2, yv1, yv2, xl, xr, yb, yt;
    float angle = 0.0f, xo, yo, dindx, dindy;
    float xbox[4], ybox[4];
    float xn, yn;
    int tb;

    (void)z;
    if (*k == 0) {
        i = 0;
    } else {
        i = (i + 1) % pg_pg.pgcint;
        if (i == pg_pg.pgcmin) {
            pgqpos_(&xp, &yp);
            xc = (xx + xp) * 0.5f;
            yc = (yy + yp) * 0.5f;
            pgqvp_((const int[]){1}, &xv1, &xv2, &yv1, &yv2);
            pgqwin_(&xl, &xr, &yb, &yt);
            if (xr != xl && yt != yb) {
                dindx = (xv2 - xv1) / (xr - xl);
                dindy = (yv2 - yv1) / (yt - yb);
                if (yy - yp != 0.0f || xx - xp != 0.0f)
                    angle = 57.3f * atan2f((yy - yp) * dindy,
                                           (xx - xp) * dindx);
            }
            xn = (xc - xl) / (xr - xl);
            yn = (yc - yb) / (yt - yb);
            if (xn >= 0.0f && xn <= 1.0f && yn >= 0.0f && yn <= 1.0f) {
                pgqtbg_(&tb);
                pgstbg_((const int[]){0});
                {
                    int ll = grtrim_(pg_pg.pgclab, sizeof(pg_pg.pgclab));
                    pgqtxt_(&xc, &yc, &angle, (const float[]){0.5f},
                            pg_pg.pgclab, xbox, ybox, ll);
                }
                xo = 0.5f * (xbox[0] + xbox[2]);
                yo = 0.5f * (ybox[0] + ybox[2]);
                {
                    int ll = grtrim_(pg_pg.pgclab, sizeof(pg_pg.pgclab));
                    float nx = 2.0f * xc - xo;
                    float ny = 2.0f * yc - yo;
                    pgptxt_(&nx, &ny, &angle, (const float[]){0.5f},
                            pg_pg.pgclab, ll);
                }
                pgstbg_(&tb);
            }
        }
    }
    pgmove_(&xx, &yy);
}
