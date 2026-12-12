/*
 * raster_aa.h -- shared analytic raster engine for the raster/window
 * drivers (PNG, PPM, SDL, XW).
 *
 * Coordinates are PGPLOT device coordinates (y up; an integer
 * coordinate addresses a pixel).  The engine keeps an internal
 * premultiplied-RGBA buffer, row 0 at the bottom.
 *
 * Quality features (all per-context):
 *   - gamma-correct blending: coverage is composited in linear light
 *     (PNR_GAMMA, default 2.2) instead of on encoded sRGB bytes;
 *   - supersampling: with c->ss > 1 the geometry is rasterised at
 *     ss x ss subpixel resolution and pnr_output() resamples the
 *     internal buffer to the device size with a separable Lanczos-3
 *     filter;
 *   - subpixel geometry: strokes, fills and polygons evaluate
 *     coverage at the (sub)pixel centre in floating point.
 *
 * With ss = 1 and gamma disabled this is the original engine, so the
 * legacy paletted paths and the default output are unaffected.
 */
#ifndef PGPLOT_RASTER_AA_H
#define PGPLOT_RASTER_AA_H

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PNR_NC 256
#define PNR_FILL_SUB 8
#define PNR_GAMMA 2.2f

typedef struct {
    int w, h;                   /* device size */
    unsigned char *px;          /* internal buffer, (w*ss) x (h*ss) */
    unsigned char *out;         /* downsampled w x h buffer (lazy) */
    unsigned char ctable[PNR_NC * 3];
    int cindex;
    int trans;                  /* index 0 paints transparency */
    float dpi;
    float lw_px;
    int ss;                     /* supersampling factor, >= 1 */
    int iw, ih;                 /* internal buffer size */
    int gamma_on;               /* composite in linear light */
    float gamma;
    unsigned char lin[256];     /* sRGB byte -> linear 0..255 */
    unsigned char enc[256];     /* linear 0..255 -> sRGB byte */
} pnr_ctx;

static inline int pnr_ss(pnr_ctx *c)
{
    return c->ss > 1 ? c->ss : 1;
}

static inline void pnr_build_tables(pnr_ctx *c)
{
    int i;
    if (c->gamma < 0.1f)
        c->gamma = PNR_GAMMA;
    for (i = 0; i < 256; i++) {
        double v = (double)i / 255.0;
        double lo = pow(v, (double)c->gamma) * 255.0;
        double hi = pow(v, 1.0 / (double)c->gamma) * 255.0;
        c->lin[i] = (unsigned char)(lo + 0.5);
        c->enc[i] = (unsigned char)(hi + 0.5);
    }
}

/* Blend one internal pixel with 0..255 coverage.  rgb == NULL erases
 * toward transparent (premultiplied). */
static inline void pnr_blend_internal(pnr_ctx *c, int ix, int iy,
                                      const unsigned char *rgb, int cov)
{
    unsigned char *p;
    int ia = 255 - cov;

    if (c->px == NULL || ix < 0 || iy < 0 || ix >= c->iw || iy >= c->ih)
        return;
    p = &c->px[((size_t)iy * (size_t)c->iw + (size_t)ix) * 4];
    if (rgb == NULL) {
        p[0] = (unsigned char)((p[0] * ia + 127) / 255);
        p[1] = (unsigned char)((p[1] * ia + 127) / 255);
        p[2] = (unsigned char)((p[2] * ia + 127) / 255);
        p[3] = (unsigned char)((p[3] * ia + 127) / 255);
        return;
    }
    if (c->gamma_on) {
        int r = (c->lin[rgb[0]] * cov + c->lin[p[0]] * ia + 127) / 255;
        int g = (c->lin[rgb[1]] * cov + c->lin[p[1]] * ia + 127) / 255;
        int b = (c->lin[rgb[2]] * cov + c->lin[p[2]] * ia + 127) / 255;
        p[0] = c->enc[r < 0 ? 0 : (r > 255 ? 255 : r)];
        p[1] = c->enc[g < 0 ? 0 : (g > 255 ? 255 : g)];
        p[2] = c->enc[b < 0 ? 0 : (b > 255 ? 255 : b)];
    } else {
        p[0] = (unsigned char)((rgb[0] * cov + p[0] * ia + 127) / 255);
        p[1] = (unsigned char)((rgb[1] * cov + p[1] * ia + 127) / 255);
        p[2] = (unsigned char)((rgb[2] * cov + p[2] * ia + 127) / 255);
    }
    p[3] = (unsigned char)((255 * cov + p[3] * ia + 127) / 255);
}

/* Device-pixel blend used by the FreeType text path: the glyph bitmap
 * is produced at device resolution, so its coverage is replicated over
 * the ss x ss subpixels. */
static inline void pnr_blend_px(pnr_ctx *c, int x, int y,
                                const unsigned char *rgb, int cov)
{
    int ss = pnr_ss(c), sx, sy;
    if (c->px == NULL || x < 0 || y < 0 || x >= c->w || y >= c->h)
        return;
    for (sy = 0; sy < ss; sy++)
        for (sx = 0; sx < ss; sx++)
            pnr_blend_internal(c, x * ss + sx, y * ss + sy, rgb, cov);
}

static const unsigned char *pnr_ink(pnr_ctx *c, int idx)
{
    return (c->trans && idx == 0) ? NULL : &c->ctable[idx * 3];
}

static inline void pnr_set_gamma(pnr_ctx *c, int on, float gamma)
{
    c->gamma_on = on;
    c->gamma = gamma;
    pnr_build_tables(c);
}

/* Allocate the internal buffer and clear it: opaque color 0, or fully
 * transparent when trans is set.  Returns 0 on allocation failure. */
static inline int pnr_set_size(pnr_ctx *c, int w, int h)
{
    int ss = pnr_ss(c);
    int x, y;

    c->w = w;
    c->h = h;
    c->iw = w * ss;
    c->ih = h * ss;
    free(c->out);
    c->out = NULL;
    free(c->px);
    c->px = malloc((size_t)c->iw * (size_t)c->ih * 4);
    if (c->px == NULL) {
        c->iw = c->ih = 0;
        return 0;
    }
    /* Gamma-correct compositing is the engine default; a caller that
     * wants the legacy encoded-space blend sets gamma_on = 0. */
    if (c->gamma == 0.0f) {
        c->gamma = PNR_GAMMA;
        c->gamma_on = 1;
    }
    pnr_build_tables(c);
    if (c->trans) {
        memset(c->px, 0, (size_t)c->iw * (size_t)c->ih * 4);
    } else {
        for (y = 0; y < c->ih; y++)
            for (x = 0; x < c->iw; x++) {
                unsigned char *p =
                    &c->px[((size_t)y * (size_t)c->iw + (size_t)x) * 4];
                p[0] = c->ctable[0];
                p[1] = c->ctable[1];
                p[2] = c->ctable[2];
                p[3] = 255;
            }
    }
    return 1;
}

static inline void pnr_free(pnr_ctx *c)
{
    free(c->px);
    free(c->out);
    c->px = NULL;
    c->out = NULL;
}

static inline void pnr_set_crep(pnr_ctx *c, int i, float r, float g,
                                float b)
{
    if (i < 0 || i >= PNR_NC)
        return;
    c->ctable[i * 3 + 0] = (unsigned char)(r * 255.0f);
    c->ctable[i * 3 + 1] = (unsigned char)(g * 255.0f);
    c->ctable[i * 3 + 2] = (unsigned char)(b * 255.0f);
}

static inline void pnr_set_index(pnr_ctx *c, int i)
{
    if (i >= 0 && i < PNR_NC)
        c->cindex = i;
}

/* Line width in PGPLOT units (0.005 in each) at the context dpi. */
static inline void pnr_set_lw_units(pnr_ctx *c, int units)
{
    if (units < 1)
        units = 1;
    c->lw_px = 0.005f * c->dpi * (float)units;
}

/* Stroke: the band swept by a pen of the given half-width along the
 * segment; a zero-length segment is a round dot.  Device coords. */
static inline void pnr_stroke_h(pnr_ctx *c, float x0, float y0,
                                float x1, float y1, float halfw)
{
    const unsigned char *rgb = pnr_ink(c, c->cindex);
    float minx, miny, maxx, maxy, dx, dy, lensq;
    int xa, xb, ya, yb, px, py;
    int ss = pnr_ss(c);

    if (c->px == NULL || halfw <= 0.0f)
        return;
    /* Subpixel geometry: rasterise in internal-buffer coordinates. */
    x0 = x0 * (float)ss;
    y0 = y0 * (float)ss;
    x1 = x1 * (float)ss;
    y1 = y1 * (float)ss;
    halfw *= (float)ss;
    x0 += 0.5f;
    y0 += 0.5f;
    x1 += 0.5f;
    y1 += 0.5f;
    minx = (x0 < x1 ? x0 : x1) - halfw - 1.0f;
    maxx = (x0 < x1 ? x1 : x0) + halfw + 1.0f;
    miny = (y0 < y1 ? y0 : y1) - halfw - 1.0f;
    maxy = (y0 < y1 ? y1 : y0) + halfw + 1.0f;
    xa = (int)floorf(minx);
    xb = (int)ceilf(maxx);
    ya = (int)floorf(miny);
    yb = (int)ceilf(maxy);
    if (xa < 0) xa = 0;
    if (ya < 0) ya = 0;
    if (xb > c->iw - 1) xb = c->iw - 1;
    if (yb > c->ih - 1) yb = c->ih - 1;

    dx = x1 - x0;
    dy = y1 - y0;
    lensq = dx * dx + dy * dy;
    for (py = ya; py <= yb; py++) {
        float cy = py + 0.5f;
        for (px = xa; px <= xb; px++) {
            float cx = px + 0.5f;
            float t = lensq > 0.0f
                ? ((cx - x0) * dx + (cy - y0) * dy) / lensq : 0.0f;
            float ddx, ddy, d, cov;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            ddx = cx - (x0 + t * dx);
            ddy = cy - (y0 + t * dy);
            d = sqrtf(ddx * ddx + ddy * ddy);
            cov = halfw + 0.5f - d;
            if (cov <= 0.0f)
                continue;
            if (cov > 1.0f)
                cov = 1.0f;
            pnr_blend_internal(c, px, py, rgb,
                               (int)(cov * 255.0f + 0.5f));
        }
    }
}

/* Line stroke with the context's current pen width. */
static inline void pnr_stroke(pnr_ctx *c, float x0, float y0,
                              float x1, float y1)
{
    pnr_stroke_h(c, x0, y0, x1, y1, c->lw_px * 0.5f);
}

/* Round dot of at least one pixel diameter (device coordinates). */
static inline void pnr_dot(pnr_ctx *c, float x, float y)
{
    float halfw = c->lw_px * 0.5f;
    if (halfw < 0.5f)
        halfw = 0.5f;
    pnr_stroke_h(c, x, y, x, y, halfw);
}

/* Rectangle fill with exact area coverage (Agg-style fractional
 * edges): each pixel receives the overlap area of the rectangle with
 * that pixel, so non-integer edges are anti-aliased instead of being
 * snapped to the pixel grid. */
static inline void pnr_fill_rect(pnr_ctx *c, float fx1, float fy1,
                                 float fx2, float fy2)
{
    int ss = pnr_ss(c);
    float x1 = fx1 * (float)ss, y1 = fy1 * (float)ss;
    float x2 = fx2 * (float)ss, y2 = fy2 * (float)ss;
    float t;
    const unsigned char *rgb;
    int erase, x, y, xa, xb, ya, yb;

    if (c->px == NULL)
        return;
    if (x2 < x1) { t = x1; x1 = x2; x2 = t; }
    if (y2 < y1) { t = y1; y1 = y2; y2 = t; }
    xa = (int)floorf(x1);
    xb = (int)ceilf(x2);
    ya = (int)floorf(y1);
    yb = (int)ceilf(y2);
    if (xa < 0) xa = 0;
    if (ya < 0) ya = 0;
    if (xb > c->iw) xb = c->iw;
    if (yb > c->ih) yb = c->ih;
    if (xa >= xb || ya >= yb)
        return;
    rgb = pnr_ink(c, c->cindex);
    erase = (c->trans && c->cindex == 0);
    for (y = ya; y < yb; y++) {
        float oy = (y + 1.0f < y2 ? y + 1.0f : y2) -
                   (y > y1 ? (float)y : y1);
        if (oy <= 0.0f)
            continue;
        if (oy > 1.0f) oy = 1.0f;
        for (x = xa; x < xb; x++) {
            float ox = (x + 1.0f < x2 ? x + 1.0f : x2) -
                       (x > x1 ? (float)x : x1);
            int cov;
            if (ox <= 0.0f)
                continue;
            if (ox > 1.0f) ox = 1.0f;
            cov = (int)(ox * oy * 255.0f + 0.5f);
            if (cov > 0)
                pnr_blend_internal(c, x, y, erase ? NULL : rgb, cov);
        }
    }
}

/* Overwrite one device pixel (image rows): opaque color, or
 * transparent for index 0 on a transparent context.  Each device pixel
 * fills its ss x ss subpixel block. */
static inline void pnr_put_pixel(pnr_ctx *c, int x, int y, int idx)
{
    int ss = pnr_ss(c), sx, sy;
    unsigned char *p;

    if (c->px == NULL || x < 0 || y < 0 || x >= c->w || y >= c->h)
        return;
    if (idx < 0 || idx >= PNR_NC)
        idx = 1;
    for (sy = 0; sy < ss; sy++)
        for (sx = 0; sx < ss; sx++) {
            p = &c->px[((size_t)(y * ss + sy) * (size_t)c->iw +
                        (size_t)(x * ss + sx)) * 4];
            if (c->trans && idx == 0) {
                p[0] = p[1] = p[2] = p[3] = 0;
            } else {
                p[0] = c->ctable[idx * 3 + 0];
                p[1] = c->ctable[idx * 3 + 1];
                p[2] = c->ctable[idx * 3 + 2];
                p[3] = 255;
            }
        }
}

/* Clip a polygon against one axis-aligned half-plane.  The output
 * arrays must have room for n+1 vertices. */
static inline int pnr_clip_half(const float *ix, const float *iy, int n,
                                float *ox, float *oy,
                                int axis, int greater, float v)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float vi = axis ? iy[i] : ix[i];
        float vj = axis ? iy[j] : ix[j];
        int ini = greater ? (vi >= v) : (vi <= v);
        int inj = greater ? (vj >= v) : (vj <= v);
        if (ini) {
            ox[m] = ix[i];
            oy[m] = iy[i];
            m++;
        }
        if (ini != inj) {
            float t = (v - vi) / (vj - vi);
            ox[m] = ix[i] + t * (ix[j] - ix[i]);
            oy[m] = iy[i] + t * (iy[j] - iy[i]);
            m++;
        }
    }
    return m;
}

static inline float pnr_poly_area(const float *x, const float *y, int n)
{
    float a = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        int j = (i + 1) % n;
        a += x[i] * y[j] - x[j] * y[i];
    }
    return 0.5f * fabsf(a);
}

/* Filled polygon with exact area coverage: each pixel is the polygon
 * clipped to that pixel's square, and the coverage is the clipped
 * area.  This is the Agg cell-rasterizer result without quantisation
 * (no sub-scanline sampling).  With supersampling the clip runs on
 * the subpixel grid. */
static inline void pnr_fill_polygon(pnr_ctx *c, int n,
                                    const float *px, const float *py)
{
    const unsigned char *rgb;
    float *sx = NULL, *sy = NULL;
    float *ax = NULL, *ay = NULL, *bx = NULL, *by = NULL;
    float minx, maxx, miny, maxy;
    int ss = pnr_ss(c);
    int erase, i, xa, xb, ya, yb, x, y;

    if (c->px == NULL || n < 3)
        return;
    sx = malloc(sizeof(float) * (size_t)(n + 8));
    sy = malloc(sizeof(float) * (size_t)(n + 8));
    ax = malloc(sizeof(float) * (size_t)(n + 16));
    ay = malloc(sizeof(float) * (size_t)(n + 16));
    bx = malloc(sizeof(float) * (size_t)(n + 16));
    by = malloc(sizeof(float) * (size_t)(n + 16));
    if (sx == NULL || sy == NULL || ax == NULL || ay == NULL ||
        bx == NULL || by == NULL) {
        free(sx); free(sy); free(ax); free(ay); free(bx); free(by);
        return;
    }
    for (i = 0; i < n; i++) {
        sx[i] = px[i] * (float)ss;
        sy[i] = py[i] * (float)ss;
    }
    erase = (c->trans && c->cindex == 0);
    rgb = erase ? NULL : &c->ctable[c->cindex * 3];

    minx = maxx = sx[0];
    miny = maxy = sy[0];
    for (i = 1; i < n; i++) {
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    xa = (int)floorf(minx);
    xb = (int)ceilf(maxx);
    ya = (int)floorf(miny);
    yb = (int)ceilf(maxy);
    if (xa < 0) xa = 0;
    if (ya < 0) ya = 0;
    if (xb > c->iw) xb = c->iw;
    if (yb > c->ih) yb = c->ih;
    for (y = ya; y < yb; y++) {
        for (x = xa; x < xb; x++) {
            int m;
            float area, cov;
            /* Quick reject: pixel centre outside the bounding box of
             * the row's polygon is handled by the clip (m < 3). */
            m = pnr_clip_half(sx, sy, n, ax, ay, 0, 1, (float)x);
            if (m < 3) continue;
            m = pnr_clip_half(ax, ay, m, bx, by, 0, 0, (float)(x + 1));
            if (m < 3) continue;
            m = pnr_clip_half(bx, by, m, ax, ay, 1, 1, (float)y);
            if (m < 3) continue;
            m = pnr_clip_half(ax, ay, m, bx, by, 1, 0, (float)(y + 1));
            if (m < 3) continue;
            area = pnr_poly_area(bx, by, m);
            if (area <= 1e-6f)
                continue;
            cov = area * 255.0f;
            if (cov > 255.0f) cov = 255.0f;
            pnr_blend_internal(c, x, y, rgb, (int)(cov + 0.5f));
        }
    }
    free(sx); free(sy);
    free(ax); free(ay); free(bx); free(by);
}

/* Lanczos-3 kernel. */
static inline float pnr_lanczos(float t)
{
    if (t == 0.0f)
        return 1.0f;
    if (t < 0.0f)
        t = -t;
    if (t >= 3.0f)
        return 0.0f;
    return (sinf(3.14159265359f * t) / (3.14159265359f * t)) *
           (sinf(3.14159265359f * t / 3.0f) /
            (3.14159265359f * t / 3.0f));
}

/*
 * Resample the internal buffer to device size with a separable
 * Lanczos-3 filter.  The result is cached in c->out.  With ss = 1 the
 * internal buffer is returned directly.
 */
static inline const unsigned char *pnr_output(pnr_ctx *c)
{
    int ss = pnr_ss(c);
    const int radius = 3 * ss;
    float *wx;
    float *acc;
    int ox, oy, k;

    if (ss <= 1 || c->px == NULL)
        return c->px;
    if (c->out != NULL)
        return c->out;
    c->out = malloc((size_t)c->w * (size_t)c->h * 4);
    if (c->out == NULL)
        return c->px;
    wx = malloc(sizeof(float) * (size_t)(2 * radius + 1));
    acc = malloc(sizeof(float) * (size_t)c->w * 4);
    if (wx == NULL || acc == NULL) {
        free(wx); free(acc);
        free(c->out);
        c->out = NULL;
        return c->px;
    }
    /* Horizontal weights for the given ss (same for every column). */
    {
        float sum = 0.0f;
        for (k = -radius; k <= radius; k++) {
            float t = ((float)k + 0.5f - (float)ss * 0.5f) /
                      (float)ss;
            float v = pnr_lanczos(t);
            wx[k + radius] = v;
            sum += v;
        }
        for (k = 0; k <= 2 * radius; k++)
            wx[k] /= sum;
    }
    for (oy = 0; oy < c->h; oy++) {
        int sum_n = 0;
        memset(acc, 0, sizeof(float) * (size_t)c->w * 4);
        for (k = -radius; k <= radius; k++) {
            float wy;
            int iy;
            float t = ((float)k + 0.5f - (float)ss * 0.5f) / (float)ss;
            wy = pnr_lanczos(t);
            iy = oy * ss + k;
            if (iy < 0) iy = 0;
            if (iy > c->ih - 1) iy = c->ih - 1;
            for (ox = 0; ox < c->w; ox++) {
                float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
                int base = ox * ss;
                int kx;
                for (kx = -radius; kx <= radius; kx++) {
                    int ix = base + kx;
                    const unsigned char *p;
                    float w = wx[kx + radius];
                    if (ix < 0) ix = 0;
                    if (ix > c->iw - 1) ix = c->iw - 1;
                    p = &c->px[((size_t)iy * (size_t)c->iw +
                                (size_t)ix) * 4];
                    r += w * p[0];
                    g += w * p[1];
                    b += w * p[2];
                    a += w * p[3];
                }
                acc[ox * 4 + 0] += wy * r;
                acc[ox * 4 + 1] += wy * g;
                acc[ox * 4 + 2] += wy * b;
                acc[ox * 4 + 3] += wy * a;
            }
            sum_n++;
        }
        for (ox = 0; ox < c->w * 4; ox++) {
            float v = acc[ox];
            if (v < 0.0f) v = 0.0f;
            if (v > 255.0f) v = 255.0f;
            c->out[(size_t)oy * (size_t)c->w * 4 + (size_t)ox] =
                (unsigned char)(v + 0.5f);
        }
        (void)sum_n;
    }
    free(wx);
    free(acc);
    return c->out;
}

/*
 * General Lanczos-3 resampler used for on-screen scaling: resample a
 * premultiplied-RGBA image of sw x sh (row 0 at the bottom) to
 * dw x dh, same layout.  Returns 0 on allocation failure.
 */
static inline int pnr_resample(const unsigned char *src, int sw, int sh,
                               unsigned char *dst, int dw, int dh)
{
    float *hbuf;
    float scale_x, scale_y;
    int ox, oy, ch, ix;

    if (src == NULL || dst == NULL || sw < 1 || sh < 1 || dw < 1 || dh < 1)
        return 0;
    hbuf = malloc((size_t)dw * (size_t)sh * 4 * sizeof(float));
    if (hbuf == NULL)
        return 0;
    scale_x = (float)sw / (float)dw;
    scale_y = (float)sh / (float)dh;

    /* Horizontal pass: source rows -> dw-wide float rows. */
    for (oy = 0; oy < sh; oy++) {
        const unsigned char *row = src + (size_t)oy * (size_t)sw * 4;
        for (ox = 0; ox < dw; ox++) {
            float cx = ((float)ox + 0.5f) * scale_x - 0.5f;
            float supp = scale_x > 1.0f ? scale_x : 1.0f;
            int i0 = (int)floorf(cx - 3.0f * supp);
            int i1 = (int)ceilf(cx + 3.0f * supp);
            float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f, sum = 0.0f;
            for (ix = i0; ix <= i1; ix++) {
                float d = ((float)ix - cx) / supp;
                float w = pnr_lanczos(d);
                int cl = ix < 0 ? 0 : (ix >= sw ? sw - 1 : ix);
                const unsigned char *p = row + (size_t)cl * 4;
                r += w * p[0];
                g += w * p[1];
                b += w * p[2];
                a += w * p[3];
                sum += w;
            }
            if (sum != 0.0f) { r /= sum; g /= sum; b /= sum; a /= sum; }
            hbuf[((size_t)oy * (size_t)dw + (size_t)ox) * 4 + 0] = r;
            hbuf[((size_t)oy * (size_t)dw + (size_t)ox) * 4 + 1] = g;
            hbuf[((size_t)oy * (size_t)dw + (size_t)ox) * 4 + 2] = b;
            hbuf[((size_t)oy * (size_t)dw + (size_t)ox) * 4 + 3] = a;
        }
    }
    /* Vertical pass: resample columns of hbuf into dst. */
    for (oy = 0; oy < dh; oy++) {
        float cy = ((float)oy + 0.5f) * scale_y - 0.5f;
        float supp = scale_y > 1.0f ? scale_y : 1.0f;
        int j0 = (int)floorf(cy - 3.0f * supp);
        int j1 = (int)ceilf(cy + 3.0f * supp);
        for (ox = 0; ox < dw; ox++) {
            float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f, sum = 0.0f;
            int iy;
            for (iy = j0; iy <= j1; iy++) {
                float d = ((float)iy - cy) / supp;
                float w = pnr_lanczos(d);
                int cl = iy < 0 ? 0 : (iy >= sh ? sh - 1 : iy);
                const float *p =
                    &hbuf[((size_t)cl * (size_t)dw + (size_t)ox) * 4];
                r += w * p[0];
                g += w * p[1];
                b += w * p[2];
                a += w * p[3];
                sum += w;
            }
            if (sum != 0.0f) { r /= sum; g /= sum; b /= sum; a /= sum; }
            {
                unsigned char *q =
                    &dst[((size_t)oy * (size_t)dw + (size_t)ox) * 4];
                float v[4];
                v[0] = r; v[1] = g; v[2] = b; v[3] = a;
                for (ch = 0; ch < 4; ch++) {
                    float c2 = v[ch];
                    if (c2 < 0.0f) c2 = 0.0f;
                    if (c2 > 255.0f) c2 = 255.0f;
                    q[ch] = (unsigned char)(c2 + 0.5f);
                }
            }
        }
    }
    free(hbuf);
    return 1;
}

#endif /* PGPLOT_RASTER_AA_H */
