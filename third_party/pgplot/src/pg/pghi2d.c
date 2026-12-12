/* pghi2d.c -- 2D histogram/skyline plot (port of src/pghi2d.f). */
#include "pgprot.h"

#include <math.h>

extern float pghis1_(const float x[], const int *nelmx, const int *center,
                     const int *ixv);

void pghi2d_(const float data[], const int *nxv, const int *nyv,
             const int *ix1, const int *ix2, const int *iy1,
             const int *iy2, const float x[], const int *ioff,
             const float *bias, const int *center, const float ylims[])
{
    int inc, ix, nelmx, ixpt, noff;
    int first, pendow, hplot, vplot;
    float cbias, ynwas, xnwas, yn, xn, vto, vfrom, ylimws, ylim;
    float ylims_ws[1]; /* not used; YLIMS is in/out */
    (void)nyv; (void)ylims_ws;

    if (*ix1 > *ix2)
        return;
    if (pgnoto_("PGHI2D", 6))
        return;
    pgbbuf_();
    if (*iy1 > *iy2)
        inc = -1;
    else
        inc = 1;
    nelmx = *ix2 - *ix1 + 1;
    {
        int ixr;
        for (ixr = 1; ixr <= nelmx; ixr++)
            ((float *)ylims)[ixr - 1] = PGYBLC(PGID);
    }
    noff = 0;
    cbias = 0.0f;
    {
        int iy;
        for (iy = *iy1; iy <= *iy2; iy += inc) {
            ynwas = cbias;
            ylimws = ynwas;
            xnwas = pghis1_(x, &nelmx, center, &(const int){1 + noff});
            pendow = 0;
            first = 1;
            ixpt = 1;
            for (ix = *ix1; ix <= *ix2; ix++) {
                yn = data[(iy - 1) * *nxv + (ix - 1)] + cbias;
                xn = pghis1_(x, &nelmx, center,
                             &(const int){ixpt + noff + 1});
                ylim = ((float *)ylims)[ixpt - 1];
                if (yn > ylim) {
                    ((float *)ylims)[ixpt - 1] = yn;
                    hplot = 1;
                    vplot = 1;
                    vto = yn;
                    vfrom = ylim;
                    if (ynwas > ylimws)
                        vfrom = ynwas;
                } else {
                    hplot = 0;
                    if (ynwas > ylimws) {
                        vplot = 1;
                        vfrom = ynwas;
                        vto = ylim;
                    } else {
                        vplot = 0;
                    }
                }
                if (vplot) {
                    if (!pendow) {
                        if (first) {
                            float mx = ynwas;
                            (void)mx;
                            grmova_(&xnwas, &(float){vto > cbias ? vto
                                                            : cbias});
                            first = 0;
                        } else {
                            grmova_(&xnwas, &vfrom);
                        }
                    }
                    grlina_(&xnwas, &vto);
                    if (hplot)
                        grlina_(&xn, &yn);
                }
                pendow = hplot;
                ylimws = ylim;
                ynwas = yn;
                xnwas = xn;
                ixpt++;
            }
            if (pendow) {
                float my = ylim > cbias ? ylim : cbias;
                grlina_(&xn, &my);
            }
            if (*ioff > 0) {
                int ixr;
                for (ixr = 1; ixr <= nelmx - *ioff; ixr++)
                    ((float *)ylims)[ixr - 1] = ((float *)ylims)[ixr - 1 + *ioff];
                for (ixr = nelmx - *ioff + 1; ixr <= nelmx; ixr++)
                    ((float *)ylims)[ixr - 1] = PGYBLC(PGID);
            } else if (*ioff < 0) {
                int ixr;
                for (ixr = nelmx; ixr >= 1 - *ioff; ixr--)
                    ((float *)ylims)[ixr - 1] = ((float *)ylims)[ixr - 1 + *ioff];
                for (ixr = 1; ixr <= -*ioff; ixr++)
                    ((float *)ylims)[ixr - 1] = PGYBLC(PGID);
            }
            cbias += *bias;
            noff += *ioff;
        }
    }
    pgebuf_();
}
