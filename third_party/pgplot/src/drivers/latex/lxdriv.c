/* lxdriv.c -- PGPLOT LaTeX driver (picture environment).
 * Port of drivers/lxdriv.f, plus optional raster-image support.
 *
 * Device: /LATEX, default file pgplot.tex. Emits \put/\line/\multiput
 * picture primitives with a 0.25pt unit length; text is not drawn (the
 * LaTeX driver in original PGPLOT rasterises nothing either -- glyphs
 * are Hershey strokes, drawn as lines through opcode 12/13).
 *
 * Images (PGIMAG/PGGRAY): the original two-colour driver silently
 * dropped them.  This driver advertises a 256-entry colour table and
 * accumulates the image pixel rows, then emits them as vector
 * rectangles in the picture itself (colour-quantised, adaptively
 * downsampled and 2-D run-length merged to stay within TeX memory).
 * The enclosing document must load xcolor.  PGPLOT_LATEX_IMAGE=raster
 * embeds a PNG via \includegraphics instead (needs graphicx + libpng);
 * PGPLOT_LATEX_IMAGE=0 restores the original two-colour behaviour.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pgplot/pgplot_config.h"
#if PGPLOT_WITH_PNG
#include <png.h>
#endif

#include "pgprot.h"
#include "pgstr.h"
#include "corefonts.h"

static const char *lx_devnam = "LATEX (LaTeX picture environment)";

/* Native text: map PGPLOT's four fonts to the standard PostScript
 * families, whose AFM metrics (corefonts.h) match the widths returned
 * below.  The explicit T1 encoding avoids depending on the document's
 * fontenc choice; \rotatebox (graphicx) is used for rotated text. */
static const char *lx_font_cmd(int fi)
{
    switch (fi) {
    case 1:
        return "\\fontencoding{T1}\\fontfamily{phv}\\selectfont";
    case 2:
        return "\\fontencoding{T1}\\fontfamily{ptm}\\selectfont";
    case 3:
        return "\\fontencoding{T1}\\fontfamily{ptm}\\selectfont"
               "\\itshape";
    case 4:
        return "\\fontencoding{T1}\\fontfamily{ptm}\\selectfont"
               "\\bfseries\\itshape";
    default:
        return NULL;
    }
}

/* Escape one printable ASCII character for LaTeX text mode. */
static void lx_escape_char(int code, char *out, size_t outsz)
{
    const char *rep = NULL;
    switch (code) {
    case '#': rep = "\\#"; break;
    case '$': rep = "\\$"; break;
    case '%': rep = "\\%"; break;
    case '&': rep = "\\&"; break;
    case '_': rep = "\\_"; break;
    case '{': rep = "\\{"; break;
    case '}': rep = "\\}"; break;
    case '~': rep = "\\textasciitilde{}"; break;
    case '^': rep = "\\textasciicircum{}"; break;
    case '\\': rep = "\\textbackslash{}"; break;
    default:
        if (outsz > 1) {
            out[0] = (char)code;
            out[1] = '\0';
        } else if (outsz == 1) {
            out[0] = '\0';
        }
        return;
    }
    snprintf(out, outsz, "%s", rep);
}

static FILE *lx_lun;
static int lx_bx, lx_by;
static int lx_state;
static int lx_first = 1;

/* Optional image support: 0 = off, 1 = vector rectangles,
 * 2 = embedded PNG (\includegraphics). */
#define LX_IMG_OFF    0
#define LX_IMG_VECTOR 1
#define LX_IMG_RASTER 2

static char lx_texname[1024];       /* file name given to opcode 9 */
static int lx_image = LX_IMG_OFF;   /* mode for this file */
static int lx_maxrects = 18000;     /* TeX-memory budget for vector mode */
static unsigned char lx_ctab[256][3];
static unsigned char *lx_px;        /* page RGB buffer, rows top-down */
static int lx_pxw, lx_pxh;
static int lx_img_valid;            /* pending image bbox (device coords) */
static int lx_img_x0, lx_img_y0, lx_img_x1, lx_img_y1;
static int lx_img_seq;

static void lx_reset_image(int bx, int by);
static void lx_flush_image(void);

#if PGPLOT_WITH_PNG
/* Write the pending image crop (device coords) as an 8-bit RGB PNG. */
static int lx_write_png(const char *path, int x0, int y0, int w, int h)
{
    FILE *f;
    png_structp png;
    png_infop info;
    int row;

    if (lx_px == NULL)
        return 0;
    f = fopen(path, "wb");
    if (f == NULL)
        return 0;
    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) {
        fclose(f);
        return 0;
    }
    info = png_create_info_struct(png);
    if (info == NULL) {
        png_destroy_write_struct(&png, NULL);
        fclose(f);
        return 0;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        fclose(f);
        return 0;
    }
    png_init_io(png, f);
    png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8,
                 PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (row = 0; row < h; row++) {
        int y = y0 + (h - 1 - row);   /* PNG row 0 is the top of the crop */
        png_write_row(png, &lx_px[((size_t)(lx_pxh - 1 - y) * lx_pxw +
                                   x0) * 3]);
    }
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    fclose(f);
    return 1;
}
#else
static int lx_write_png(const char *path, int x0, int y0, int w, int h)
{
    (void)path; (void)x0; (void)y0; (void)w; (void)h;
    return 0;
}
#endif

/* ---- vector image emission ---------------------------------------- */

typedef struct {
    int x, w;                 /* device x and width */
    int y_top;                /* device y of the top edge */
    int height;               /* device height */
    int hb;                   /* block height (merge key) */
    unsigned char r, g, b;
} lx_run;

typedef struct {
    int x, y, w, h;
    unsigned char r, g, b;
} lx_rect;

typedef struct {
    lx_rect *v;
    int n, cap;
} lx_rectvec;

static int lx_rect_add(lx_rectvec *rv, lx_run *run, int max)
{
    if (rv->n >= max)
        return 0;
    if (rv->n == rv->cap) {
        int cap = rv->cap ? rv->cap * 2 : 4096;
        lx_rect *nv = realloc(rv->v, (size_t)cap * sizeof(*nv));
        if (nv == NULL)
            return 0;
        rv->v = nv;
        rv->cap = cap;
    }
    rv->v[rv->n].x = run->x;
    rv->v[rv->n].y = run->y_top - run->height + 1;
    rv->v[rv->n].w = run->w;
    rv->v[rv->n].h = run->height;
    rv->v[rv->n].r = run->r;
    rv->v[rv->n].g = run->g;
    rv->v[rv->n].b = run->b;
    rv->n++;
    return 1;
}

/* Build the vector rectangles for one sampling step.  Returns 1 when
 * the merged rectangle count fits in max, 0 otherwise (giving up early
 * once the budget is exceeded). */
static int lx_try_vector(int x0, int y0, int x1, int y1, int step,
                         int max, lx_rectvec *rv)
{
    int w = x1 - x0 + 1;
    int h = y1 - y0 + 1;
    int gw = (w + step - 1) / step;
    int gh = (h + step - 1) / step;
    int ys, nprev = 0, ncur, nnew, bx, i, j;
    lx_run *prev, *cur, *next;

    if (gw < 1 || gh < 1)
        return 0;
    prev = malloc((size_t)gw * sizeof(*prev));
    cur = malloc((size_t)gw * sizeof(*cur));
    next = malloc((size_t)gw * sizeof(*next));
    if (prev == NULL || cur == NULL || next == NULL) {
        free(prev);
        free(cur);
        free(next);
        return 0;
    }
    memset(rv, 0, sizeof(*rv));
    for (ys = 0; ys < gh; ys++) {
        int hb = h - ys * step;
        int ytop = y1 - ys * step;
        if (hb > step)
            hb = step;
        if (hb <= 0)
            break;
        /* Horizontal runs of quantised block colours in this row. */
        ncur = 0;
        for (bx = 0; bx < gw; bx++) {
            int bw = w - bx * step;
            int xdev = x0 + bx * step;
            long sr = 0, sg = 0, sb = 0;
            int cnt = 0, rr, cc, qr, qg, qb;
            if (bw > step)
                bw = step;
            if (bw <= 0)
                break;
            for (rr = 0; rr < hb; rr++) {
                int ydev = ytop - rr;
                int row = lx_pxh - 1 - ydev;
                const unsigned char *p;
                if (row < 0 || row >= lx_pxh)
                    continue;
                p = &lx_px[((size_t)row * lx_pxw + xdev) * 3];
                for (cc = 0; cc < bw; cc++) {
                    if (xdev + cc >= lx_pxw)
                        break;
                    sr += p[cc * 3 + 0];
                    sg += p[cc * 3 + 1];
                    sb += p[cc * 3 + 2];
                    cnt++;
                }
            }
            if (cnt == 0)
                continue;
            qr = (int)((sr + cnt / 2) / cnt);
            qg = (int)((sg + cnt / 2) / cnt);
            qb = (int)((sb + cnt / 2) / cnt);
            qr = ((qr + 8) / 16) * 16; if (qr > 255) qr = 255;
            qg = ((qg + 8) / 16) * 16; if (qg > 255) qg = 255;
            qb = ((qb + 8) / 16) * 16; if (qb > 255) qb = 255;
            if (ncur > 0 && cur[ncur - 1].x + cur[ncur - 1].w == xdev &&
                cur[ncur - 1].r == qr && cur[ncur - 1].g == qg &&
                cur[ncur - 1].b == qb) {
                cur[ncur - 1].w += bw;
            } else {
                cur[ncur].x = xdev;
                cur[ncur].w = bw;
                cur[ncur].y_top = ytop;
                cur[ncur].height = hb;
                cur[ncur].hb = hb;
                cur[ncur].r = (unsigned char)qr;
                cur[ncur].g = (unsigned char)qg;
                cur[ncur].b = (unsigned char)qb;
                ncur++;
            }
        }
        /* Merge runs with the row above when x, width, colour and block
         * height all match (2-D run-length encoding). */
        nnew = 0;
        i = j = 0;
        while (j < ncur) {
            while (i < nprev && prev[i].x < cur[j].x) {
                if (!lx_rect_add(rv, &prev[i++], max)) {
                    free(prev); free(cur); free(next);
                    free(rv->v); rv->v = NULL; rv->n = rv->cap = 0;
                    return 0;
                }
            }
            if (i < nprev && prev[i].x == cur[j].x) {
                if (prev[i].w == cur[j].w && prev[i].hb == cur[j].hb &&
                    prev[i].r == cur[j].r && prev[i].g == cur[j].g &&
                    prev[i].b == cur[j].b) {
                    prev[i].height += cur[j].hb;
                    next[nnew++] = prev[i++];
                    j++;
                } else {
                    if (!lx_rect_add(rv, &prev[i++], max)) {
                        free(prev); free(cur); free(next);
                        free(rv->v); rv->v = NULL; rv->n = rv->cap = 0;
                        return 0;
                    }
                }
            } else {
                next[nnew++] = cur[j++];
            }
        }
        while (i < nprev) {
            if (!lx_rect_add(rv, &prev[i++], max)) {
                free(prev); free(cur); free(next);
                free(rv->v); rv->v = NULL; rv->n = rv->cap = 0;
                return 0;
            }
        }
        {
            lx_run *t = prev;
            prev = next;
            next = t;
            nprev = nnew;
        }
    }
    i = 0;
    while (i < nprev) {
        if (!lx_rect_add(rv, &prev[i++], max)) {
            free(prev); free(cur); free(next);
            free(rv->v); rv->v = NULL; rv->n = rv->cap = 0;
            return 0;
        }
    }
    free(prev);
    free(cur);
    free(next);
    return 1;
}

static void lx_emit_vector_image(int x0, int y0, int x1, int y1, int max)
{
    int step;
    lx_rectvec rv;

    for (step = 1; step <= 256; step++) {
        if (lx_try_vector(x0, y0, x1, y1, step, max, &rv)) {
            int i;
            /* Fill the whole image area with the dominant cell colour
             * first.  A residual hairline between two independently
             * anti-aliased cells then blends with this colour instead of
             * the white page, which removes the visible grid at low
             * render resolutions. */
            {
                long long *area = calloc(4096, sizeof(*area));
                unsigned char *rep = calloc(4096, 3);
                long long bestarea = -1;
                int best = -1;
                if (area != NULL && rep != NULL) {
                    for (i = 0; i < rv.n; i++) {
                        int kb = ((rv.v[i].r >> 4) << 8) |
                                 ((rv.v[i].g >> 4) << 4) |
                                 (rv.v[i].b >> 4);
                        long long a = (long long)rv.v[i].w * rv.v[i].h;
                        if (area[kb] == 0) {
                            rep[kb * 3 + 0] = rv.v[i].r;
                            rep[kb * 3 + 1] = rv.v[i].g;
                            rep[kb * 3 + 2] = rv.v[i].b;
                        }
                        area[kb] += a;
                    }
                    for (i = 0; i < 4096; i++) {
                        if (area[i] > bestarea) {
                            bestarea = area[i];
                            best = i;
                        }
                    }
                    if (best >= 0) {
                        fprintf(lx_lun,
                                "\\put(%4d,%4d){\\color[RGB]{%d,%d,%d}"
                                "\\rule{%d\\unitlength}{%d\\unitlength}}\n",
                                x0, y0, rep[best * 3 + 0],
                                rep[best * 3 + 1], rep[best * 3 + 2],
                                x1 - x0 + 1, y1 - y0 + 1);
                    }
                }
                free(area);
                free(rep);
            }
            fprintf(lx_lun, "%% PGPLOT image: %d vector cells\n", rv.n);
            for (i = 0; i < rv.n; i++) {
                /* Overlap neighbouring cells by a tiny amount: PDF
                 * rasterisers anti-alias each filled rectangle
                 * independently, and exact shared edges can otherwise
                 * show hairline seams between cells. */
                double cw = rv.v[i].w + 0.25;
                double ch = rv.v[i].h + 0.25;
                fprintf(lx_lun,
                        "\\put(%4d,%4d){\\color[RGB]{%d,%d,%d}"
                        "\\rule{%g\\unitlength}{%g\\unitlength}}\n",
                        rv.v[i].x, rv.v[i].y, rv.v[i].r, rv.v[i].g,
                        rv.v[i].b, cw, ch);
            }
            free(rv.v);
            return;
        }
    }
    grwarn_("LaTeX image: cannot fit vector cells in the memory budget",
            58);
}

/* Derived PNG file name: strip the .tex suffix and add _imgN.png. */
static void lx_image_name(char *out, size_t outsz, int seq)
{
    const char *dot = strrchr(lx_texname, '.');
    size_t base = dot != NULL ? (size_t)(dot - lx_texname)
                              : strlen(lx_texname);
    snprintf(out, outsz, "%.*s_img%d.png", (int)base, lx_texname, seq);
}

/* Emit the pending image as \put(...){\includegraphics...}.  Called
 * when the next non-pixel opcode arrives (or the picture ends), which
 * is exactly where the image sits in the drawing order. */
static void lx_flush_image(void)
{
    char path[1200];
    int w, h;

    if (!lx_img_valid)
        return;
    lx_img_valid = 0;
    if (!lx_image || lx_lun == NULL || lx_px == NULL)
        return;
    w = lx_img_x1 - lx_img_x0 + 1;
    h = lx_img_y1 - lx_img_y0 + 1;
    if (w < 1 || h < 1)
        return;
    if (lx_image == LX_IMG_VECTOR) {
        lx_emit_vector_image(lx_img_x0, lx_img_y0, lx_img_x1,
                             lx_img_y1, lx_maxrects);
        return;
    }
    lx_image_name(path, sizeof(path), lx_img_seq);
    if (!lx_write_png(path, lx_img_x0, lx_img_y0, w, h)) {
        grwarn_("LaTeX image: cannot write PNG file", 37);
        return;
    }
    fprintf(lx_lun,
            "\\put(%4d,%4d){\\includegraphics[width=%d\\unitlength,"
            "height=%d\\unitlength]{%s}}\n",
            lx_img_x0, lx_img_y0, w, h, path);
    lx_img_seq++;
}

/* Allocate a white page buffer for the new picture. */
static void lx_reset_image(int bx, int by)
{
    free(lx_px);
    lx_px = NULL;
    lx_pxw = lx_pxh = 0;
    lx_img_valid = 0;
    if (!lx_image || bx < 1 || by < 1)
        return;
    /* Refuse absurd allocations (e.g. a 32767x32767 PGPAP surface). */
    if ((double)bx * (double)by * 3.0 > 128.0 * 1024.0 * 1024.0) {
        grwarn_("LaTeX image: page buffer too large, images disabled "
                "for this picture", 65);
        return;
    }
    lx_px = malloc((size_t)bx * (size_t)by * 3);
    if (lx_px == NULL) {
        grwarn_("LaTeX image: cannot allocate page buffer", 42);
        return;
    }
    memset(lx_px, 255, (size_t)bx * (size_t)by * 3);
    lx_pxw = bx;
    lx_pxh = by;
}

void lxdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    (void)chr_cap;
    if (lx_first)
        lx_first = 0;
    /* Any opcode other than a pixel row marks the end of an image
     * block; emit its \includegraphics at this point in the picture
     * so later strokes keep their z-order. */
    if (*ifunc != 26)
        lx_flush_image();

    switch (*ifunc) {
    case 1:
        pgstr_assign(chr, chr_cap, lx_devnam, (int)strlen(lx_devnam));
        *lchr = (int)strlen(lx_devnam);
        return;

    case 2:
        rbuf[0] = 0.0f; rbuf[1] = 32767.0f;
        rbuf[2] = 0.0f; rbuf[3] = 32767.0f;
        rbuf[4] = 0.0f;
        rbuf[5] = lx_image ? 255.0f : 1.0f;
        *nbuf = 6;
        return;

    case 3:
        rbuf[0] = 72.0f / 0.25f;
        rbuf[1] = 72.0f / 0.25f;
        rbuf[2] = 1.0f;
        *nbuf = 3;
        return;

    case 4: {
        /* Position 7 advertises line-of-pixels (opcode 26) so
         * PGIMAG/PGGRAY are rendered; position 12 advertises native
         * text (opcode 31) so labels are typeset with LaTeX fonts
         * instead of Hershey strokes. */
        char cap[12];
        int i;
        for (i = 0; i < 12; i++)
            cap[i] = 'N';
        cap[0] = 'H';
        if (lx_image)
            cap[6] = 'P';
        cap[11] = 'T';
        pgstr_assign(chr, chr_cap, cap, 12);
        *lchr = 12;
        return;
    }

    case 5:
        pgstr_assign(chr, chr_cap, "pgplot.tex", 10);
        *lchr = 10;
        return;

    case 6:
        rbuf[0] = 0.0f;
        rbuf[1] = (float)lx_bx;
        rbuf[2] = 0.0f;
        rbuf[3] = (float)lx_by;
        *nbuf = 4;
        return;

    case 7:
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;

    case 8:
        return;

    case 9: { /* Open workstation */
        char name[256];
        int n = *lchr;
        if (lx_state == 1) {
            grwarn_("a PGPLOT LaTeX file is already open", 38);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
            *nbuf = 2;
            return;
        }
        if (n > (int)sizeof(name) - 1)
            n = (int)sizeof(name) - 1;
        memcpy(name, chr, (size_t)n);
        name[n] = '\0';
        lx_lun = fopen(name, "w");
        if (lx_lun == NULL) {
            char msg[300];
            int ml = snprintf(msg, sizeof(msg),
                              "Cannot open output file for LaTeX picture: %.*s",
                              n, chr);
            grwarn_(msg, ml);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
        } else {
            int i;
            rbuf[0] = 9.0f;
            rbuf[1] = 1.0f;
            lx_state = 1;
            lx_bx = 1728;
            lx_by = 1728;
            snprintf(lx_texname, sizeof(lx_texname), "%s", name);
            lx_image = LX_IMG_VECTOR;
            lx_maxrects = 18000;
            {
                char eb[32];
                int lv = 0;
                grgenv_("LATEX_IMAGE", eb, &lv, 11, (int)sizeof(eb));
                if (lv > 0) {
                    if (eb[0] == '0' ||
                        (lv >= 2 && (eb[0] == 'N' || eb[0] == 'n')))
                        lx_image = LX_IMG_OFF;
                    else if (eb[0] == 'r' || eb[0] == 'R' ||
                             eb[0] == 'p' || eb[0] == 'P') {
#if PGPLOT_WITH_PNG
                        lx_image = LX_IMG_RASTER;
#else
                        grwarn_("LaTeX: raster images need libpng; "
                                "using vector cells", 51);
#endif
                    }
                }
                lv = 0;
                grgenv_("LATEX_MAXRECTS", eb, &lv, 15,
                        (int)sizeof(eb));
                if (lv > 0) {
                    int p = 1;
                    int v = grctoi_(eb, &p, lv);
                    if (v >= 1000)
                        lx_maxrects = v;
                }
            }
            /* Default colour table: grayscale; PGCTAB/PGSCR will
             * replace the entries actually used by the image. */
            for (i = 0; i < 256; i++) {
                lx_ctab[i][0] = (unsigned char)i;
                lx_ctab[i][1] = (unsigned char)i;
                lx_ctab[i][2] = (unsigned char)i;
            }
            lx_ctab[0][0] = lx_ctab[0][1] = lx_ctab[0][2] = 0;
            lx_ctab[1][0] = lx_ctab[1][1] = lx_ctab[1][2] = 255;
            lx_img_seq = 0;
        }
        *nbuf = 2;
        return;
    }

    case 10:
        lx_reset_image(0, 0);
        if (lx_lun != NULL) {
            fclose(lx_lun);
            lx_lun = NULL;
        }
        lx_state = 0;
        return;

    case 11: /* Begin picture */
        lx_bx = nintf_(rbuf[0]);
        lx_by = nintf_(rbuf[1]);
        lx_reset_image(lx_bx, lx_by);
        if (lx_lun == NULL)
            return;
        fprintf(lx_lun, "\\setlength{\\unitlength}{0.25pt}\n");
        fprintf(lx_lun, "\\linethickness{1pt}\n");
        fprintf(lx_lun, "\\begin{picture}(%6d,%6d)(0,0)\n",
                lx_bx, lx_by);
        return;

    case 12: { /* Draw line */
        int x1 = nintf_(rbuf[0]);
        int y1 = nintf_(rbuf[1]);
        int x2 = nintf_(rbuf[2]);
        int y2 = nintf_(rbuf[3]);
        if (lx_lun == NULL)
            return;
        if (x2 == x1) {
            int length = abs(y2 - y1);
            int isign = length != 0 ? (y2 - y1) / length : 1;
            fprintf(lx_lun, "\\put(%4d,%4d){\\line(0,%4d){%4d}}\n",
                    x1, y1, isign, length);
            return;
        }
        if (y2 == y1) {
            int length = abs(x2 - x1);
            int isign = length != 0 ? (x2 - x1) / length : 1;
            fprintf(lx_lun, "\\put(%4d,%4d){\\line(%4d,0){%4d}}\n",
                    x1, y1, isign, length);
            return;
        }
        {
            float slope = (float)(y2 - y1) / (float)(x2 - x1);
            int incr = x2 < x1 ? -1 : 1;
            int ninc = abs(x2 - x1);
            float delx = (float)incr;
            float dely = slope * (float)incr;
            if (ninc < 1)
                ninc = 1;
            while (fabsf(dely) > 1.0f) {
                ninc *= 2;
                delx /= 2.0f;
                dely = slope * delx;
            }
            fprintf(lx_lun,
                    "\\multiput(%4d,%4d)(%8.3f,%8.3f){%4d}{\\circle*{1}}\n",
                    x1, y1, delx, dely, ninc);
        }
        return;
    }

    case 13: { /* Draw dot */
        int i = nintf_(rbuf[0]);
        int j = nintf_(rbuf[1]);
        if (lx_lun != NULL)
            fprintf(lx_lun, "\\put(%4d,%4d){\\circle*{1}}\n", i, j);
        return;
    }

    case 21: { /* Set colour representation (used by PGCTAB) */
        int ci = nintf_(rbuf[0]);
        if (lx_image && ci >= 0 && ci < 256) {
            float r = rbuf[1] < 0.0f ? 0.0f : (rbuf[1] > 1.0f ? 1.0f : rbuf[1]);
            float g = rbuf[2] < 0.0f ? 0.0f : (rbuf[2] > 1.0f ? 1.0f : rbuf[2]);
            float b = rbuf[3] < 0.0f ? 0.0f : (rbuf[3] > 1.0f ? 1.0f : rbuf[3]);
            lx_ctab[ci][0] = (unsigned char)(r * 255.0f + 0.5f);
            lx_ctab[ci][1] = (unsigned char)(g * 255.0f + 0.5f);
            lx_ctab[ci][2] = (unsigned char)(b * 255.0f + 0.5f);
        }
        return;
    }

    case 26: { /* Line of pixels (PGIMAG / PGGRAY) */
        int x0, y, n, i, xa, xb, row;
        if (!lx_image || lx_px == NULL)
            return;
        x0 = nintf_(rbuf[0]);
        y = nintf_(rbuf[1]);
        n = *nbuf - 2;
        if (n <= 0 || y < 0 || y >= lx_pxh)
            return;
        xa = x0 < 0 ? 0 : x0;
        xb = x0 + n - 1;
        if (xb > lx_pxw - 1)
            xb = lx_pxw - 1;
        if (xa > xb)
            return;
        row = lx_pxh - 1 - y;
        for (i = 0; i < n; i++) {
            int x = x0 + i;
            int ci;
            if (x < 0 || x >= lx_pxw)
                continue;
            ci = nintf_(rbuf[i + 2]);
            if (ci < 0) ci = 0;
            if (ci > 255) ci = 255;
            memcpy(&lx_px[((size_t)row * lx_pxw + x) * 3],
                   lx_ctab[ci], 3);
        }
        if (!lx_img_valid) {
            lx_img_x0 = xa;
            lx_img_x1 = xb;
            lx_img_y0 = lx_img_y1 = y;
            lx_img_valid = 1;
        } else {
            if (xa < lx_img_x0) lx_img_x0 = xa;
            if (xb > lx_img_x1) lx_img_x1 = xb;
            if (y < lx_img_y0) lx_img_y0 = y;
            if (y > lx_img_y1) lx_img_y1 = y;
        }
        return;
    }

    case 31: { /* Native text: draw one glyph, return its advance */
        int fi = nintf_(rbuf[4]);
        int code = nintf_(rbuf[5]);
        const pg_corefont *cf;
        float size_dev, adv;

        *nbuf = 0;
        if (fi < 1 || fi > 4 || code < 32 || code > 126)
            return;
        cf = PG_COREFONT(fi);
        if (rbuf[3] <= 0.0f)
            return;
        /* LaTeX \fontsize is the design size; solve for the cap height
         * that PGPLOT requested using the matching AFM metrics. */
        size_dev = rbuf[3] / ((float)cf->cap_height / 1000.0f);
        adv = (float)cf->width[code - 32] / 1000.0f * size_dev;
        if (rbuf[6] != 0.0f) {           /* metrics query */
            rbuf[0] = adv;
            rbuf[1] = (float)cf->ascender / 1000.0f * size_dev;
            rbuf[2] = (float)cf->descender / 1000.0f * size_dev;
            *nbuf = 1;
            return;
        }
        if (lx_lun != NULL && code != ' ') {
            int x = nintf_(rbuf[0]);
            int y = nintf_(rbuf[1]);
            float ang = rbuf[2];
            float size_pt = size_dev * 0.25f;   /* picture unit = 0.25pt */
            char text[32];
            if (size_pt < 0.1f)
                size_pt = 0.1f;
            lx_escape_char(code, text, sizeof(text));
            if (fabsf(ang) < 0.01f) {
                fprintf(lx_lun,
                        "\\put(%4d,%4d){%s\\fontsize{%.3fpt}{%.3fpt}"
                        "\\selectfont %s}\n",
                        x, y, lx_font_cmd(fi), size_pt, size_pt, text);
            } else {
                fprintf(lx_lun,
                        "\\put(%4d,%4d){\\rotatebox[origin=lb]{%.3f}"
                        "{\\smash{%s\\fontsize{%.3fpt}{%.3fpt}"
                        "\\selectfont %s}}}\n",
                        x, y, ang, lx_font_cmd(fi), size_pt, size_pt,
                        text);
            }
        }
        rbuf[0] = adv;
        *nbuf = 1;
        return;
    }

    case 14: /* End picture */
        if (lx_lun != NULL)
            fprintf(lx_lun, "\\end{picture}\n");
        return;

    default:
        *nbuf = -1;
        return;
    }
}
