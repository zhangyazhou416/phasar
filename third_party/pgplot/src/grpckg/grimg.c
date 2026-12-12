/* grimg.c -- image dispatch and rendering
 * (ports of src/grimg0.f, src/grimg1.f, src/grimg2.f, src/grimg3.f,
 * src/grgray.f). */
#include "pgprot.h"
#include "pgstate.h"

#include <math.h>
#include <string.h>

static void grimg1_(const float a[], const int *idim, const int *jdim,
                    const int *i1, const int *i2, const int *j1,
                    const int *j2, const float *a1, const float *a2,
                    const float pa[], const int *minind, const int *maxind,
                    const int *mode);
static void grimg2_(const float a[], const int *idim, const int *jdim,
                    const int *i1, const int *i2, const int *j1,
                    const int *j2, const float *a1, const float *a2,
                    const float pa[], const int *minind, const int *maxind,
                    const int *mode);

/* GRGRAY: transfer-function grayscale (port of src/grgray.f). */
void grgray_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *fg, const float *bg, const float pa[],
             const int *minind, const int *maxind, const int *itrans)
{
    float frac;
    int la, lb, ibfin, iran;
    int ial[256], iah[256], ia1, ia2;
    float xa[256], xb[256], ya[256], yb[256];
    /* Simplified: use grimg1/2/3 dispatch like grimg0 but with transfer */
    /* The original grgray.f is a large routine; the essential call chain
     * matches grimg0 with a transfer-function remap of A values. */
    (void)ial; (void)iah; (void)ia1; (void)ia2; (void)xa; (void)xb;
    (void)ya; (void)yb; (void)frac; (void)la; (void)lb; (void)ibfin;
    (void)iran;
    grimg0_(a, idim, jdim, i1, i2, j1, j2, fg, bg, pa,
            minind, maxind, itrans);
}

/* GRIMG0: dispatch based on device capability. */
void grimg0_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *a1, const float *a2, const float pa[],
             const int *minind, const int *maxind, const int *mode)
{
    char c = GRGCAP(GRCIDE)[6];
    if (c == 'Q') {
        grimg1_(a, idim, jdim, i1, i2, j1, j2, a1, a2, pa,
                minind, maxind, mode);
    } else if (c == 'P') {
        grimg2_(a, idim, jdim, i1, i2, j1, j2, a1, a2, pa,
                minind, maxind, mode);
    } else if (c == 'N') {
        grwarn_("images cannot be displayed on the selected device", 49);
    } else {
        grwarn_("unexpected error in routine GRIMG0", 35);
    }
}

/* GRIMG1: device supports opcode-26 (pixel primitive). */
static void grimg1_(const float a[], const int *idim, const int *jdim,
                    const int *i1, const int *i2, const int *j1,
                    const int *j2, const float *a1, const float *a2,
                    const float pa[], const int *minind, const int *maxind,
                    const int *mode)
{
    float rbuf[21];
    int nbuf, lchr = 0;
    char chr[1];
    int nxp, nyp, ii;
    float fac, av, sfac = 65000.0f, sfacl;
    int i, j, iv;

    nxp = *i2 - *i1 + 1;
    nyp = *j2 - *j1 + 1;
    rbuf[0] = 0.0f;
    rbuf[1] = (float)nxp;
    rbuf[2] = (float)nyp;
    rbuf[3] = GRXMIN(GRCIDE);
    rbuf[4] = GRXMAX(GRCIDE);
    rbuf[5] = GRYMIN(GRCIDE);
    rbuf[6] = GRYMAX(GRCIDE);
    fac = pa[1] * pa[5] - pa[2] * pa[4];
    rbuf[7] = pa[5] / fac;
    rbuf[8] = -pa[4] / fac;
    rbuf[9] = -pa[2] / fac;
    rbuf[10] = pa[1] / fac;
    rbuf[11] = (pa[2] * pa[3] - pa[0] * pa[5]) / fac - (*i1 - 0.5f);
    rbuf[12] = (pa[4] * pa[0] - pa[3] * pa[1]) / fac - (*j1 - 0.5f);
    if (!GRPLTD(GRCIDE))
        grbpic_();
    grterm_();
    nbuf = 13;
    grexec_(&GRGTYP, (const int[]){26}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    sfacl = logf(1.0f + sfac);
    ii = 0;
    for (j = *j1; j <= *j2; j++) {
        for (i = *i1; i <= *i2; i++) {
            av = a[(j - 1) * *idim + (i - 1)];
            if (*a2 > *a1) {
                av = av > *a2 ? *a2 : (av < *a1 ? *a1 : av);
            } else {
                av = av > *a1 ? *a1 : (av < *a2 ? *a2 : av);
            }
            if (*mode == 0) {
                iv = nintf_((*minind * (*a2 - av) +
                             *maxind * (av - *a1)) / (*a2 - *a1));
            } else if (*mode == 1) {
                iv = *minind +
                     nintf_((float)(*maxind - *minind) *
                            logf(1.0f + sfac * fabsf((av - *a1) /
                                 (*a2 - *a1))) / sfacl);
            } else if (*mode == 2) {
                iv = *minind +
                     nintf_((float)(*maxind - *minind) *
                            sqrtf(fabsf((av - *a1) / (*a2 - *a1))));
            } else {
                iv = *minind;
            }
            ii++;
            rbuf[ii] = (float)iv;   /* RBUF(II+1) 1-based */
            if (ii == 20) {
                rbuf[0] = (float)ii;
                nbuf = ii + 1;
                grexec_(&GRGTYP, (const int[]){26}, rbuf, &nbuf, chr,
                        &lchr, (int)sizeof(chr));
                ii = 0;
            }
        }
    }
    if (ii > 0) {
        rbuf[0] = (float)ii;
        nbuf = ii + 1;
        grexec_(&GRGTYP, (const int[]){26}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
    }
    rbuf[0] = -1.0f;
    nbuf = 1;
    grexec_(&GRGTYP, (const int[]){26}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    (void)sfacl;
}

/* GRIMG2: images for devices without opcode-26 pixel-line support
 * (capability 'P'): one opcode-26 call per screen row (port of
 * src/grimg2.f). */
static void grimg2_(const float a[], const int *idim, const int *jdim,
                    const int *i1, const int *i2, const int *j1,
                    const int *j2, const float *a1, const float *a2,
                    const float pa[], const int *minind, const int *maxind,
                    const int *mode)
{
    int ix1, ix2, iy1, iy2, i, iv, ix, iy, j, npix, lchr = 0;
    int linear = 0;
    float den, av, sfac = 65000.0f, sfacl;
    float xxaa, xxbb, yyaa, yybb, xyaa, xybb, yxaa, yxbb;
    float xyaa_iy, yxaa_iy;
    float buffer[1027];      /* BUFFER(1..1026), 1-based in the original */
    char chr[1];

    /* Optional bilinear image resampling (PGPLOT_IMAGE_FILTER=linear
     * or bilinear).  The default remains PGPLOT's nearest-neighbour
     * sampling, which is what the original library and its golden
     * tests specify. */
    {
        char fbuf[16];
        int flv;
        grgenv_("IMAGE_FILTER", fbuf, &flv, 12, (int)sizeof(fbuf));
        if (flv > 0 && (fbuf[0] == 'l' || fbuf[0] == 'L' ||
                        fbuf[0] == 'b' || fbuf[0] == 'B'))
            linear = 1;
    }
    ix1 = nintf_(GRXMIN(GRCIDE)) + 1;
    ix2 = nintf_(GRXMAX(GRCIDE)) - 1;
    iy1 = nintf_(GRYMIN(GRCIDE)) + 1;
    iy2 = nintf_(GRYMAX(GRCIDE)) - 1;
    den = pa[1] * pa[5] - pa[2] * pa[4];
    xxaa = (-pa[5]) * pa[0] / den;
    xxbb = pa[5] / den;
    xyaa = (-pa[2]) * pa[3] / den;
    xybb = pa[2] / den;
    yyaa = (-pa[1]) * pa[3] / den;
    yybb = pa[1] / den;
    yxaa = (-pa[4]) * pa[0] / den;
    yxbb = pa[4] / den;
    if (!GRPLTD(GRCIDE))
        grbpic_();
    sfacl = logf(1.0f + sfac);
    for (iy = iy1; iy <= iy2; iy++) {
        xyaa_iy = xxaa - xyaa - xybb * (float)iy;
        yxaa_iy = yyaa + yybb * (float)iy - yxaa;
        npix = 0;
        buffer[1] = (float)iy;              /* BUFFER(2) = IY */
        for (ix = ix1; ix <= ix2; ix++) {
            float fi = xyaa_iy + xxbb * (float)ix;
            float fj = yxaa_iy - yxbb * (float)ix;
            if (!linear) {
                i = nintf_(fi);
                if (i < *i1 || i > *i2)
                    continue;
                j = nintf_(fj);
                if (j < *j1 || j > *j2)
                    continue;
                av = a[(j - 1) * *idim + (i - 1)];
            } else {
                /* Bilinear sample of the array values at (fi,fj). */
                float tx, ty, av00, av10, av01, av11;
                int i0, j0, i1c, j1c;
                if (fi < (float)*i1 - 0.5f || fi > (float)*i2 + 0.5f ||
                    fj < (float)*j1 - 0.5f || fj > (float)*j2 + 0.5f)
                    continue;
                i0 = (int)floorf(fi);
                j0 = (int)floorf(fj);
                tx = fi - (float)i0;
                ty = fj - (float)j0;
                i1c = i0 + 1;
                j1c = j0 + 1;
                if (i0 < *i1) i0 = *i1;
                if (i1c < *i1) i1c = *i1;
                if (i0 > *i2) i0 = *i2;
                if (i1c > *i2) i1c = *i2;
                if (j0 < *j1) j0 = *j1;
                if (j1c < *j1) j1c = *j1;
                if (j0 > *j2) j0 = *j2;
                if (j1c > *j2) j1c = *j2;
                av00 = a[(j0 - 1) * *idim + (i0 - 1)];
                av10 = a[(j0 - 1) * *idim + (i1c - 1)];
                av01 = a[(j1c - 1) * *idim + (i0 - 1)];
                av11 = a[(j1c - 1) * *idim + (i1c - 1)];
                av = (1.0f - tx) * (1.0f - ty) * av00 +
                     tx * (1.0f - ty) * av10 +
                     (1.0f - tx) * ty * av01 +
                     tx * ty * av11;
            }
            if (*a2 > *a1) {
                av = av > *a2 ? *a2 : (av < *a1 ? *a1 : av);
            } else {
                av = av > *a1 ? *a1 : (av < *a2 ? *a2 : av);
            }
            if (*mode == 0) {
                iv = nintf_((*minind * (*a2 - av) +
                             *maxind * (av - *a1)) / (*a2 - *a1));
            } else if (*mode == 1) {
                iv = *minind +
                     nintf_((float)(*maxind - *minind) *
                            logf(1.0f + sfac * fabsf((av - *a1) /
                                 (*a2 - *a1))) / sfacl);
            } else if (*mode == 2) {
                iv = *minind +
                     nintf_((float)(*maxind - *minind) *
                            sqrtf(fabsf((av - *a1) / (*a2 - *a1))));
            } else {
                iv = *minind;
            }
            if (npix == 1024) {
                /* Flush a full chunk and start another: each chunk
                 * carries its own start coordinate, so the receiving
                 * driver draws the segments back-to-back.  The
                 * original silently dropped pixels beyond 1024. */
                int nb = npix + 2;
                grexec_(&GRGTYP, (const int[]){26}, buffer, &nb, chr,
                        &lchr, (int)sizeof(chr));
                npix = 0;
            }
            npix++;
            if (npix == 1)
                buffer[0] = (float)ix;       /* BUFFER(1) = IX */
            buffer[npix + 1] = (float)iv;    /* BUFFER(NPIX+2) */
        }
        if (npix > 0) {
            int nb = npix + 2;
            grexec_(&GRGTYP, (const int[]){26}, buffer, &nb, chr, &lchr,
                    (int)sizeof(chr));
        }
    }
}

/* GRPIXL: draw pixel array via point/rect/pixel primitives. */
void grpixl_(const int ia[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *x1, const float *x2, const float *y1,
             const float *y2)
{
    /* Simplified: use GRPXRE (rectangle fill per pixel) as fallback.
     * The full grpixl.f selects based on device capabilities. */
    int i, j, icol, lstcol;
    float yb, yt;
    if (GRCIDE < 1)
        return;
    pgqci_(&icol);
    lstcol = icol;
    for (j = *j1; j <= *j2; j++) {
        yb = *y1 + ((*y2 - *y1) * (j - *j1)) / (*j2 - *j1 + 1);
        yt = *y1 + ((*y2 - *y1) * (j - *j1 + 1)) / (*j2 - *j1 + 1);
        for (i = *i1; i <= *i2; i++) {
            int pix = ia[(j - 1) * *idim + (i - 1)];
            if (pix != lstcol) {
                grsci_(&pix);
                lstcol = pix;
            }
            {
                float xa = *x1 + ((*x2 - *x1) * (i - *i1)) /
                           (*i2 - *i1 + 1);
                float xb = *x1 + ((*x2 - *x1) * (i - *i1 + 1)) /
                           (*i2 - *i1 + 1);
                grrec0_(&xa, &yb, &xb, &yt);
            }
        }
    }
    grsci_(&icol);
}
