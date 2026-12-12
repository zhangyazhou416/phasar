/* grlen.c -- length of text string (port of src/grlen.f).
 * NOTE: the original uses 0.6 (not 0.75) for the super/subscript scale
 * here -- an inconsistency with grtext.f that we preserve.
 *
 * When native text is enabled the driver's own glyph advances are used
 * for the characters it can render, so centring/right-justification in
 * PGMTXT/PGPTXT stays aligned with what is actually drawn. */
#include "pgprot.h"

#include <math.h>

void grlen_(const char *string, float *d, int string_len)
{
    int xygrid[300];
    int list[256];
    int codes[256], fonts[256];
    float factor, cosa, dx, ratio, fntbas, fntfac;
    int i, ifntlv, lx, nlist;
    int native_text;

    *d = 0.0f;
    if (string_len <= 0)
        return;
    factor = GRCFAC(GRCIDE) / 2.5f;
    ratio = GRPXPI(GRCIDE) / GRPYPI(GRCIDE);
    cosa = factor;
    fntbas = 0.0f;
    fntfac = 1.0f;
    ifntlv = 0;
    native_text = gr_native_text();
    if (native_text)
        grsydc_(list, &nlist, string, &GRCFNT(GRCIDE), codes, fonts,
                string_len);
    else
        grsyds_(list, &nlist, string, &GRCFNT(GRCIDE), string_len);
    for (i = 1; i <= nlist; i++) {
        if (list[i - 1] < 0) {
            if (list[i - 1] == -1) {
                ifntlv++;
                fntbas += 16.0f * fntfac;
                fntfac = powf(0.6f, (float)(ifntlv < 0 ? -ifntlv : ifntlv));
            } else if (list[i - 1] == -2) {
                ifntlv--;
                fntfac = powf(0.6f, (float)(ifntlv < 0 ? -ifntlv : ifntlv));
                fntbas -= 16.0f * fntfac;
            }
            continue;
        }
        if (native_text && list[i - 1] >= 0 &&
            codes[i - 1] >= 32 && fonts[i - 1] >= 1 && fonts[i - 1] <= 4) {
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
                *d += rb[0];
                continue;
            }
        }
        grsyxd_(&list[i - 1], xygrid, &(int){0});
        lx = xygrid[4] - xygrid[3];
        dx = cosa * lx * ratio;
        *d += dx * fntfac;
    }
}
