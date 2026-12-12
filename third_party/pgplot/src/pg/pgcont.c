/* pgcont.c -- contour plotting: PGCONT, PGCONX, PGCNSC, PGCN01, PGCP
 * (ports of the same-named src/pg*.f).
 * The Fortran EXTERNAL PLOT callback becomes a C function pointer. */
#include "pgprot.h"
#include "pgstate.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PG_MAXEMX 256
#define PG_MAXEMY 256

/* PGCN01 traversal directions. */
#define CN_UP    1
#define CN_DOWN  2
#define CN_LEFT  3
#define CN_RIGHT 4

/* EXTERNAL callback type: SUBROUTINE PLOT(K, X, Y, Z) */
typedef void (*pg_plot_fn)(const int *k, const float *x, const float *y,
                           const float *z);

static void pgcnsc_(const float z[], const int *mx, const int *my,
                    const int *ia, const int *ib, const int *ja,
                    const int *jb, const float *z0, pg_plot_fn plot);
static void pgcn01_(const float z[], const int *mx, const int *my,
                    const int *ia, const int *ib, const int *ja,
                    const int *jb, const float *z0, pg_plot_fn plot,
                    int (*flags)[PG_MAXEMX][2], const int *is, const int *js,
                    const int *sdir);

/* ---- PGCP: contour callback for PGCONT ---- */
void pgcp_(const int *k, const float *x, const float *y, const float *z)
{
    float xx = pg_pg.trans[0] + pg_pg.trans[1] * *x +
               pg_pg.trans[2] * *y;
    float yy = pg_pg.trans[3] + pg_pg.trans[4] * *x +
               pg_pg.trans[5] * *y;
    (void)z;
    if (*k == 1)
        grlina_(&xx, &yy);
    else if (*k == 0)
        grmova_(&xx, &yy);
}

/* ---- PGCONT ---- */
void pgcont_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float c[], const int *nc, const float tr[])
{
    int i;
    if (pgnoto_("PGCONT", 6))
        return;
    for (i = 0; i < 6; i++)
        pg_pg.trans[i] = tr[i];
    pgconx_(a, idim, jdim, i1, i2, j1, j2, c, nc, pgcp_);
}

/* ---- PGCONX ---- */
void pgconx_(const float a[], const int *idim, const int *jdim,
             const int *i1, const int *i2, const int *j1, const int *j2,
             const float c[], const int *nc, pg_plot_fn plot)
{
    const int maxemx = 100, maxemy = 100;
    int i, nnx, nny, kx, ky, ki, kj, ia, ib, ja, jb, px, py;
    int ls, style;
    const float *z = a;

    if (pgnoto_("PGCONX", 6))
        return;
    if (*i1 < 1 || *i2 > *idim || *i1 >= *i2 ||
        *j1 < 1 || *j2 > *jdim || *j1 >= *j2) {
        grwarn_("PGCONX: invalid range I1:I2, J1:J2", 30);
        return;
    }
    if (*nc == 0)
        return;
    style = *nc > 0;
    pgqls_(&ls);
    pgbbuf_();
    nnx = *i2 - *i1 + 1;
    nny = *j2 - *j1 + 1;
    kx = 1;
    if ((nnx + maxemx - 2) / (maxemx - 1) > kx)
        kx = (nnx + maxemx - 2) / (maxemx - 1);
    ky = 1;
    if ((nny + maxemy - 2) / (maxemy - 1) > ky)
        ky = (nny + maxemy - 2) / (maxemy - 1);
    px = (nnx + kx - 1) / kx;
    py = (nny + ky - 1) / ky;
    for (ki = 1; ki <= kx; ki++) {
        ia = *i1 + (ki - 1) * px;
        ib = *i2 < ia + px ? *i2 : ia + px;
        for (kj = 1; kj <= ky; kj++) {
            ja = *j1 + (kj - 1) * py;
            jb = *j2 < ja + py ? *j2 : ja + py;
            if (style) {
                const int one = 1;
                grsls_(&one);
            }
            for (i = 1; i <= abs(*nc); i++) {
                if (style && c[i - 1] < 0.0f) {
                    const int two = 2;
                    grsls_(&two);
                }
                pgcnsc_(z, idim, jdim, &ia, &ib, &ja, &jb, &c[i - 1], plot);
                if (style) {
                    const int one = 1;
                    grsls_(&one);
                }
            }
        }
    }
    grsls_(&ls);
    pgebuf_();
}

/* ---- PGCNSC: single-contour, cell-scanning entry ---- */
static int rng_cont(float p, float p1, float p2)
{
    float mn = p1 < p2 ? p1 : p2;
    float mx = p1 > p2 ? p1 : p2;
    return p > mn && p <= mx && p1 != p2;
}

static void pgcnsc_(const float z[], const int *mx, const int *my,
                    const int *ia, const int *ib, const int *ja,
                    const int *jb, const float *z0, pg_plot_fn plot)
{
    static int flags[PG_MAXEMY][PG_MAXEMX][2];
    int i, j, ii, jj;

    if (*ib - *ia + 1 > PG_MAXEMX || *jb - *ja + 1 > PG_MAXEMY) {
        grwarn_("PGCNSC - array index range exceeds"
                " built-in limit of 100", 48);
        return;
    }
    memset(flags, 0, sizeof(flags));
    for (i = *ia; i <= *ib; i++) {
        ii = 1 + i - *ia;
        for (j = *ja; j <= *jb; j++) {
            jj = 1 + j - *ja;
            float z1 = z[(j - 1) * *mx + (i - 1)];
            if (i < *ib) {
                float z2 = z[(j - 1) * *mx + i];
                if (rng_cont(*z0, z1, z2))
                    flags[jj][ii][0] = 1;
            }
            if (j < *jb) {
                float z3 = z[j * *mx + (i - 1)];
                if (rng_cont(*z0, z1, z3))
                    flags[jj][ii][1] = 1;
            }
        }
    }
    /* scan bottom edge left-to-right */
    j = *ja;
    jj = j - *ja + 1;
    for (i = *ia; i <= *ib - 1; i++) {
        ii = i - *ia + 1;
        if (flags[jj][ii][0] &&
            z[(j - 1) * *mx + (i - 1)] > z[(j - 1) * *mx + i]) {
            const int up = 1;
            pgcn01_(z, mx, my, ia, ib, ja, jb, z0, plot,
                    flags, &i, &j, &up);
        }
    }
    /* scan right edge bottom-to-top */
    i = *ib;
    ii = i - *ia + 1;
    for (j = *ja; j <= *jb - 1; j++) {
        jj = j - *ja + 1;
        if (flags[jj][ii][1] &&
            z[(j - 1) * *mx + (i - 1)] > z[j * *mx + (i - 1)]) {
            const int left = 3;
            pgcn01_(z, mx, my, ia, ib, ja, jb, z0, plot,
                    flags, &i, &j, &left);
        }
    }
    /* scan top edge right-to-left */
    j = *jb;
    jj = j - *ja + 1;
    for (i = *ib - 1; i >= *ia; i--) {
        ii = i - *ia + 1;
        if (flags[jj][ii][0] &&
            z[(j - 1) * *mx + i] > z[(j - 1) * *mx + (i - 1)]) {
            const int down = 2;
            pgcn01_(z, mx, my, ia, ib, ja, jb, z0, plot,
                    flags, &i, &j, &down);
        }
    }
    /* scan left edge top-to-bottom */
    i = *ia;
    ii = i - *ia + 1;
    for (j = *jb - 1; j >= *ja; j--) {
        jj = j - *ja + 1;
        if (flags[jj][ii][1] &&
            z[j * *mx + (i - 1)] > z[(j - 1) * *mx + (i - 1)]) {
            const int right = 4;
            pgcn01_(z, mx, my, ia, ib, ja, jb, z0, plot,
                    flags, &i, &j, &right);
        }
    }
    /* scan the interior; every crossing found here belongs to a
     * closed contour (all unclosed ones were consumed above). */
    for (i = *ia + 1; i <= *ib - 1; i++) {
        ii = i - *ia + 1;
        for (j = *ja + 1; j <= *jb - 1; j++) {
            jj = j - *ja + 1;
            if (flags[jj][ii][0]) {
                int dir = CN_UP;
                if (z[(j - 1) * *mx + i] >
                    z[(j - 1) * *mx + (i - 1)])
                    dir = CN_DOWN;
                pgcn01_(z, mx, my, ia, ib, ja, jb, z0, plot,
                        flags, &i, &j, &dir);
            }
        }
    }
}

/* ---- PGCN01: trace a single contour ---- */
static void pgcn01_(const float z[], const int *mx, const int *my,
                    const int *ia, const int *ib, const int *ja,
                    const int *jb, const float *z0, pg_plot_fn plot,
                    int (*flags)[PG_MAXEMX][2], const int *is,
                    const int *js, const int *sdir)
{
    int i = *is, j = *js, dir = *sdir;
    int ii, jj;
    float x, y, startx, starty;
    int kk = 0; /* callback arg */
    float zz = *z0;

    /* PLOT(0, X, Y, Z0) -- initial move */
    ii = 1 + i - *ia;
    jj = 1 + j - *ja;
    if (dir == CN_UP || dir == CN_DOWN) {
        x = (float)i + (*z0 - z[(j - 1) * *mx + (i - 1)]) /
            (z[(j - 1) * *mx + i] - z[(j - 1) * *mx + (i - 1)]);
        y = (float)j;
    } else {
        x = (float)i;
        y = (float)j + (*z0 - z[(j - 1) * *mx + (i - 1)]) /
            (z[j * *mx + (i - 1)] - z[(j - 1) * *mx + (i - 1)]);
    }
    plot(&kk, &x, &y, &zz);
    startx = x;
    starty = y;

    for (;;) {
        ii = 1 + i - *ia;
        jj = 1 + j - *ja;
        switch (dir) {
        case CN_UP:
            flags[jj][ii][0] = 0;
            if (j == *jb) return;
            if (flags[jj][ii][1]) { dir = CN_LEFT; goto draw_line; }
            if (flags[jj][ii + 1][1]) { dir = CN_RIGHT; i++; goto draw_line; }
            if (flags[jj + 1][ii][0]) { j++; goto draw_cross; }
            goto close_contour;
        case CN_DOWN:
            flags[jj][ii][0] = 0;
            if (j == *ja) return;
            if (flags[jj - 1][ii + 1][1]) { dir = CN_RIGHT; i++; j--; goto draw_line; }
            if (flags[jj - 1][ii][1]) { dir = CN_LEFT; j--; goto draw_line; }
            if (flags[jj - 1][ii][0]) { j--; goto draw_cross; }
            goto close_contour;
        case CN_LEFT:
            flags[jj][ii][1] = 0;
            if (i == *ia) return;
            if (flags[jj][ii - 1][0]) { dir = CN_DOWN; i--; goto draw_cross; }
            if (flags[jj + 1][ii - 1][0]) { dir = CN_UP; i--; j++; goto draw_cross; }
            if (flags[jj][ii - 1][1]) { dir = CN_LEFT; i--; goto draw_line; }
            goto close_contour;
        case CN_RIGHT:
            flags[jj][ii][1] = 0;
            if (i == *ib) return;
            if (flags[jj + 1][ii][0]) { dir = CN_UP; j++; goto draw_cross; }
            if (flags[jj][ii][0]) { dir = CN_DOWN; goto draw_cross; }
            if (flags[jj][ii + 1][1]) { dir = CN_RIGHT; i++; goto draw_line; }
            goto close_contour;
        }
        break;

draw_line:
        /* X = REAL(I); Y = REAL(J) + frac */
        x = (float)i;
        y = (float)j + (*z0 - z[(j - 1) * *mx + (i - 1)]) /
            (z[j * *mx + (i - 1)] - z[(j - 1) * *mx + (i - 1)]);
        plot(&(const int){1}, &x, &y, &zz);
        continue;

draw_cross:
        x = (float)i + (*z0 - z[(j - 1) * *mx + (i - 1)]) /
            (z[(j - 1) * *mx + i] - z[(j - 1) * *mx + (i - 1)]);
        y = (float)j;
        plot(&(const int){1}, &x, &y, &zz);
        continue;

close_contour:
        plot(&(const int){1}, &startx, &starty, &zz);
        return;
    }
}
