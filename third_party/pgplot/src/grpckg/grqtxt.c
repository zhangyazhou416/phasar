/* grqtxt.c -- find bounding box of text (port of src/grqtxt.f).
 * When native text is enabled, driver metrics are used for the glyphs
 * the driver can render, so text backgrounds and PGQTXT boxes match
 * what is actually drawn. */
#include "pgprot.h"

#include <math.h>

void grqtxt_(const float *orient, const float *x0, const float *y0,
             const char *string, float xbox[], float ybox[],
             int string_len)
{
    int xygrid[300];
    int list[256];
    int codes[256], fonts[256];
    float angle, factor, fntbas, fntfac, cosa, sina, dx, dy, xorg, yorg;
    float ratio, rlx, rly;
    float xg, yg, xgmin, xgmax, ygmin, ygmax;
    (void)dy;
    (void)yg;
    (void)dy;
    (void)yg;
    float last_adv = 0.0f;
    int i, ifntlv, nlist, lx, ly, k, lxlast, lylast;
    int unused, plot;
    int native_text, last_native = 0;
    const float big = 1e30f;

    for (i = 1; i <= 4; i++) {
        xbox[i - 1] = *x0;
        ybox[i - 1] = *y0;
    }
    if (string_len <= 0)
        return;
    if (GRCIDE < 1) {
        grwarn_("GRQTXT - no graphics device is active.", 38);
        return;
    }
    angle = *orient * (float)(3.14159265359 / 180.0);
    factor = GRCFAC(GRCIDE) / 2.5f;
    ratio = GRPXPI(GRCIDE) / GRPYPI(GRCIDE);
    cosa = factor * cosf(angle);
    sina = factor * sinf(angle);
    xorg = *x0;
    yorg = *y0;
    native_text = gr_native_text();
    {
        int n = string_len < 256 ? string_len : 256;
        if (native_text)
            grsydc_(list, &nlist, string, &GRCFNT(GRCIDE), codes, fonts, n);
        else
            grsyds_(list, &nlist, string, &GRCFNT(GRCIDE), n);
    }
    fntbas = 0.0f;
    fntfac = 1.0f;
    ifntlv = 0;
    dx = 0.0f;
    dy = 0.0f;
    xg = 0.0f;
    yg = 0.0f;
    xgmin = big;
    xgmax = -big;
    ygmin = big;
    ygmax = -big;
    plot = 0;
    for (i = 1; i <= nlist; i++) {
        if (list[i - 1] < 0) {
            if (list[i - 1] == -1) {
                ifntlv++;
                fntbas += 16.0f * fntfac;
                fntfac = powf(0.75f, (float)(ifntlv < 0 ? -ifntlv : ifntlv));
            } else if (list[i - 1] == -2) {
                ifntlv--;
                fntfac = powf(0.75f, (float)(ifntlv < 0 ? -ifntlv : ifntlv));
                fntbas -= 16.0f * fntfac;
            } else if (list[i - 1] == -3) {
                if (last_native)
                    xg -= last_adv;
                else
                    xg -= dx * fntfac;
            }
            continue;
        }

        last_native = 0;
        if (native_text && list[i - 1] > 0 &&
            codes[i - 1] >= 32 && codes[i - 1] <= 126 &&
            fonts[i - 1] >= 1 && fonts[i - 1] <= 4) {
            float rb[7];
            int nb = 0, lc = 0;
            char dummy[4];
            rb[0] = 0.0f;
            rb[1] = 0.0f;
            rb[2] = 0.0f;
            rb[3] = 21.0f * factor * fntfac;
            rb[4] = (float)fonts[i - 1];
            rb[5] = (float)codes[i - 1];
            rb[6] = 1.0f;          /* measure only */
            grexec_(&GRGTYP, (const int[]){31}, rb, &nb, dummy, &lc,
                    (int)sizeof(dummy));
            if (nb > 0 && rb[0] > 0.0f) {
                float asc = rb[1];
                float desc = rb[2];
                last_native = 1;
                last_adv = rb[0] / factor;
                if (xg < xgmin)
                    xgmin = xg;
                if (xg + last_adv > xgmax)
                    xgmax = xg + last_adv;
                if (fntbas + desc / factor < ygmin)
                    ygmin = fntbas + desc / factor;
                if (fntbas + asc / factor > ygmax)
                    ygmax = fntbas + asc / factor;
                xg += last_adv;
                plot = 1;
            }
        }

        if (!last_native) {
            grsyxd_(&list[i - 1], xygrid, &unused);
            {
                dx = (float)(xygrid[4] - xygrid[3]);
                k = 4;
                lxlast = -64;
                lylast = -64;
                for (;;) {
                    k += 2;
                    lx = xygrid[k - 1];
                    ly = xygrid[k];
                    if (ly == -64)
                        break;
                    if (lx == -64) {
                        /* pen up */
                    } else {
                        rlx = (float)(lx - xygrid[3]) * fntfac;
                        rly = (float)(ly - xygrid[1]) * fntfac + fntbas;
                        if (lx != lxlast || ly != lylast) {
                            if (xg + rlx < xgmin) xgmin = xg + rlx;
                            if (xg + rlx > xgmax) xgmax = xg + rlx;
                            if (rly < ygmin) ygmin = rly;
                            if (rly > ygmax) ygmax = rly;
                            plot = 1;
                        }
                        lxlast = lx;
                        lylast = ly;
                    }
                }
            }
            xg += dx * fntfac;
        }
    }
    if (!plot)
        return;
    xgmin -= 5.0f;
    xgmax += 5.0f;
    ygmin -= 4.0f;
    ygmax += 4.0f;
    xbox[0] = xorg + (cosa * xgmin - sina * ygmin) * ratio;
    ybox[0] = yorg + (sina * xgmin + cosa * ygmin);
    xbox[1] = xorg + (cosa * xgmin - sina * ygmax) * ratio;
    ybox[1] = yorg + (sina * xgmin + cosa * ygmax);
    xbox[2] = xorg + (cosa * xgmax - sina * ygmax) * ratio;
    ybox[2] = yorg + (sina * xgmax + cosa * ygmax);
    xbox[3] = xorg + (cosa * xgmax - sina * ygmin) * ratio;
    ybox[3] = yorg + (sina * xgmax + cosa * ygmin);
}
