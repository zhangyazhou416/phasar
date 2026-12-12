/* text_ft.h -- shared FreeType glyph rasterization for drivers whose
 * pixels live in a pnr_ctx (raster_aa.h): /PNG, /PPM, /SDL, /XW.
 * Compiled only when CMake finds FreeType (PN_HAVE_FREETYPE defined).
 *
 * PGPLOT font numbers map to families discovered at run time
 * (PGPLOT_PNG_TTF overrides with one file for all four styles):
 * 1 serif, 2 serif bold, 3 serif italic, 4 sans.  Only plain ASCII
 * (32..126) is native; anything else keeps its Hershey strokes. */

#ifndef PGPLOT_TEXT_FT_H
#define PGPLOT_TEXT_FT_H

#include "raster_aa.h"

/* 1 once the FreeType library initialized successfully. */
int pgt_ft_ready(void);

/* Draw one glyph with the context's current color at the baseline
 * origin (x, y) in device coordinates, rotated by orient degrees.
 * cap_height_px is the requested cap height (from grtext); cp is the
 * Unicode codepoint -- when the family face lacks the glyph,
 * fontconfig discovers a fallback face by charset.  Returns
 * the advance in pixels, or 0.0 on any failure (caller falls back to
 * Hershey strokes for that glyph). */
float pgt_ft_draw_glyph(pnr_ctx *c, int font, unsigned long cp,
                        float x, float y, float orient_deg,
                        float cap_height_px);

/* Metrics for the same glyph: advance, ascender, descender (px).
 * Returns 1 on success. */
int pgt_ft_glyph_metrics(int font, unsigned long cp, float cap_height_px,
                         float *adv, float *asc, float *desc);

#endif /* PGPLOT_TEXT_FT_H */
