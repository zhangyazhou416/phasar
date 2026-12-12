/*
 * pgfont.h -- Hershey font state (/GRSYMB/ equivalent, internal).
 * Port of sys/grsy00.f and the COMMON block it fills.
 */
#ifndef PGPLOT_PGFONT_H
#define PGPLOT_PGFONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PG_FONT_MAXCHR 3000
#define PG_FONT_MAXBUF 27000

/* /GRSYMB/: INDEX(NC) is either 0 (Hershey number NC undefined) or a
 * 1-based offset into BUFFER at which the digitization of NC begins.
 * Coordinates are packed two per int16 word: high 7 bits = x+64,
 * low 7 bits = y+64; the first word of a glyph is its width datum. */
typedef struct pg_font_state {
    int     nc1;    /* smallest Hershey number defined (1) */
    int     nc2;    /* largest Hershey number defined (3000) */
    int32_t index[PG_FONT_MAXCHR];
    int16_t buffer[PG_FONT_MAXBUF];
} pg_font_state;

/* Hershey font state.  See PGPLOT_DATA_IMPORT in pgstate.h: on
 * Windows, consumers of the shared library need dllimport for DATA
 * exports. */
#ifndef PGPLOT_DATA_IMPORT
#if defined(_WIN32) && defined(PGPLOT_DLL_IMPORTS)
#define PGPLOT_DATA_IMPORT __declspec(dllimport)
#else
#define PGPLOT_DATA_IMPORT
#endif
#endif

extern PGPLOT_DATA_IMPORT pg_font_state pg_font_;

/* GRSY00 (grsy00.f): initialize the font tables. Loads the compiled-in
 * font data; if PGPLOT_FONT or PGPLOT_DIR is set, the file located by
 * GRGFIL('FONT') takes precedence (failure to read it warns and falls
 * back to the embedded data -- all symbols undefined in the original;
 * the embedded fallback is the rewrite's improvement). */
void grsy00_(void);

/* Non-zero once grsy00_ has run. */
int pg_font_ready(void);

#ifdef __cplusplus
}
#endif

#endif /* PGPLOT_PGFONT_H */
