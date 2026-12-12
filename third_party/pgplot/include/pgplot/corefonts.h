/*
 * corefonts.h -- metrics for the standard PDF/PostScript fonts used by
 * the optional native-text path (PGPLOT_NATIVE_TEXT=1).
 *
 * Widths are in 1/1000 em for ASCII 32..126, taken from the Adobe AFM
 * metrics (Helvetica.afm, Times-Roman.afm, Times-Italic.afm and
 * Times-BoldItalic.afm).  The four PGPLOT font numbers map to:
 *
 *   1 normal -> Helvetica          (sans-serif)
 *   2 roman  -> Times-Roman        (serif)
 *   3 italic -> Times-Italic
 *   4 script -> Times-BoldItalic   (the core 14 fonts have no script face)
 *
 * Both the PDF and PostScript drivers include this header; the tables
 * are static so each driver gets its own copy.
 */
#ifndef PGPLOT_COREFONTS_H
#define PGPLOT_COREFONTS_H

typedef struct {
    const char  *ps_name;    /* BaseFont name for PDF/PostScript */
    int          cap_height; /* capital height, 1/1000 em */
    int          ascender;   /* ascender, 1/1000 em */
    int          descender;  /* descender (negative), 1/1000 em */
    const short *width;      /* 95 widths, ASCII 32..126, 1/1000 em */
} pg_corefont;

static const short pg_cf_helvetica_w[95] = {
    278, 278, 355, 556, 556, 889, 667, 222, 333, 333, 389, 584, 278, 333, 278, 278,
    556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556,
    1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,
    667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556,
    222, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556,
    556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584
};

static const short pg_cf_times_roman_w[95] = {
    250, 333, 408, 500, 500, 833, 778, 333, 333, 333, 500, 564, 250, 333, 250, 278,
    500, 500, 500, 500, 500, 500, 500, 500, 500, 500, 278, 278, 564, 564, 564, 444,
    921, 722, 667, 667, 722, 611, 556, 722, 722, 333, 389, 722, 611, 889, 722, 722,
    556, 722, 667, 556, 611, 722, 722, 944, 722, 722, 611, 333, 278, 333, 469, 500,
    333, 444, 500, 444, 500, 444, 333, 500, 500, 278, 278, 500, 278, 778, 500, 500,
    500, 500, 333, 389, 278, 500, 500, 722, 500, 500, 444, 480, 200, 480, 541
};

static const short pg_cf_times_italic_w[95] = {
    250, 333, 420, 500, 500, 833, 778, 333, 333, 333, 500, 675, 250, 333, 250, 278,
    500, 500, 500, 500, 500, 500, 500, 500, 500, 500, 333, 333, 675, 675, 675, 500,
    920, 611, 611, 667, 722, 611, 611, 722, 722, 333, 444, 667, 556, 833, 667, 722,
    611, 722, 611, 500, 556, 722, 611, 833, 611, 556, 556, 389, 278, 389, 422, 500,
    333, 500, 500, 444, 500, 444, 278, 500, 500, 278, 278, 444, 278, 722, 500, 500,
    500, 500, 389, 389, 278, 500, 444, 667, 444, 444, 389, 400, 275, 400, 541
};

static const short pg_cf_times_bold_italic_w[95] = {
    250, 389, 555, 500, 500, 833, 778, 333, 333, 333, 500, 570, 250, 333, 250, 278,
    500, 500, 500, 500, 500, 500, 500, 500, 500, 500, 333, 333, 570, 570, 570, 500,
    832, 667, 667, 667, 722, 667, 667, 722, 778, 389, 500, 667, 611, 889, 722, 722,
    611, 722, 667, 556, 611, 722, 667, 889, 667, 611, 611, 333, 278, 333, 570, 500,
    333, 500, 500, 444, 500, 444, 333, 500, 556, 278, 278, 500, 278, 778, 556, 500,
    500, 500, 389, 389, 278, 556, 444, 667, 500, 444, 389, 348, 220, 348, 570
};

static const pg_corefont pg_corefonts[4] = {
    { "Helvetica",         718, 718, -207, pg_cf_helvetica_w },
    { "Times-Roman",       662, 683, -217, pg_cf_times_roman_w },
    { "Times-Italic",      653, 683, -217, pg_cf_times_italic_w },
    { "Times-BoldItalic",  669, 683, -217, pg_cf_times_bold_italic_w }
};

#define PG_COREFONT(n) (&pg_corefonts[(n) - 1])

#endif /* PGPLOT_COREFONTS_H */
