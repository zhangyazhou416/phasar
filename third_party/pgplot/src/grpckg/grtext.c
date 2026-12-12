/* grtext.c -- draw text with the Hershey strokes
 * (port of src/grtext.f). */
#include "pgprot.h"
#include "pgstr.h"
#include "pgsys.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* True when native (outline) text is enabled for the current device:
 * the driver advertises 'T' in capability position 12, the device has
 * square pixels, and PGPLOT_NATIVE_TEXT does not disable it.  Native
 * text is the default on capable drivers (outline fonts instead of
 * Hershey strokes); PGPLOT_NATIVE_TEXT=0 or NO restores the strokes. */
int gr_native_text(void)
{
    char envbuf[16];
    int lv;

    if (GRCIDE < 1)
        return 0;
    grgenv_("NATIVE_TEXT", envbuf, &lv, 11, (int)sizeof(envbuf));
    if (lv == 1 && envbuf[0] == '0')
        return 0;
    if (lv >= 2 && (envbuf[0] == 'N' || envbuf[0] == 'n') &&
        (envbuf[1] == 'O' || envbuf[1] == 'o'))
        return 0;
    if (GRGCAP(GRCIDE)[11] != 'T')
        return 0;
    if (GRPXPI(GRCIDE) / GRPYPI(GRCIDE) != 1.0f)
        return 0;
    return 1;
}

void grtext_(const int *center, const float *orient, const int *absxy,
             const float *x0, const float *y0, const char *string,
             int string_len)
{
    int xygrid[300];
    int list[256];
    int codes[256], fonts[256];
    float angle, factor, fntbas, fntfac, cosa, sina, dx, dy, xorg, yorg;
    float xcur, ycur, ratio, rlx, rly;
    float xmin, xmax, ymin, ymax;
    float rbuf[7];
    float last_stepx = 0.0f, last_stepy = 0.0f;
    int i, ifntlv, nlist, lx, ly, k, lxlast, lylast;
    int last_native = 0, native_text;
    int slen, lstyle, vtext;
    char devtyp[14];
    int devint;
    char stemp[258];

    (void)center;

    if (string_len <= 0)
        return;
    if (GRCIDE < 1) {
        grwarn_("GRTEXT - no graphics device is active.", 38);
        return;
    }
    grqls_(&lstyle);
    {
        const int one = 1;
        grsls_(&one);
    }

    vtext = 0;
    grqtyp_(devtyp, &devint, (int)sizeof(devtyp));
    if (pgstr_eq(devtyp, (int)sizeof(devtyp), "PS", 2) ||
        pgstr_eq(devtyp, (int)sizeof(devtyp), "VPS", 3) ||
        pgstr_eq(devtyp, (int)sizeof(devtyp), "CPS", 3) ||
        pgstr_eq(devtyp, (int)sizeof(devtyp), "VCPS", 4)) {
        int lv;
        grgenv_("PS_VERBOSE_TEXT", stemp, &lv, 15, (int)sizeof(stemp));
        vtext = lv > 0;
        if (vtext) {
            int ml;
            slen = grtrim_(string, string_len);
            ml = snprintf(stemp, sizeof(stemp), "%% Start \"%.*s\"",
                          slen, string);
            (void)ml;
            /* CALL GREXEC(GRGTYP, 23, RBUF, 0, STEMP, SLEN+10) */
            {
                int nbuf = 0, lchr = slen + 10;
                grexec_(&GRGTYP, (const int[]){23}, rbuf, &nbuf, stemp,
                        &lchr, (int)sizeof(stemp));
            }
        }
    }

    /* Save viewport; open it to include the full view surface. */
    xorg = GRXPRE(GRCIDE);
    yorg = GRYPRE(GRCIDE);
    xmin = GRXMIN(GRCIDE);
    xmax = GRXMAX(GRCIDE);
    ymin = GRYMIN(GRCIDE);
    ymax = GRYMAX(GRCIDE);
    grarea_(&GRCIDE, (const float[]){0.0f}, (const float[]){0.0f},
            (const float[]){0.0f}, (const float[]){0.0f});

    angle = *orient * (float)(3.14159265359 / 180.0);
    factor = GRCFAC(GRCIDE) / 2.5f;
    ratio = GRPXPI(GRCIDE) / GRPYPI(GRCIDE);
    cosa = factor * cosf(angle);
    sina = factor * sinf(angle);

    /* Optional native (outline) text; falls back to Hershey strokes
     * when the driver does not support it or the env var is off. */
    native_text = gr_native_text();

    grtxy0_(absxy, x0, y0, &xorg, &yorg);
    fntbas = 0.0f;
    fntfac = 1.0f;
    ifntlv = 0;
    dx = 0.0f;
    dy = 0.0f;

    {
        int n = string_len < 256 ? string_len : 256;
        grsydc_(list, &nlist, string, &GRCFNT(GRCIDE), codes, fonts, n);
    }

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
                if (last_native) {
                    xorg -= last_stepx;
                    yorg -= last_stepy;
                } else {
                    xorg -= dx * fntfac;
                    yorg -= dy * fntfac;
                }
            }
            continue;
        }

        last_native = 0;
        if (native_text && list[i - 1] >= 0 &&
            codes[i - 1] >= 32 && fonts[i - 1] >= 1 && fonts[i - 1] <= 4) {
            int nbuf2 = 0, lchr2 = 0;
            char dummy[4];
            /* The native glyph origin must include the super/subscript
             * baseline shift, which the stroke path applies through
             * fntbas. */
            rbuf[0] = xorg - sina * fntbas * ratio;
            rbuf[1] = yorg + cosa * fntbas;
            rbuf[2] = *orient;
            rbuf[3] = 21.0f * factor * fntfac;
            rbuf[4] = (float)fonts[i - 1];
            rbuf[5] = (float)codes[i - 1];
            rbuf[6] = 0.0f;
            grexec_(&GRGTYP, (const int[]){31}, rbuf, &nbuf2,
                    dummy, &lchr2, (int)sizeof(dummy));
            if (nbuf2 > 0 && rbuf[0] > 0.0f) {
                last_native = 1;
                last_stepx = rbuf[0] * cosf(angle);
                last_stepy = rbuf[0] * sinf(angle);
            }
        }

        if (!last_native) {
            grsyxd_(&list[i - 1], xygrid, &(int){0});
            {
                int visble = 0;
                lx = xygrid[4] - xygrid[3];
                dx = cosa * lx * ratio;
                dy = sina * lx;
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
                        visble = 0;
                    } else {
                        rlx = (float)(lx - xygrid[3]) * fntfac;
                        rly = (float)(ly - xygrid[1]) * fntfac + fntbas;
                        if (lx != lxlast || ly != lylast) {
                            xcur = xorg + (cosa * rlx - sina * rly) * ratio;
                            ycur = yorg + (sina * rlx + cosa * rly);
                            if (visble) {
                                grlin0_(&xcur, &ycur);
                            } else {
                                GRXPRE(GRCIDE) = xcur;
                                GRYPRE(GRCIDE) = ycur;
                            }
                        }
                        visble = 1;
                        lxlast = lx;
                        lylast = ly;
                    }
                }
            }
        }
        if (last_native) {
            xorg += last_stepx;
            yorg += last_stepy;
        } else {
            xorg += dx * fntfac;
            yorg += dy * fntfac;
        }
    }

    GRXPRE(GRCIDE) = xorg;
    GRYPRE(GRCIDE) = yorg;

    if (vtext) {
        int ml = snprintf(stemp, sizeof(stemp), "%% End \"%.*s\"",
                          slen, string);
        (void)ml;
        {
            int nbuf = 0, lchr = slen + 8;
            grexec_(&GRGTYP, (const int[]){23}, rbuf, &nbuf, stemp,
                    &lchr, (int)sizeof(stemp));
        }
    }

    GRXMIN(GRCIDE) = xmin;
    GRXMAX(GRCIDE) = xmax;
    GRYMIN(GRCIDE) = ymin;
    GRYMAX(GRCIDE) = ymax;
    grsls_(&lstyle);
}
