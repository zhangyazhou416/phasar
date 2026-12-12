/* pgimage.c -- PGGRAY, PGIMAG, PGCTAB, PGWEDG
 * (ports of the same-named src/pg*.f). */
#include "pgprot.h"
#include "pgstate.h"

#include <math.h>
#include <string.h>

/* ---- PGGRAY ---- */
void pggray_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *fg, const float *bg, const float tr[])
{
    float pa[6];
    if (pgnoto_("PGGRAY", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 > *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 > *j2) {
        grwarn_("PGGRAY: invalid range I1:I2, J1:J2", 30);
    } else if (*fg == *bg) {
        grwarn_("PGGRAY: foreground level = background level", 44);
    } else {
        pgbbuf_();
        pgsave_();
        pgsci_((const int[]){1});
        pa[0] = tr[0] * PGXSCL(PGID) + PGXORG(PGID);
        pa[1] = tr[1] * PGXSCL(PGID);
        pa[2] = tr[2] * PGXSCL(PGID);
        pa[3] = tr[3] * PGYSCL(PGID) + PGYORG(PGID);
        pa[4] = tr[4] * PGYSCL(PGID);
        pa[5] = tr[5] * PGYSCL(PGID);
        grgray_(a, idim, jdim, i1, i2, j1, j2, fg, bg, pa,
                &PGMNCI(PGID), &PGMXCI(PGID), &PGITF(PGID));
        pgebuf_();
        pgunsa_();
    }
}

/* ---- PGIMAG ---- */
void pgimag_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float *a1, const float *a2, const float tr[])
{
    float pa[6];
    if (pgnoto_("PGIMAG", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 > *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 > *j2) {
        grwarn_("PGIMAG: invalid range I1:I2, J1:J2", 30);
    } else if (*a1 == *a2) {
        grwarn_("PGIMAG: foreground level = background level", 44);
    } else if (PGMNCI(PGID) > PGMXCI(PGID)) {
        grwarn_("PGIMAG: not enough colors available", 36);
    } else {
        pgbbuf_();
        pa[0] = tr[0] * PGXSCL(PGID) + PGXORG(PGID);
        pa[1] = tr[1] * PGXSCL(PGID);
        pa[2] = tr[2] * PGXSCL(PGID);
        pa[3] = tr[3] * PGYSCL(PGID) + PGYORG(PGID);
        pa[4] = tr[4] * PGYSCL(PGID);
        pa[5] = tr[5] * PGYSCL(PGID);
        grimg0_(a, idim, jdim, i1, i2, j1, j2, a1, a2, pa,
                &PGMNCI(PGID), &PGMXCI(PGID), &PGITF(PGID));
        pgebuf_();
    }
}

/* ---- PGCTAB ---- */
void pgctab_(const float l[], const float r[], const float g[],
             const float b[], const int *nc, const float *contra,
             const float *bright)
{
    const float minctr = 1.0f / 256.0f;
    int minind, maxind, ntotal, nspan;
    int below, above, ci;
    int forwrd;
    float ca, cb, cifrac, span, level;
    float ldiff, lfrac, red, green, blue;
    float contra_ = *contra;

    if (*nc == 0)
        return;
    pgqcir_(&minind, &maxind);
    ntotal = maxind - minind + 1;
    if (ntotal < 1 || minind < 0)
        return;
    if (fabsf(contra_) < minctr)
        contra_ = contra_ >= 0.0f ? minctr : -minctr;
    span = 1.0f / fabsf(contra_);
    if (contra_ >= 0.0f) {
        ca = 1.0f - *bright * (1.0f + span);
        cb = ca + span;
    } else {
        ca = *bright * (1.0f + span);
        cb = ca - span;
    }
    nspan = (int)(span * (float)ntotal);
    forwrd = ca <= cb;
    below = *nc;
    above = 1;
    pgbbuf_();
    for (ci = minind; ci <= maxind; ci++) {
        cifrac = (float)(ci - minind) / (float)(maxind - minind);
        if (nspan > 0) {
            level = (cifrac - ca) / (cb - ca);
        } else {
            level = cifrac <= ca ? 0.0f : 1.0f;
        }
        if (forwrd) {
            while (above <= *nc && l[above - 1] < level)
                above++;
            below = above - 1;
        } else {
            while (below >= 1 && l[below - 1] > level)
                below--;
            above = below + 1;
        }
        if (below < 1) {
            level = 0.0f;
            below = 1;
            above = 1;
        } else if (above > *nc) {
            level = 1.0f;
            below = *nc;
            above = *nc;
        }
        ldiff = l[above - 1] - l[below - 1];
        if (ldiff > minctr)
            lfrac = (level - l[below - 1]) / ldiff;
        else
            lfrac = 0.0f;
        red = r[below - 1] + (r[above - 1] - r[below - 1]) * lfrac;
        green = g[below - 1] + (g[above - 1] - g[below - 1]) * lfrac;
        blue = b[below - 1] + (b[above - 1] - b[below - 1]) * lfrac;
        if (red < 0.0f) red = 0.0f;
        if (red > 1.0f) red = 1.0f;
        if (green < 0.0f) green = 0.0f;
        if (green > 1.0f) green = 1.0f;
        if (blue < 0.0f) blue = 0.0f;
        if (blue > 1.0f) blue = 1.0f;
        pgscr_(&ci, &red, &green, &blue);
    }
    pgebuf_();
}

/* ---- PGWEDG ---- */
void pgwedg_(const char *side, const float *disp, const float *width,
             const float *fg, const float *bg, const char *label,
             int side_len, int label_len)
{
    const int bot = 1, top = 2, lft = 3, rgt = 4;
    const int wdgpix = 100;
    const float txtfrc = 0.6f;
    const float txtsep = 2.2f;
    static const float tr[6] = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
    float wdgarr[100];
    float wxa, wxb, wya, wyb, xa, xb, ya, yb;
    float vxa, vxb, vya, vyb;
    float oldch, newch, ndcsiz;
    int horiz, image;
    int nside, i;
    float wedwid, wdginc, vwidth, vdisp, xch, ych, labwid, fg1, bg1;
    int tl;

    if (pgnoto_("PGWEDG", 6))
        return;

    if (side[0] == 'B' || side[0] == 'b') {
        nside = bot; horiz = 1;
    } else if (side[0] == 'T' || side[0] == 't') {
        nside = top; horiz = 1;
    } else if (side[0] == 'L' || side[0] == 'l') {
        nside = lft; horiz = 0;
    } else if (side[0] == 'R' || side[0] == 'r') {
        nside = rgt; horiz = 0;
    } else {
        grwarn_("Invalid \"SIDE\" argument in PGWEDG.", 33);
        return;
    }
    if (side_len < 2) {
        image = 0;
    } else if (side[1] == 'I' || side[1] == 'i') {
        image = 1;
    } else if (side[1] == 'G' || side[1] == 'g') {
        image = 0;
    } else {
        grwarn_("Invalid \"SIDE\" argument in PGWEDG.", 33);
        return;
    }

    pgbbuf_();
    pgqwin_(&wxa, &wxb, &wya, &wyb);
    pgqvp_((const int[]){0}, &xa, &xb, &ya, &yb);
    pgqch_(&oldch);
    pgsch_((const float[]){1.0f});
    pgqcs_((const int[]){0}, &xch, &ych);
    ndcsiz = horiz ? ych : xch;
    vwidth = *width * ndcsiz * oldch;
    vdisp = *disp * ndcsiz * oldch;
    tl = grtrim_(label, label_len);
    labwid = txtsep;
    if (tl > 0)
        labwid += 1.0f;
    newch = txtfrc * vwidth / (labwid * ndcsiz);
    pgsch_(&newch);
    wedwid = vwidth * (1.0f - txtfrc);
    vxa = xa;
    vxb = xb;
    vya = ya;
    vyb = yb;
    if (nside == bot) {
        vyb = ya - vdisp;
        vya = vyb - wedwid;
    } else if (nside == top) {
        vya = yb + vdisp;
        vyb = vya + wedwid;
    } else if (nside == lft) {
        vxb = xa - vdisp;
        vxa = vxb - wedwid;
    } else {
        vxa = xb + vdisp;
        vxb = vxa + wedwid;
    }
    pgsvp_(&vxa, &vxb, &vya, &vyb);

    fg1 = *fg > *bg ? *fg : *bg;
    bg1 = *fg < *bg ? *fg : *bg;
    wdginc = (fg1 - bg1) / (float)(wdgpix - 1);
    for (i = 1; i <= wdgpix; i++)
        wdgarr[i - 1] = bg1 + (float)(i - 1) * wdginc;

    if (horiz) {
        pgswin_((const float[]){1.0f}, (const float[]){100.0f},
                (const float[]){0.9f}, (const float[]){1.1f});
        if (image)
            pgimag_(wdgarr, (const int[]){100}, (const int[]){1},
                    (const int[]){1}, (const int[]){100},
                    (const int[]){1}, (const int[]){1}, fg, bg, tr);
        else
            pggray_(wdgarr, (const int[]){100}, (const int[]){1},
                    (const int[]){1}, (const int[]){100},
                    (const int[]){1}, (const int[]){1}, fg, bg, tr);
        pgswin_(&bg1, &fg1, (const float[]){0.0f}, (const float[]){1.0f});
    } else {
        pgswin_((const float[]){0.9f}, (const float[]){1.1f},
                (const float[]){1.0f}, (const float[]){100.0f});
        if (image)
            pgimag_(wdgarr, (const int[]){1}, (const int[]){100},
                    (const int[]){1}, (const int[]){1},
                    (const int[]){1}, (const int[]){100}, fg, bg, tr);
        else
            pggray_(wdgarr, (const int[]){1}, (const int[]){100},
                    (const int[]){1}, (const int[]){1},
                    (const int[]){1}, (const int[]){100}, fg, bg, tr);
        pgswin_((const float[]){0.0f}, (const float[]){1.0f}, &bg1, &fg1);
    }

    if (nside == bot)
        pgbox_("BCNST", (const float[]){0.0f}, (const int[]){0},
               "BC", (const float[]){0.0f}, (const int[]){0}, 5, 2);
    else if (nside == top)
        pgbox_("BCMST", (const float[]){0.0f}, (const int[]){0},
               "BC", (const float[]){0.0f}, (const int[]){0}, 5, 2);
    else if (nside == lft)
        pgbox_("BC", (const float[]){0.0f}, (const int[]){0},
               "BCNST", (const float[]){0.0f}, (const int[]){0}, 2, 5);
    else
        pgbox_("BC", (const float[]){0.0f}, (const int[]){0},
               "BCMST", (const float[]){0.0f}, (const int[]){0}, 2, 5);

    if (tl > 0)
        pgmtxt_(side, &txtsep, (const float[]){1.0f},
                (const float[]){1.0f}, label, side_len, tl);

    pgsvp_(&xa, &xb, &ya, &yb);
    pgswin_(&wxa, &wxb, &wya, &wyb);
    pgsch_(&oldch);
    pgebuf_();
}
