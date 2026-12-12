/* pdfdriv.c -- PGPLOT native PDF driver (PDF 1.4).
 *
 * New in the C11 rewrite (the original PGPLOT only produces
 * PostScript). Emits a vector PDF whose drawing model mirrors the
 * PostScript driver: content is written in device units (1/1000 inch)
 * under a single 0.072 scale matrix, so all text (Hershey strokes) and
 * lines stay vector. Multi-page output goes into one PDF file.
 *
 * Device type: /PDF. Default file: pgplot.pdf ('-' = stdout).
 * Environment: PGPLOT_PDF_WIDTH / PGPLOT_PDF_HEIGHT (drawing area in
 * milli-inches; default 10500 x 7800, landscape 11 x 8.5 in page).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#include "pgprot.h"
#include "pgstr.h"
#include "corefonts.h"

#define PDF_MAXCOLORS   256
#define PDF_DEF_WIDTH   10500   /* drawing area, milli-inches */
#define PDF_DEF_HEIGHT   7800
#define PDF_PAGE_TX       250   /* offsets of drawing area, milli-inches */
#define PDF_PAGE_TY       350
/* The content matrix [0.072 0 0 0.072 e f] takes e,f in POINTS, so the
 * milli-inch offsets are converted when the matrix is emitted. */
#define PDF_MEDIA_W       792   /* 11 in, points */
#define PDF_MEDIA_H       612   /* 8.5 in */

static const char *pdf_name =
    "PDF   (Portable Document Format file)";
static const char *pdf_defnam = "pgplot.pdf";

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
} pdf_buf;

static pdf_buf *pdf_pages;
static int      pdf_npages;
static int      pdf_pages_cap;
static pdf_buf *pdf_cur;            /* current page content */
static int      pdf_state;          /* 0 = closed */
static char     pdf_fname[256];
static int      pdf_fnamelen;
static int      pdf_stdout;
static int      pdf_width = PDF_DEF_WIDTH;
static int      pdf_height = PDF_DEF_HEIGHT;
static float    pdf_r[PDF_MAXCOLORS], pdf_g[PDF_MAXCOLORS],
                pdf_b[PDF_MAXCOLORS];
static int      pdf_cindex = 1;
static float    pdf_lw = 1.0f;
static int      pdf_first = 1;
static int      pdf_fontsused;      /* bit 1-4: native fonts used */

/* polygon fill state (opcode 20) */
static int      pdf_poly_left;      /* vertices left; <0 = inactive */
static int      pdf_poly_start;

/* image state (opcode 26) */
static unsigned char *pdf_img;
static int      pdf_img_w, pdf_img_h, pdf_img_cnt;
static float    pdf_img_m[6];
static int      pdf_img_active;

/* ---- dynamic buffers ---- */

static void buf_grow(pdf_buf *b, size_t need)
{
    if (b->len + need + 1 <= b->cap)
        return;
    while (b->len + need + 1 > b->cap)
        b->cap = b->cap ? b->cap * 2 : 4096;
    b->buf = realloc(b->buf, b->cap);
}

static void buf_append(pdf_buf *b, const char *s, size_t n)
{
    buf_grow(b, n);
    memcpy(b->buf + b->len, s, n);
    b->len += n;
    b->buf[b->len] = '\0';
}

static void buf_printf(pdf_buf *b, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if (n >= (int)sizeof(tmp)) {
        char *big = malloc((size_t)n + 1);
        if (!big)
            return;
        va_start(ap, fmt);
        vsnprintf(big, (size_t)n + 1, fmt, ap);
        va_end(ap);
        buf_append(b, big, (size_t)n);
        free(big);
        return;
    }
    buf_append(b, tmp, (size_t)n);
}

/* ---- palette ---- */

static void pdf_init_palette(void)
{
    /* Printer-style palette (like the PostScript driver): index 0 is
     * the white background, index 1 the black ink, then the standard
     * PGPLOT colours; 14/15 light/dark grey. */
    static const unsigned char base[16][3] = {
        { 255, 255, 255 }, {   0,   0,   0 }, { 255,   0,   0 },
        {   0, 255,   0 }, {   0,   0, 255 }, {   0, 255, 255 },
        { 255,   0, 255 }, { 255, 255,   0 }, { 255, 128,   0 },
        { 128, 255,   0 }, {   0, 255, 128 }, {   0, 128, 255 },
        { 128,   0, 255 }, { 255,   0, 128 }, {  85,  85,  85 },
        { 170, 170, 170 }
    };
    int i;
    for (i = 0; i < 16; i++) {
        pdf_r[i] = base[i][0] / 255.0f;
        pdf_g[i] = base[i][1] / 255.0f;
        pdf_b[i] = base[i][2] / 255.0f;
    }
    for (i = 16; i < PDF_MAXCOLORS; i++) {
        float v = (float)(i - 16) / (float)(PDF_MAXCOLORS - 17);
        pdf_r[i] = pdf_g[i] = pdf_b[i] = v;
    }
}

/* ---- PDF output assembly ---- */

static pdf_buf *pdf_out;

static void out_append(const char *s, size_t n) { buf_append(pdf_out, s, n); }
static void out_printf(const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0)
        out_append(tmp, (size_t)(n < (int)sizeof(tmp) ? n : (int)sizeof(tmp) - 1));
}

static void pdf_write_file(void)
{
    int i, nobjs;
    long *offsets;
    long xref_off;
    FILE *fp;

    if (pdf_npages < 1)
        return;

    pdf_out = calloc(1, sizeof(*pdf_out));
    if (pdf_out == NULL)
        return;
    nobjs = 2 + 2 * pdf_npages + 4;   /* + the four standard fonts */
    offsets = calloc((size_t)nobjs + 1, sizeof(long));
    if (offsets == NULL) {
        free(pdf_out);
        pdf_out = NULL;
        return;
    }

    /* Header with the binary-marker comment line. */
    out_append("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n", 15);

    /* Object 1: catalog. */
    offsets[1] = (long)pdf_out->len;
    out_printf("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    /* Object 2: page tree. */
    offsets[2] = (long)pdf_out->len;
    out_printf("2 0 obj\n<< /Type /Pages /Kids [");
    for (i = 0; i < pdf_npages; i++)
        out_printf("%d 0 R ", 3 + 2 * i);
    out_printf("] /Count %d >>\nendobj\n", pdf_npages);

    /* Page and content objects. */
    {
        int fontbase = 3 + 2 * pdf_npages;
        char fontres[160];
        int frlen = 0, fi;
        fontres[0] = '\0';
        for (fi = 1; fi <= 4; fi++) {
            if (pdf_fontsused & (1 << fi)) {
                int n = snprintf(fontres + frlen,
                                 sizeof(fontres) - (size_t)frlen,
                                 "/F%d %d 0 R ", fi, fontbase + fi - 1);
                if (n > 0 && frlen + n < (int)sizeof(fontres))
                    frlen += n;
            }
        }
        for (i = 0; i < pdf_npages; i++) {
            int pageno = 3 + 2 * i;
            int contno = 4 + 2 * i;
            offsets[pageno] = (long)pdf_out->len;
            if (frlen > 0)
                out_printf("%d 0 obj\n<< /Type /Page /Parent 2 0 R "
                           "/MediaBox [0 0 %d %d] /Contents %d 0 R "
                           "/Resources << /Font << %s>> >> >>\nendobj\n",
                           pageno, PDF_MEDIA_W, PDF_MEDIA_H, contno,
                           fontres);
            else
                out_printf("%d 0 obj\n<< /Type /Page /Parent 2 0 R "
                           "/MediaBox [0 0 %d %d] /Contents %d 0 R >>\n"
                           "endobj\n",
                           pageno, PDF_MEDIA_W, PDF_MEDIA_H, contno);
            offsets[contno] = (long)pdf_out->len;
            out_printf("%d 0 obj\n<< /Length %lu >>\nstream\n",
                       contno, (unsigned long)pdf_pages[i].len);
            out_append(pdf_pages[i].buf, pdf_pages[i].len);
            out_append("\nendstream\nendobj\n", 18);
        }
        /* The four standard fonts used by native text (base-14, no
         * embedding required). */
        for (i = 0; i < 4; i++) {
            int fn = fontbase + i;
            offsets[fn] = (long)pdf_out->len;
            out_printf("%d 0 obj\n<< /Type /Font /Subtype /Type1 "
                       "/BaseFont /%s /Encoding /WinAnsiEncoding >>\n"
                       "endobj\n", fn, pg_corefonts[i].ps_name);
        }
    }

    /* Cross-reference table and trailer. */
    xref_off = (long)pdf_out->len;
    out_printf("xref\n0 %d\n", nobjs + 1);
    out_printf("0000000000 65535 f \n");
    for (i = 1; i <= nobjs; i++)
        out_printf("%010ld 00000 n \n", offsets[i]);
    out_printf("trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%ld\n%%%%EOF\n",
               nobjs + 1, xref_off);

    if (pdf_stdout) {
        fwrite(pdf_out->buf, 1, pdf_out->len, stdout);
    } else {
        fp = fopen(pdf_fname, "wb");
        if (fp == NULL) {
            char msg[300];
            int ml = snprintf(msg, sizeof(msg),
                              "Cannot open output file for PDF plot: %s",
                              pdf_fname);
            grwarn_(msg, ml);
        } else {
            fwrite(pdf_out->buf, 1, pdf_out->len, fp);
            fclose(fp);
        }
    }

    free(offsets);
    free(pdf_out->buf);
    free(pdf_out);
    pdf_out = NULL;
}

void pdfdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode)
{
    (void)mode;

    if (pdf_first) {
        pdf_first = 0;
        pdf_init_palette();
    }

    switch (*ifunc) {
    case 1:
        pgstr_assign(chr, chr_cap, pdf_name, (int)strlen(pdf_name));
        *lchr = (int)strlen(pdf_name);
        return;
    case 2:
        rbuf[0] = 0; rbuf[1] = -1; rbuf[2] = 0;
        rbuf[3] = -1; rbuf[4] = 0; rbuf[5] = 255;
        *nbuf = 6;
        return;
    case 3:
        rbuf[0] = 1000.0f; rbuf[1] = 1000.0f; rbuf[2] = 5.0f;
        *nbuf = 3;
        return;
    case 4: /* H hardcopy, N cursor, N dash, A area fill, T thick,
             * N rect, Q images(op26), N , Y qcolor, N software markers,
             * N scroll, T native text */
        pgstr_assign(chr, chr_cap, "HNNATNQNYNNT", 12);
        *lchr = 12;
        return;
    case 5:
        pgstr_assign(chr, chr_cap, pdf_defnam, (int)strlen(pdf_defnam));
        *lchr = (int)strlen(pdf_defnam);
        return;
    case 6:
        rbuf[0] = 0;
        rbuf[1] = (float)(pdf_width - 1);
        rbuf[2] = 0;
        rbuf[3] = (float)(pdf_height - 1);
        *nbuf = 4;
        return;
    case 7:
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;
    case 8:
        return;
    case 9: { /* open */
        int lv;
        if (pdf_state) {
            grwarn_("a PGPLOT PDF file is already open", 33);
            rbuf[0] = 0; rbuf[1] = 0;
            return;
        }
        {
            char tmp[32];
            grgenv_("PDF_WIDTH", tmp, &lv, 9, (int)sizeof(tmp));
            if (lv > 0) {
                int v = atoi(tmp);
                if (v > 0) pdf_width = v;
            }
            grgenv_("PDF_HEIGHT", tmp, &lv, 10, (int)sizeof(tmp));
            if (lv > 0) {
                int v = atoi(tmp);
                if (v > 0) pdf_height = v;
            }
        }
        pdf_stdout = (*lchr == 1 && chr[0] == '-');
        pdf_fnamelen = *lchr > 0 ? *lchr : 0;
        if (pdf_fnamelen > (int)sizeof(pdf_fname) - 1)
            pdf_fnamelen = (int)sizeof(pdf_fname) - 1;
        memcpy(pdf_fname, chr, (size_t)pdf_fnamelen);
        pdf_fname[pdf_fnamelen] = '\0';
        pdf_state = 1;
        pdf_npages = 0;
        pdf_cur = NULL;
        pdf_fontsused = 0;
        rbuf[0] = 9.0f;         /* unit number (unused) */
        rbuf[1] = 1.0f;
        *nbuf = 2;
        return;
    }
    case 10: /* close */
        if (!pdf_state)
            return;
        pdf_write_file();
        pdf_state = 0;
        return;
    case 11: { /* begin picture: new page */
        pdf_buf *pg;
        if (pdf_npages + 1 > pdf_pages_cap) {
            int ncap = pdf_pages_cap ? pdf_pages_cap * 2 : 8;
            pdf_pages = realloc(pdf_pages,
                                (size_t)ncap * sizeof(pdf_buf));
            memset(pdf_pages + pdf_pages_cap, 0,
                   (size_t)(ncap - pdf_pages_cap) * sizeof(pdf_buf));
            pdf_pages_cap = ncap;
        }
        pg = &pdf_pages[pdf_npages++];
        pg->len = 0;
        pg->buf = NULL;
        pg->cap = 0;
        pdf_cur = pg;
        buf_printf(pdf_cur, "q\n");
        buf_printf(pdf_cur, "0.072 0 0 0.072 %.2f %.2f cm\n",
                   0.072 * PDF_PAGE_TX, 0.072 * PDF_PAGE_TY);
        buf_printf(pdf_cur, "1 J 1 j\n");
        buf_printf(pdf_cur, "%.4f w\n", 5.0f * pdf_lw);
        pdf_poly_left = -1;
        return;
    }
    case 12: /* draw line */
        if (!pdf_cur)
            return;
        buf_printf(pdf_cur, "%d %d m %d %d l S\n",
                   nintf_(rbuf[0]), nintf_(rbuf[1]),
                   nintf_(rbuf[2]), nintf_(rbuf[3]));
        return;
    case 13: /* draw dot */
        if (!pdf_cur)
            return;
        buf_printf(pdf_cur, "%d %d m %d %d l S\n",
                   nintf_(rbuf[0]), nintf_(rbuf[1]),
                   nintf_(rbuf[0]), nintf_(rbuf[1]));
        return;
    case 14: /* end picture */
        if (pdf_cur)
            buf_printf(pdf_cur, "Q\n");
        return;
    case 15: /* set color index */
        pdf_cindex = nintf_(rbuf[0]);
        if (pdf_cur && pdf_cindex >= 0 && pdf_cindex < PDF_MAXCOLORS)
            buf_printf(pdf_cur,
                       "%.4f %.4f %.4f RG %.4f %.4f %.4f rg\n",
                       pdf_r[pdf_cindex], pdf_g[pdf_cindex],
                       pdf_b[pdf_cindex],
                       pdf_r[pdf_cindex], pdf_g[pdf_cindex],
                       pdf_b[pdf_cindex]);
        return;
    case 16:
    case 18:
        return;
    case 19: /* line style: software dashing at core level */
        return;
    case 20: { /* polygon fill */
        int i0, j0;
        if (!pdf_cur)
            return;
        if (pdf_poly_left < 0) {        /* first call: vertex count */
            pdf_poly_left = nintf_(rbuf[0]);
            pdf_poly_start = 1;
            return;
        }
        i0 = nintf_(rbuf[0]);
        j0 = nintf_(rbuf[1]);
        pdf_poly_left--;
        if (pdf_poly_start) {
            buf_printf(pdf_cur, "%d %d m\n", i0, j0);
            pdf_poly_start = 0;
        } else if (pdf_poly_left == 0) {
            buf_printf(pdf_cur, "%d %d l h f*\n", i0, j0);
            pdf_poly_left = -1;
        } else {
            buf_printf(pdf_cur, "%d %d l\n", i0, j0);
        }
        return;
    }
    case 21: { /* set color representation */
        int ci = nintf_(rbuf[0]);
        if (ci >= 0 && ci < PDF_MAXCOLORS) {
            pdf_r[ci] = rbuf[1];
            pdf_g[ci] = rbuf[2];
            pdf_b[ci] = rbuf[3];
        }
        return;
    }
    case 22: /* set line width */
        pdf_lw = rbuf[0];
        if (pdf_cur)
            buf_printf(pdf_cur, "%.4f w\n", 5.0f * pdf_lw);
        return;
    case 23: /* escape: append raw content-stream text */
        if (pdf_cur) {
            buf_append(pdf_cur, chr, (size_t)*lchr);
            buf_append(pdf_cur, "\n", 1);
        }
        return;
    case 24: { /* rectangle fill */
        int x0, y0, x1, y1;
        if (!pdf_cur)
            return;
        x0 = nintf_(rbuf[0]); y0 = nintf_(rbuf[1]);
        x1 = nintf_(rbuf[2]); y1 = nintf_(rbuf[3]);
        buf_printf(pdf_cur, "%d %d %d %d re f*\n", x0, y0,
                   x1 - x0, y1 - y0);
        return;
    }
    case 26: { /* image via inline image (ASCIIHex, RGB) */
        int n = nintf_(rbuf[0]);
        if (n == 0) {                   /* setup */
            pdf_img_w = nintf_(rbuf[1]);
            pdf_img_h = nintf_(rbuf[2]);
            pdf_img_m[0] = rbuf[7];
            pdf_img_m[1] = rbuf[8];
            pdf_img_m[2] = rbuf[9];
            pdf_img_m[3] = rbuf[10];
            pdf_img_m[4] = rbuf[11];
            pdf_img_m[5] = rbuf[12];
            free(pdf_img);
            pdf_img = malloc((size_t)pdf_img_w * (size_t)pdf_img_h * 3);
            pdf_img_cnt = 0;
            pdf_img_active = pdf_img != NULL;
            return;
        }
        if (n == -1) {                  /* terminate: emit inline image */
            float a, b, c, d, tx, ty, det;
            float n00, n01, n10, n11;
            float ca, cb, cc, cd, ce, cf;
            if (!pdf_img_active || !pdf_cur) {
                pdf_img_active = 0;
                return;
            }
            /* The PGPLOT image matrix maps USER (device) space to image
             * sample coordinates (PostScript image semantics): image
             * index = M * device, samples spanning [-0.5, w-0.5] x
             * [-0.5, h-0.5]. Invert it to place a PDF unit-square image
             * (row 0 at the square's top), with a vertical flip so that
             * data row 0 (j = j1, the bottom of the grid) ends up at
             * the bottom of the device region. */
            a = pdf_img_m[0]; b = pdf_img_m[1];
            c = pdf_img_m[2]; d = pdf_img_m[3];
            tx = pdf_img_m[4]; ty = pdf_img_m[5];
            det = a * d - b * c;
            if (det == 0.0f) {
                free(pdf_img);
                pdf_img = NULL;
                pdf_img_active = 0;
                return;
            }
            n00 = d / det; n01 = -c / det;
            n10 = -b / det; n11 = a / det;
            /* Positive-scale placement; the vertical orientation is
             * handled by writing the rows in reverse order (some
             * readers mis-rasterise inline images under a negative
             * scale). PDF draws its first data row at the top of the
             * unit square, so feeding rows from j2 down to j1 puts
             * data row j1 at the bottom of the device region. */
            ca = n00 * (float)pdf_img_w;
            cb = n10 * (float)pdf_img_w;
            cc = n01 * (float)pdf_img_h;
            cd = n11 * (float)pdf_img_h;
            ce = -n00 * (0.5f + tx) - n01 * (0.5f + ty);
            cf = -n10 * (0.5f + tx) - n11 * (0.5f + ty);
            buf_printf(pdf_cur,
                "q %.6g %.6g %.6g %.6g %.6g %.6g cm\n",
                ca, cb, cc, cd, ce, cf);
            buf_printf(pdf_cur, "0 0 1 1 re W n\n");
            buf_printf(pdf_cur,
                "BI /W %d /H %d /BPC 8 /CS /RGB /F /AHx ID\n",
                pdf_img_w, pdf_img_h);
            {
                static const char hexd[] = "0123456789abcdef";
                char line[81];
                int p = 0;
                int row, col, k;
                for (row = pdf_img_h - 1; row >= 0; row--) {
                    for (col = 0; col < pdf_img_w; col++) {
                        int base = (row * pdf_img_w + col) * 3;
                        for (k = 0; k < 3; k++) {
                            unsigned char v = pdf_img[base + k];
                            line[p++] = hexd[v >> 4];
                            line[p++] = hexd[v & 15];
                            if (p >= 78) {
                                line[p++] = '\n';
                                buf_append(pdf_cur, line, (size_t)p);
                                p = 0;
                            }
                        }
                    }
                }
                if (p > 0)
                    buf_append(pdf_cur, line, (size_t)p);
            }
            buf_printf(pdf_cur, ">\nEI Q\n");
            free(pdf_img);
            pdf_img = NULL;
            pdf_img_active = 0;
            return;
        }
        if (!pdf_img_active)
            return;
        {
            int i;
            for (i = 0; i < n; i++) {
                int ci = nintf_(rbuf[i + 1]);
                if (ci < 0 || ci >= PDF_MAXCOLORS)
                    ci = 0;
                if (pdf_img_cnt + 3 > pdf_img_w * pdf_img_h * 3)
                    break;
                pdf_img[pdf_img_cnt++] =
                    (unsigned char)(pdf_r[ci] * 255.0f + 0.5f);
                pdf_img[pdf_img_cnt++] =
                    (unsigned char)(pdf_g[ci] * 255.0f + 0.5f);
                pdf_img[pdf_img_cnt++] =
                    (unsigned char)(pdf_b[ci] * 255.0f + 0.5f);
            }
        }
        return;
    }
    case 29: { /* query color representation */
        int ci = nintf_(rbuf[0]);
        if (ci < 0 || ci >= PDF_MAXCOLORS)
            ci = 0;
        rbuf[1] = pdf_r[ci];
        rbuf[2] = pdf_g[ci];
        rbuf[3] = pdf_b[ci];
        *nbuf = 4;
        return;
    }
    case 31: { /* native text: draw one glyph, return its advance */
        int fi = nintf_(rbuf[4]);
        int code = nintf_(rbuf[5]);
        const pg_corefont *cf;
        float size, rad, ca, sa;
        char esc[4];
        int el = 0;
        *nbuf = 0;
        if (fi < 1 || fi > 4 || code < 32 || code > 126)
            return;
        if (rbuf[3] <= 0.0f)
            return;
        cf = PG_COREFONT(fi);
        size = rbuf[3] / ((float)cf->cap_height / 1000.0f);
        rad = rbuf[2] * (float)(3.14159265359 / 180.0);
        ca = cosf(rad);
        sa = sinf(rad);
        if (rbuf[6] == 0.0f) {
            if (!pdf_cur)
                return;
            pdf_fontsused |= 1 << fi;
            if (code == '(' || code == ')' || code == '\\')
                esc[el++] = '\\';
            esc[el++] = (char)code;
            esc[el] = '\0';
            buf_printf(pdf_cur,
                       "BT /F%d %.4f Tf %.6f %.6f %.6f %.6f %.2f %.2f Tm "
                       "(%s) Tj ET\n",
                       fi, size, ca, sa, -sa, ca, rbuf[0], rbuf[1], esc);
        } else {
            rbuf[1] = (float)cf->ascender / 1000.0f * size;
            rbuf[2] = (float)cf->descender / 1000.0f * size;
        }
        rbuf[0] = (float)cf->width[code - 32] / 1000.0f * size;
        *nbuf = 1;
        return;
    }
    default:
        *nbuf = -1;
        return;
    }
}
