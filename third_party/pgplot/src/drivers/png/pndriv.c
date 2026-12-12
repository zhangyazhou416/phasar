/* pndriv.c -- PGPLOT PNG driver (port of drivers/pndriv.c).
 *
 * Supports /PNG (opaque background) and /TPNG (transparent background)
 * via the MODE parameter. Default file name: pgplot.png. Default
 * dimensions: 1700x1360 logical pixels (env PGPLOT_PNG_WIDTH/HEIGHT).
 * Multiple concurrent devices supported; each page after the first
 * goes to filename_N.
 *
 * Resolution model: the reported dpi scales with the requested width
 * (dpi = 170 * width/1700), so the plot's physical width stays 10
 * inches whatever the pixel dimensions -- the defaults are the
 * original 850x680@85dpi layout with twice the pixels.
 *
 * Rendering (default): an analytic-coverage anti-aliasing engine, in
 * the spirit of rasterizers like Agg.  The device keeps a
 * premultiplied RGBA buffer at the logical size and rasterizes every
 * primitive with per-pixel coverage: a stroke is the exact segment
 * swept by the current line width, with alpha = clamp(halfwidth + 0.5
 * - distance, 0, 1) per pixel (256 coverage levels, sub-pixel widths
 * supported).  The driver advertises native thick lines (capability
 * 'T', opcode 22) so it receives real widths instead of parallel
 * strokes.  /PNG output is 8-bit RGB; /TPNG output is RGBA with alpha
 * from ink coverage (index 0 is the background: painting it erases).
 *
 * Native text: when built against FreeType the engine also advertises
 * outline text (capability 'T' at position 12, opcode 31) and
 * rasterizes glyph bitmaps from system TrueType fonts -- DejaVu by
 * default (fc-match, with static path fallbacks; PGPLOT_PNG_TTF
 * overrides the file for all four PGPLOT fonts).  Glyphs outside the
 * plain-ASCII native contract (PGPLOT escape markup, greek symbols)
 * keep their Hershey strokes; if FreeType is absent at build time or
 * no font is found at run time, all text falls back to Hershey
 * strokes automatically.
 *
 * Legacy mode: PGPLOT_PNG_AA=0 or 1 restores the original 8-bit
 * indexed-palette renderer byte-for-byte (no anti-aliasing, Hershey
 * strokes, thick lines as parallel strokes).
 */
/* popen/pclose are POSIX, hidden by glibc under strict -std=c11. */
#define _POSIX_C_SOURCE 200809L

#include "pgplot/pgplot_config.h"

/* The whole driver needs libpng.  When the configure probe did not
 * find it, the file compiles to an empty translation unit and
 * registry.c drops the /PNG and /TPNG entries. */
#if PGPLOT_WITH_PNG

#include "pgprot.h"
#include "pgstr.h"
#include "pgplot/driver.h"
#include "raster_aa.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <png.h>

#ifdef PN_HAVE_FREETYPE
#include "text_ft.h"
#endif

#define PN_TRANS_OFF 1
#define PN_TRANS_ON  2
#define PN_DEFAULT_WIDTH  1700
#define PN_DEFAULT_HEIGHT 1360
#define PN_BASE_WIDTH  1700     /* width at which the base dpi applies */
#define PN_BASE_DPI    170.0f   /* logical dpi at PN_BASE_WIDTH */
#define PN_NCOLORS 256
#define PN_CAPABILITIES_AA      "HNNATRPNYNNT"
#define PN_CAPABILITIES_LEGACY  "HNNNNRPNYN"
#define PN_DEFAULT_FILENAME "pgplot.png"
#define PN_IDENT_BASIC  "PGPLOT /png"
#define PN_IDENT_TRANS  "PGPLOT /tpng"
#define PN_NAME_BASIC   "PNG (Portable Network Graphics file)"
#define PN_NAME_TRANS   "TPNG (Portable Network Graphics file - transparent background)"

typedef unsigned char pn_color_comp;
typedef unsigned char pn_color_idx;

static const pn_color_comp pn_base_colors[] = {
      0,   0,   0,  255, 255, 255,  255,   0,   0,    0, 255,   0,
      0,   0, 255,    0, 255, 255,  255,   0, 255,  255, 255,   0,
    255, 128,   0,  128, 255,   0,    0, 255, 128,    0, 128, 255,
    128,   0, 255,  255,   0, 128,   85,  85,  85,  170, 170, 170
};

typedef struct pn_device {
    int w, h;
    long npix;
    int error;
    int aa;                 /* 1 = analytic RGBA engine, 0 = legacy */
    int lw_units;           /* PGPLOT line width (units of 0.005 in) */
    pnr_ctx rc;             /* premultiplied RGBA buffer + palette */
    pn_color_idx *pixmap;   /* color indices, legacy mode */
    int npages;
    char *filename;
    int devnum;
    int pn_npts;            /* polygon fill: vertices expected/received */
    int pn_ptgot;           /* polygon fill: vertices received so far */
    float *pn_vx, *pn_vy;   /* polygon fill: accumulated vertices */
} pn_device;

static pn_device **pn_devices;
static int pn_nallocated;
static int pn_active;
static int pn_firsttime = 1;
static pn_color_comp pn_default_ctable[PN_NCOLORS * 3];
static int pn_default_aa;

#define PN_DEV (pn_devices[pn_active])

#define PN_ALLOC_INC 128

static const char *pn_ident(void)
{
    return "PGPLOT /png";
}

static void pn_init_default_ctable(void)
{
    static const pn_color_comp half[3] = { 128, 128, 128 };
    int i;
    memcpy(pn_default_ctable, pn_base_colors, 3 * 16);
    for (i = 16; i < PN_NCOLORS; i++)
        memcpy(pn_default_ctable + i * 3, half, 3);
}

static void pn_init_all(void)
{
    const char *s = getenv("PGPLOT_PNG_AA");
    pn_devices = NULL;
    pn_nallocated = 0;
    pn_active = -1;
    pn_default_aa = 1;
    if (s != NULL && atoi(s) <= 1)
        pn_default_aa = 0;
}

/* Logical surface size from the environment.  NOTE: the original had
 * a bug: width_string = "DEFAULT_WIDTH" (a string literal) instead of
 * the numeric default. Our port fixes that. */
static void pn_env_size(int *w, int *h)
{
    const char *ws = getenv("PGPLOT_PNG_WIDTH");
    const char *hs = getenv("PGPLOT_PNG_HEIGHT");
    *w = PN_DEFAULT_WIDTH;
    *h = PN_DEFAULT_HEIGHT;
    if (ws) {
        int v = atoi(ws);
        if (v > 0) *w = v;
    }
    if (hs) {
        int v = atoi(hs);
        if (v > 0) *h = v;
    }
}

static void pn_get_crep(pn_device *dev, int idx, pn_color_comp *r,
                        pn_color_comp *g, pn_color_comp *b)
{
    *r = dev->rc.ctable[idx * 3 + 0];
    *g = dev->rc.ctable[idx * 3 + 1];
    *b = dev->rc.ctable[idx * 3 + 2];
}

static void pn_swap(int *a, int *b) { int t = *a; *a = *b; *b = t; }

/* ---- legacy indexed renderer (PGPLOT_PNG_AA=0/1) ---- */

static void pn_set_pixel(pn_device *dev, int x, int y, pn_color_idx idx)
{
    if (x < 0 || x >= dev->w || y < 0 || y >= dev->h)
        return;
    dev->pixmap[y * dev->w + x] = idx;
}

static void pn_fill_rect(pn_device *dev, int x1, int y1, int x2, int y2,
                         pn_color_idx idx)
{
    int y;
    if (dev->error) return;
    if (x2 < x1 && y2 < y1) { pn_swap(&x1, &x2); pn_swap(&y1, &y2); }
    else if (y2 < y1) pn_swap(&y1, &y2);
    else if (x2 < x1) pn_swap(&x1, &x2);
    /* Clamp to the pixmap. */
    if (x1 < 0) x1 = 0;
    if (x2 >= dev->w) x2 = dev->w - 1;
    if (y1 < 0) y1 = 0;
    if (y2 >= dev->h) y2 = dev->h - 1;
    if (x1 > x2 || y1 > y2)
        return;
    for (y = y1; y <= y2; y++)
        memset(&dev->pixmap[y * dev->w + x1], idx,
               (size_t)(x2 - x1 + 1));
}

static void pn_draw_line(pn_device *dev, int x1, int y1, int x2, int y2,
                         pn_color_idx idx)
{
    int x, y;
    float rate;
    if (dev->error) return;
    if (x1 == x2 || y1 == y2) {
        pn_fill_rect(dev, x1, y1, x2, y2, idx);
        return;
    }
    if (abs(y2 - y1) > abs(x2 - x1)) {
        if (y1 > y2) { pn_swap(&x1, &x2); pn_swap(&y1, &y2); }
        rate = (x2 - x1) / (float)(y2 - y1);
        for (y = y1; y < y2; y++) {
            x = x1 + (int)((y - y1) * rate);
            pn_set_pixel(dev, x, y, idx);
        }
    } else {
        if (x1 > x2) { pn_swap(&x1, &x2); pn_swap(&y1, &y2); }
        rate = (y2 - y1) / (float)(x2 - x1);
        for (x = x1; x < x2; x++) {
            y = y1 + (int)((x - x1) * rate);
            pn_set_pixel(dev, x, y, idx);
        }
    }
}



static void pn_start_plot(pn_device *dev, int w, int h)
{
    dev->w = w;
    dev->h = h;
    dev->npix = dev->w * dev->h;
    if (dev->aa) {
        /* Engine clears to color 0 / transparent; dpi drives the pen
         * width in pnr_set_lw_units. */
        dev->rc.dpi = PN_BASE_DPI * ((float)w / (float)PN_BASE_WIDTH);
        /* High-quality path: composite in linear light (gamma) and,
         * when requested, rasterise with supersampling and resample by
         * Lanczos-3 on output.  Supersampling is opt-in because it
         * costs ~ss^2 in raster time: PGPLOT_PNG_SUPERSAMPLE=2 is the
         * usual high-quality setting (1 = off, up to 4).
         * PGPLOT_PNG_GAMMA overrides the 2.2 default. */
        {
            char tmp[16];
            int lv;
            dev->rc.ss = 1;
            grgenv_("PNG_SUPERSAMPLE", tmp, &lv, 16, (int)sizeof(tmp));
            if (lv > 0) {
                int v = atoi(tmp);
                if (v >= 1 && v <= 4)
                    dev->rc.ss = v;
            }
            dev->rc.gamma_on = 1;
            dev->rc.gamma = 2.2f;
            grgenv_("PNG_GAMMA", tmp, &lv, 10, (int)sizeof(tmp));
            if (lv > 0) {
                float g = (float)atof(tmp);
                if (g >= 0.5f && g <= 4.0f)
                    dev->rc.gamma = g;
            }
        }
        if (!pnr_set_size(&dev->rc, w, h)) {
            fprintf(stderr, "%s: out of memory\n", pn_ident());
            dev->error = 1;
            return;
        }
        pnr_set_lw_units(&dev->rc, dev->lw_units);
    } else {
        dev->pixmap = malloc(dev->npix);
        if (!dev->pixmap) {
            fprintf(stderr, "%s: out of memory\n", pn_ident());
            dev->error = 1;
            return;
        }
        pn_fill_rect(dev, 0, 0, dev->w - 1, dev->h - 1, 0);
    }
    dev->npages++;
}

static void pn_write_file(pn_device *dev);

static void pn_end_plot(pn_device *dev)
{
    if (dev->error) return;
    pn_write_file(dev);
    pnr_free(&dev->rc);
    free(dev->pixmap);
    dev->pixmap = NULL;
}

static void pn_write_file(pn_device *dev)
{
    int i;
    char *filename;
    FILE *fp;
    png_structp png_ptr;
    png_infop info_ptr;
    png_color colors[PN_NCOLORS];
    pn_color_comp r, g, b;
    const int extra = 16;

    if (dev->error) return;
    for (i = 0; i < PN_NCOLORS; i++) {
        pn_get_crep(dev, i, &r, &g, &b);
        colors[i].red = r;
        colors[i].green = g;
        colors[i].blue = b;
    }
    filename = malloc(strlen(dev->filename) + extra + 1);
    if (!filename) { dev->error = 1; return; }
    strcpy(filename, dev->filename);
    if (strcmp("-", filename) != 0 && dev->npages > 1)
        sprintf(filename, "%s_%d", dev->filename, dev->npages);

    if (strcmp("-", filename) != 0) {
        if (!(fp = fopen(filename, "wb"))) {
            dev->error = 1;
            free(filename);
            return;
        }
    } else {
        fp = stdout;
    }

    png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr || setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_write_struct(&png_ptr, info_ptr ? &info_ptr : NULL);
        dev->error = 1;
        if (fp != stdout) fclose(fp);
        free(filename);
        return;
    }
    png_init_io(png_ptr, fp);
    {
        png_text text[1];
        text[0].key = "Software";
        text[0].text = "PGPLOT Graphics Subroutine Library";
        text[0].text_length = strlen(text[0].text);
        text[0].compression = PNG_TEXT_COMPRESSION_NONE;
        png_set_text(png_ptr, info_ptr, text, 1);
    }
    if (!dev->aa) {
        png_set_IHDR(png_ptr, info_ptr, dev->w, dev->h, 8,
                     PNG_COLOR_TYPE_PALETTE, PNG_INTERLACE_NONE,
                     PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
        png_set_PLTE(png_ptr, info_ptr, colors, PN_NCOLORS);
        if (dev->rc.trans) {
            png_byte bg_idx = 0;
            png_set_tRNS(png_ptr, info_ptr, &bg_idx, 1, NULL);
        }
        png_write_info(png_ptr, info_ptr);
        for (i = dev->h - 1; i >= 0; i--)
            png_write_row(png_ptr, &dev->pixmap[i * dev->w]);
    } else {
        unsigned char *row = malloc((size_t)dev->w * 4);
        int x, y;
        if (!row) {
            png_destroy_write_struct(&png_ptr, &info_ptr);
            dev->error = 1;
            if (fp != stdout) fclose(fp);
            free(filename);
            return;
        }
        png_set_IHDR(png_ptr, info_ptr, dev->w, dev->h, 8,
                     dev->rc.trans ? PNG_COLOR_TYPE_RGBA : PNG_COLOR_TYPE_RGB,
                     PNG_INTERLACE_NONE,
                     PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
        png_write_info(png_ptr, info_ptr);
        {
            const unsigned char *pix = pnr_output(&dev->rc);
            if (pix == NULL) {
                png_destroy_write_struct(&png_ptr, &info_ptr);
                dev->error = 1;
                if (fp != stdout) fclose(fp);
                free(filename);
                return;
            }
        for (y = dev->h - 1; y >= 0; y--) {
            const unsigned char *src = &pix[(size_t)y * dev->w * 4];
            unsigned char *p = row;
            for (x = 0; x < dev->w; x++) {
                if (dev->rc.trans) {
                    /* PNG stores straight (non-premultiplied) alpha. */
                    unsigned a = src[3];
                    if (a == 0) {
                        *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
                    } else {
                        *p++ = (unsigned char)((src[0] * 255u + a / 2) / a);
                        *p++ = (unsigned char)((src[1] * 255u + a / 2) / a);
                        *p++ = (unsigned char)((src[2] * 255u + a / 2) / a);
                        *p++ = (unsigned char)a;
                    }
                } else {
                    *p++ = src[0];
                    *p++ = src[1];
                    *p++ = src[2];
                }
                src += 4;
            }
            png_write_row(png_ptr, row);
        }
        }
        free(row);
    }
    png_write_end(png_ptr, info_ptr);
    png_destroy_write_struct(&png_ptr, &info_ptr);
    if (fp != stdout) fclose(fp);
    free(filename);
}

void pndriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    int i;
    const char *name;
    pn_device *dev;

    if (pn_firsttime) {
        pn_init_default_ctable();
        pn_init_all();
        pn_firsttime = 0;
    }

    switch (*ifunc) {
    case 1: /* Device name */
        if (*mode & PN_TRANS_ON)
            name = PN_NAME_TRANS;
        else
            name = PN_NAME_BASIC;
        pgstr_assign(chr, chr_cap, name, (int)strlen(name));
        *lchr = (int)strlen(name);
        return;

    case 2:
        rbuf[0] = 0; rbuf[1] = -1; rbuf[2] = 0; rbuf[3] = -1;
        rbuf[4] = 0; rbuf[5] = 255;
        *nbuf = 6;
        return;

    case 3: {
        /* Resolution: dpi scales with the requested width so the
         * physical width stays PN_BASE_WIDTH/PN_BASE_DPI inches. */
        int w, h;
        float dpi;
        pn_env_size(&w, &h);
        dpi = PN_BASE_DPI * ((float)w / (float)PN_BASE_WIDTH);
        rbuf[0] = dpi; rbuf[1] = dpi; rbuf[2] = 1.0f;
        *nbuf = 3;
        return;
    }

    case 4:
        name = pn_default_aa ? PN_CAPABILITIES_AA : PN_CAPABILITIES_LEGACY;
        pgstr_assign(chr, chr_cap, name, (int)strlen(name));
        *lchr = (int)strlen(name);
        return;

    case 5:
        pgstr_assign(chr, chr_cap, PN_DEFAULT_FILENAME,
                     (int)strlen(PN_DEFAULT_FILENAME));
        *lchr = (int)strlen(PN_DEFAULT_FILENAME);
        return;

    case 6: {
        int w, h;
        pn_env_size(&w, &h);
        rbuf[0] = 0.0f;
        rbuf[1] = (float)(w - 1);
        rbuf[2] = 0.0f;
        rbuf[3] = (float)(h - 1);
        *nbuf = 4;
        return;
    }

    case 7:
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;

    case 8:
        pn_active = (int)rbuf[1];
        return;

    case 9: { /* Open device */
        int devnum = -1;
        pn_device *dev;
        for (i = 0; i < pn_nallocated; i++) {
            if (pn_devices[i] == NULL) { devnum = i; break; }
        }
        if (devnum < 0)
            devnum = pn_nallocated;
        if (devnum >= pn_nallocated) {
            pn_device **tmp = realloc(pn_devices,
                sizeof(pn_device *) * (pn_nallocated + PN_ALLOC_INC));
            if (!tmp) return;
            pn_devices = tmp;
            for (i = pn_nallocated; i < pn_nallocated + PN_ALLOC_INC; i++)
                pn_devices[i] = NULL;
            pn_nallocated += PN_ALLOC_INC;
        }
        dev = calloc(1, sizeof(pn_device));
        if (!dev) return;
        pn_devices[devnum] = dev;
        dev->filename = malloc(*lchr + 1);
        if (!dev->filename) { free(dev); pn_devices[devnum] = NULL; return; }
        memcpy(dev->filename, chr, (size_t)*lchr);
        dev->filename[*lchr] = '\0';
        pn_active = devnum;
        memcpy(dev->rc.ctable, pn_default_ctable, 3 * PN_NCOLORS);
        dev->devnum = devnum;
        dev->npages = 0;
        dev->error = 0;
        dev->rc.px = NULL;
        dev->pixmap = NULL;
        dev->rc.trans = (*mode & PN_TRANS_ON) ? 1 : 0;
        dev->rc.cindex = 0;
        dev->rc.dpi = PN_BASE_DPI;
        dev->aa = pn_default_aa;
        dev->lw_units = 1;
        dev->rc.lw_px = 0.005f * PN_BASE_DPI;
        dev->pn_npts = 0;
        dev->pn_ptgot = 0;
        dev->pn_vx = NULL;
        dev->pn_vy = NULL;
        rbuf[0] = (float)devnum;
        rbuf[1] = 1.0f;
        *nbuf = 2;
        return;
    }

    case 10: { /* Close device */
        pn_device *dev = PN_DEV;
        int devnum = dev->devnum;
        free(dev->filename);
        free(dev->pn_vx);
        free(dev->pn_vy);
        free(dev);
        pn_devices[devnum] = NULL;
        if (pn_active == devnum)
            pn_active = -1;
        return;
    }

    case 11: /* Begin picture */
        pn_start_plot(PN_DEV, (int)rbuf[0] + 1, (int)rbuf[1] + 1);
        return;

    case 12: /* Draw line */
        dev = PN_DEV;
        if (dev->aa)
            pnr_stroke(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        else
            pn_draw_line(dev, (int)rbuf[0], (int)rbuf[1],
                         (int)rbuf[2], (int)rbuf[3],
                         (pn_color_idx)dev->rc.cindex);
        return;

    case 13: { /* Draw dot */
        dev = PN_DEV;
        if (!dev->error && dev->aa)
            pnr_dot(&dev->rc, rbuf[0], rbuf[1]);
        else if (!dev->error)
            pn_set_pixel(dev, (int)rbuf[0], (int)rbuf[1],
                         (pn_color_idx)dev->rc.cindex);
        return;
    }

    case 14: /* End picture */
        pn_end_plot(PN_DEV);
        return;

    case 15: /* Set color index */
        pnr_set_index(&PN_DEV->rc, (int)rbuf[0]);
        return;

    case 16: /* Flush */
    case 18: /* Erase alpha */
    case 23: /* Escape */
        return;

    case 20: { /* Polygon fill (capability 'A'); GRFA contract */
        dev = PN_DEV;
        if (!dev->aa)
            return;
        if (dev->pn_npts == 0) {
            int nv = (int)(rbuf[0] + 0.5f);
            if (nv < 3)
                return;
            {
                float *vx = realloc(dev->pn_vx, sizeof(float) * (size_t)nv);
                float *vy = realloc(dev->pn_vy, sizeof(float) * (size_t)nv);
                if (!vx || !vy) {
                    free(vx);
                    free(vy);
                    return;
                }
                dev->pn_vx = vx;
                dev->pn_vy = vy;
            }
            dev->pn_npts = nv;
            return;
        }
        dev->pn_vx[dev->pn_ptgot] = rbuf[0];
        dev->pn_vy[dev->pn_ptgot] = rbuf[1];
        dev->pn_ptgot++;
        if (dev->pn_ptgot >= dev->pn_npts) {
            pnr_fill_polygon(&dev->rc, dev->pn_npts,
                             dev->pn_vx, dev->pn_vy);
            dev->pn_npts = 0;
            dev->pn_ptgot = 0;
        }
        return;
    }

    case 21: /* Set color representation */
        pnr_set_crep(&PN_DEV->rc, (int)rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        return;

    case 22: /* Set line width (native; capability 'T') */
        dev = PN_DEV;
        if (dev->aa) {
            int units = (int)(rbuf[0] + 0.5f);
            if (units < 1)
                units = 1;
            dev->lw_units = units;
            pnr_set_lw_units(&dev->rc, units);
        }
        return;

    case 24: /* Rectangle fill */
        dev = PN_DEV;
        if (dev->aa)
            pnr_fill_rect(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        else
            pn_fill_rect(dev, (int)rbuf[0], (int)rbuf[1],
                         (int)rbuf[2], (int)rbuf[3],
                         (pn_color_idx)dev->rc.cindex);
        return;

    case 26: { /* Line of pixels */
        int x = (int)rbuf[0], y = (int)rbuf[1];
        dev = PN_DEV;
        for (i = 0; i < *nbuf - 2; i++) {
            if (dev->aa)
                pnr_put_pixel(&dev->rc, x + i, y, (int)rbuf[i + 2]);
            else
                pn_set_pixel(dev, x + i, y, (pn_color_idx)rbuf[i + 2]);
        }
        return;
    }

    case 29: { /* Query color representation */
        pn_color_comp r, g, b;
        pn_get_crep(PN_DEV, (int)rbuf[0], &r, &g, &b);
        rbuf[1] = r / 255.0f;
        rbuf[2] = g / 255.0f;
        rbuf[3] = b / 255.0f;
        *nbuf = 4;
        return;
    }

    case 31: { /* Native text: draw one glyph, return its advance. */
#ifdef PN_HAVE_FREETYPE
        dev = PN_DEV;
        *nbuf = 0;
        if (!dev->aa)
            return;
        if (rbuf[6] != 0.0f) {
            float adv, asc, desc;
            if (!pgt_ft_glyph_metrics(nintf_(rbuf[4]),
                                       (unsigned long)nintf_(rbuf[5]),
                                      rbuf[3], &adv, &asc, &desc))
                return;
            rbuf[0] = adv;
            rbuf[1] = asc;
            rbuf[2] = desc;
            *nbuf = 1;
            return;
        }
        {
            float adv = pgt_ft_draw_glyph(&dev->rc, nintf_(rbuf[4]),
                                          (unsigned long)nintf_(rbuf[5]),
                                          rbuf[0], rbuf[1], rbuf[2],
                                          rbuf[3]);
            if (adv <= 0.0f)
                return;
            rbuf[0] = adv;
            *nbuf = 1;
            return;
        }
#else
        (void)rbuf;
        (void)nbuf;
        *nbuf = 0;
#endif
        return;
    }

    default:
        fprintf(stderr, "%s: unhandled opcode = %d\n", pn_ident(), *ifunc);
        *nbuf = -1;
    }
}

#endif /* PGPLOT_WITH_PNG */
