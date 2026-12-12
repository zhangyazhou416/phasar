/* text_ft.c -- FreeType glyph rasterization shared by the drivers
 * (moved out of pndriv.c; see text_ft.h). */
/* popen/pclose are POSIX, hidden by glibc under strict -std=c11. */
#define _POSIX_C_SOURCE 200809L

#include "text_ft.h"

#include <stdio.h>

#include <ft2build.h>
#include FT_FREETYPE_H

static FT_Library ftlib;
static FT_Face ftface[5];
static int ftlib_state = -1;        /* -1 untried, 0 failed, 1 ready */
static int ftface_tried[5];
static float ftcap64[5];            /* measured cap height at 64 px */
static int ftface_italic[5];        /* face has a real italic style */
static FT_Face ftsize_face;         /* last face the size was set on */
static int ftsize_px = -1;

/* Fallback faces for codepoints the family lacks (CJK, Cyrillic in a
 * Latin-only face, ...), discovered on demand through fontconfig
 * charset matching: fc-match ':charset=4E2D' returns a face with
 * U+4E2D. */
#define FT_FB_MAX 8
static FT_Face ftfb[FT_FB_MAX];
static float ftcap64_fb[FT_FB_MAX];
static int ftfb_n = 0;
static char ftpath[5][512];
static int ftpath_tried[5];

/* Synthesized oblique slope (about 12 degrees) for PGPLOT fonts 3/4
 * when the matched file has no italic style.  Without it, fc-match
 * silently returns the upright face on systems without DejaVu Oblique,
 * making fonts 1 and 3 (and 2 and 4) look identical. */
#define FT_SHEAR_SLOPE 0.21f

static float ft_shear(int fi)
{
    if ((fi == 3 || fi == 4) && !ftface_italic[fi])
        return FT_SHEAR_SLOPE;
    return 0.0f;
}

int pgt_ft_ready(void)
{
    if (ftlib_state < 0)
        ftlib_state = (FT_Init_FreeType(&ftlib) == 0);
    return ftlib_state == 1;
}

static int ft_file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) return 0;
    fclose(f);
    return 1;
}

/* Locate a font file for a PGPLOT font.  Customization chain:
 *
 *   1. per-style files  PGPLOT_FONT_REGULAR / _BOLD / _ITALIC /
 *      _BOLD_ITALIC     -- one face per PGPLOT font number;
 *   2. single file      PGPLOT_PNG_TTF        -- one file serves all;
 *   3. family           PGPLOT_FONT_FAMILY    -- styles resolved by
 *      fc-match as "<family><suffix>"; default family auto-detected
 *      among Inter / Noto Sans / DejaVu Sans;
 *   4. built-in static fallback paths (Inter, then DejaVu Sans).
 *
 * PGPLOT_PNG_TTF overrides everything (one file serves all four
 * fonts).  Otherwise the font family comes from PGPLOT_FONT_FAMILY
 * (default: Inter -- a wide, modern face) and each of the four styles
 * is resolved through fc-match as "<family><style-suffix>":
 *   1 normal -> family,          2 roman duplex -> family:bold,
 *   3 italic  -> family:italic,  4 gothic -> family:bold:italic.
 * If fc-match is unavailable or the family is not installed, the
 * built-in DejaVu Sans paths are the last resort (the family name is
 * matched exactly by fc-match; a typo falls back to DejaVu too). */
static const char *ft_family(void)
{
    static char fam[128];
    static int tried = 0;
    const char *env;

    if (!tried) {
        tried = 1;
        fam[0] = '\0';
        env = getenv("PGPLOT_FONT_FAMILY");
        if (env && *env && strlen(env) < sizeof fam) {
            snprintf(fam, sizeof fam, "%s", env);
            return fam;
        }
        /* Pick the first installed candidate among the curated
         * defaults. */
        {
            static const char *const cands[] = {
                "Inter", "Noto Sans", "DejaVu Sans"
            };
            size_t k;
            for (k = 0; k < sizeof cands / sizeof cands[0]; k++) {
                char cmd[600], out[512];
                FILE *p;
                snprintf(cmd, sizeof cmd,
                         "fc-match -f '%%{file}' '%s' 2>/dev/null",
                         cands[k]);
                p = popen(cmd, "r");
                if (p != NULL) {
                    int ok = 0;
                    if (fgets(out, sizeof out, p) != NULL) {
                        size_t l = strlen(out);
                        while (l > 0 && (out[l - 1] == '\n' ||
                                         out[l - 1] == '\r'))
                            out[--l] = '\0';
                        ok = l > 0 && ft_file_exists(out);
                    }
                    pclose(p);
                    if (ok) {
                        snprintf(fam, sizeof fam, "%s", cands[k]);
                        return fam;
                    }
                }
            }
        }
        snprintf(fam, sizeof fam, "DejaVu Sans");
    }
    return fam;
}

static const char *ft_font_file(int fi)
{
    static const char *const fcsuffix[5] = {
        NULL, "", ":bold", ":italic", ":bold:italic"
    };
    static const char *const fallback[5][3] = {
        { NULL, NULL, NULL },
        { "/usr/share/fonts/opentype/inter/Inter-Regular.otf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", NULL },
        { "/usr/share/fonts/opentype/inter/Inter-Bold.otf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", NULL },
        { "/usr/share/fonts/opentype/inter/Inter-Italic.otf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans-Oblique.ttf",
          NULL },
        { "/usr/share/fonts/opentype/inter/Inter-BoldItalic.otf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf",
          NULL },
    };
    static const char *const style_env[5] = {
        NULL,
        "PGPLOT_FONT_REGULAR", "PGPLOT_FONT_BOLD",
        "PGPLOT_FONT_ITALIC", "PGPLOT_FONT_BOLD_ITALIC"
    };
    const char *env = getenv("PGPLOT_PNG_TTF");
    const char *fam = ft_family();
    int i;

    if (fi < 1 || fi > 4)
        return NULL;
    if (ftpath_tried[fi])
        return ftpath[fi][0] ? ftpath[fi] : NULL;
    ftpath_tried[fi] = 1;

    /* Per-style files win over the single-file override: they say
     * exactly which face plays which PGPLOT font. */
    {
        const char *sf = getenv(style_env[fi]);
        if (sf && *sf && ft_file_exists(sf)) {
            snprintf(ftpath[fi], sizeof ftpath[fi], "%s", sf);
            return ftpath[fi];
        }
    }
    if (env && *env && ft_file_exists(env)) {
        snprintf(ftpath[fi], sizeof ftpath[fi], "%s", env);
        return ftpath[fi];
    }
    if (fcsuffix[fi] != NULL && fam[0]) {
        char cmd[600], query[256];
        FILE *p;
        snprintf(query, sizeof query, "%s%s", fam, fcsuffix[fi]);
        snprintf(cmd, sizeof cmd,
                 "fc-match -f '%%{file}' '%s' 2>/dev/null", query);
        p = popen(cmd, "r");
        if (p != NULL) {
            if (fgets(ftpath[fi], sizeof ftpath[fi], p) != NULL) {
                size_t l = strlen(ftpath[fi]);
                while (l > 0 && (ftpath[fi][l - 1] == '\n' ||
                                 ftpath[fi][l - 1] == '\r'))
                    ftpath[fi][--l] = '\0';
                if (l == 0 || !ft_file_exists(ftpath[fi]))
                    ftpath[fi][0] = '\0';
            } else {
                ftpath[fi][0] = '\0';
            }
            pclose(p);
        }
        if (ftpath[fi][0])
            return ftpath[fi];
    }
    for (i = 0; fallback[fi][i] != NULL; i++) {
        if (ft_file_exists(fallback[fi][i])) {
            snprintf(ftpath[fi], sizeof ftpath[fi], "%s",
                     fallback[fi][i]);
            return ftpath[fi];
        }
    }
    return NULL;
}

static FT_Face ft_face(int fi)
{
    const char *path;
    if (fi < 1 || fi > 4 || !pgt_ft_ready())
        return NULL;
    if (!ftface_tried[fi]) {
        ftface_tried[fi] = 1;
        path = ft_font_file(fi);
        if (path != NULL && FT_New_Face(ftlib, path, 0,
                                        &ftface[fi]) == 0) {
            ftface_italic[fi] =
                (ftface[fi]->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
            /* Measure the cap height ('H') at 64 px for sizing. */
            if (FT_Set_Pixel_Sizes(ftface[fi], 0, 64) == 0 &&
                FT_Load_Char(ftface[fi], 'H', FT_LOAD_NO_BITMAP) == 0) {
                ftcap64[fi] = (float)ftface[fi]->glyph->metrics.height
                              / 64.0f;
            }
            ftsize_face = NULL;
        } else {
            ftface[fi] = NULL;
        }
    }
    return ftface[fi];
}

static int ft_set_size(FT_Face face, int px)
{
    if (ftsize_face == face && ftsize_px == px)
        return 0;
    if (FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px) != 0)
        return -1;
    ftsize_face = face;
    ftsize_px = px;
    return 0;
}

/* Cap-height-at-64px measurement for whichever face is selected. */
static float ft_cap64(FT_Face face, int fi)
{
    int k;
    if (face == ftface[fi])
        return ftcap64[fi] > 1.0f ? ftcap64[fi] : 46.0f;
    for (k = 0; k < ftfb_n; k++)
        if (face == ftfb[k])
            return ftcap64_fb[k] > 1.0f ? ftcap64_fb[k] : 46.0f;
    return 46.0f;
}

/* Select a face that actually covers the codepoint. */
static FT_Face ft_face_for_cp(int fi, unsigned long cp)
{
    FT_Face f = ft_face(fi);
    int k;

    if (f != NULL && FT_Get_Char_Index(f, cp) != 0)
        return f;
    for (k = 0; k < ftfb_n; k++)
        if (FT_Get_Char_Index(ftfb[k], cp) != 0)
            return ftfb[k];
    if (ftfb_n < FT_FB_MAX && pgt_ft_ready()) {
        char cmd[600], out[512];
        FILE *p;
        snprintf(cmd, sizeof cmd,
                 "fc-match -f '%%{file}' ':charset=%lX' 2>/dev/null", cp);
        p = popen(cmd, "r");
        if (p != NULL) {
            int ok = 0;
            if (fgets(out, sizeof out, p) != NULL) {
                size_t l = strlen(out);
                while (l > 0 && (out[l - 1] == '\n' || out[l - 1] == '\r'))
                    out[--l] = '\0';
                ok = l > 0 && ft_file_exists(out);
            }
            pclose(p);
            if (ok && FT_New_Face(ftlib, out, 0, &ftfb[ftfb_n]) == 0 &&
                FT_Get_Char_Index(ftfb[ftfb_n], cp) != 0) {
                if (FT_Set_Pixel_Sizes(ftfb[ftfb_n], 0, 64) == 0 &&
                    FT_Load_Char(ftfb[ftfb_n], 'H',
                                 FT_LOAD_NO_BITMAP) == 0)
                    ftcap64_fb[ftfb_n] =
                        (float)ftfb[ftfb_n]->glyph->metrics.height / 64.0f;
                ftfb_n++;
                return ftfb[ftfb_n - 1];
            }
        }
    }
    return f;   /* no coverage anywhere: caller reports failure */
}

static void ft_blend(pnr_ctx *c, FT_GlyphSlot slot,
                     int ox, int oy, const unsigned char *rgb)
{
    FT_Bitmap *bm = &slot->bitmap;
    int r, col;

    if (bm->pixel_mode != FT_PIXEL_MODE_GRAY || bm->buffer == NULL)
        return;
    for (r = 0; r < (int)bm->rows; r++) {
        int y = oy - r;
        const unsigned char *line;
        if (y < 0 || y >= c->h)
            continue;
        line = bm->buffer + (size_t)r * (size_t)bm->pitch;
        for (col = 0; col < (int)bm->width; col++) {
            int x = ox + col;
            if (x < 0 || x >= c->w || line[col] == 0)
                continue;
            pnr_blend_px(c, x, y, rgb, line[col]);
        }
    }
}

/* Blend an internal-resolution glyph bitmap (supersampled text). */
static void ft_blend_int(pnr_ctx *c, FT_GlyphSlot slot,
                         int ox, int oy, const unsigned char *rgb)
{
    FT_Bitmap *bm = &slot->bitmap;
    int r, col;

    if (bm->pixel_mode != FT_PIXEL_MODE_GRAY || bm->buffer == NULL)
        return;
    for (r = 0; r < (int)bm->rows; r++) {
        int y = oy - r;
        const unsigned char *line;
        if (y < 0 || y >= c->ih)
            continue;
        line = bm->buffer + (size_t)r * (size_t)bm->pitch;
        for (col = 0; col < (int)bm->width; col++) {
            int x = ox + col;
            if (x < 0 || x >= c->iw || line[col] == 0)
                continue;
            pnr_blend_internal(c, x, y, rgb, line[col]);
        }
    }
}

int pgt_ft_glyph_metrics(int font, unsigned long cp,
                         float cap_height_px, float *adv, float *asc,
                         float *desc)
{
    FT_Face face;
    int sizepx;
    float cap64;

    if (adv) *adv = 0.0f;
    if (asc) *asc = 0.0f;
    if (desc) *desc = 0.0f;
    if (cp < 32 || cap_height_px <= 0.0f)
        return 0;
    face = ft_face_for_cp(font, cp);
    if (face == NULL || FT_Get_Char_Index(face, cp) == 0)
        return 0;
    cap64 = ft_cap64(face, font);
    sizepx = (int)(cap_height_px * 64.0f / cap64 + 0.5f);
    if (sizepx < 4) sizepx = 4;
    if (sizepx > 1024) sizepx = 1024;
    if (ft_set_size(face, sizepx) != 0)
        return 0;
    FT_Set_Transform(face, NULL, NULL);
    if (FT_Load_Char(face, cp, FT_LOAD_NO_BITMAP) != 0)
        return 0;
    if (adv) *adv = (float)(face->glyph->advance.x / 64.0);
    if (asc) *asc = (float)(face->size->metrics.ascender / 64.0);
    if (desc) *desc = (float)(-face->size->metrics.descender / 64.0);
    return 1;
}

float pgt_ft_draw_glyph(pnr_ctx *c, int font, unsigned long cp,
                        float x, float y, float orient_deg,
                        float cap_height_px)
{
    FT_Face face;
    FT_Matrix m;
    FT_Vector delta;
    double rad;
    float cap64, adv, ix, iy;
    int sizepx, ss = pnr_ss(c);

    if (c == NULL || c->px == NULL || cp < 32 ||
        cap_height_px <= 0.0f)
        return 0.0f;
    face = ft_face_for_cp(font, cp);
    if (face == NULL || FT_Get_Char_Index(face, cp) == 0)
        return 0.0f;
    cap64 = ft_cap64(face, font);
    sizepx = (int)(cap_height_px * 64.0f / cap64 + 0.5f);
    if (ss > 1) {
        /* Supersampled text: render the outline at the internal
         * resolution without hinting (Agg-style), so the Lanczos
         * downsample keeps clean, evenly-weighted stems instead of
         * snapped bitmap pixels. */
        sizepx *= ss;
        if (sizepx > 4096) sizepx = 4096;
    }
    if (sizepx < 4) sizepx = 4;
    if (sizepx > 4096) sizepx = 4096;
    if (ft_set_size(face, sizepx) != 0)
        return 0.0f;
    rad = orient_deg * (double)(3.14159265359 / 180.0);
    {
        double c = cos(rad), s = sin(rad);
        double k = (double)ft_shear(font);
        /* FreeType matrix = rotation × shear.  The shear maps
         * (x,y) -> (x + k*y, y), i.e. an oblique glyph in y-up
         * device coordinates. */
        m.xx = (FT_Fixed)(c * 65536.0);
        m.xy = (FT_Fixed)((c * k - s) * 65536.0);
        m.yx = (FT_Fixed)(s * 65536.0);
        m.yy = (FT_Fixed)((s * k + c) * 65536.0);
    }
    /* Subpixel positioning: pass the fractional part of the pen
     * position to FreeType as a 26.6 device-space delta, so glyphs
     * are rasterised at their true position instead of snapping to
     * the pixel grid (Agg-style; works with hinting too). */
    ix = ss > 1 ? x * (float)ss : x;
    iy = ss > 1 ? y * (float)ss : y;
    delta.x = (FT_Pos)((ix - floorf(ix)) * 64.0);
    delta.y = (FT_Pos)((iy - floorf(iy)) * 64.0);
    FT_Set_Transform(face, &m, &delta);
    if (FT_Load_Char(face, cp,
                     ss > 1 ? (FT_LOAD_RENDER | FT_LOAD_NO_HINTING)
                            : FT_LOAD_RENDER) != 0)
        return 0.0f;
    if (ss > 1) {
        ft_blend_int(c, face->glyph,
                     (int)floorf(ix) + face->glyph->bitmap_left,
                     (int)floorf(iy) + face->glyph->bitmap_top,
                     pnr_ink(c, c->cindex));
        adv = (float)(face->glyph->advance.x / 64.0) / (float)ss;
    } else {
        ft_blend(c, face->glyph,
                 (int)floorf(x) + face->glyph->bitmap_left,
                 (int)floorf(y) + face->glyph->bitmap_top,
                 pnr_ink(c, c->cindex));
        adv = (float)(face->glyph->advance.x / 64.0);
    }
    return adv > 0.0f ? adv : 0.0f;
}
