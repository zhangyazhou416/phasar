/*
 * pgstate.h -- global PGPLOT state (internal).
 *
 * Direct translation of the COMMON blocks defined by the original
 * src/grpckg1.inc (/GRCM00/, /GRCM01/) and src/pgplot.inc
 * (/PGPLT1/, /PGPLT2/).
 *
 * Fortran arrays are 1-based; the structs below keep zero-based C
 * arrays, and uppercase accessor macros reproduce the original
 * variable names with the index shift built in, so translated
 * routine bodies read like the Fortran:
 *
 *     Fortran:  GRSTAT(IDENT) = 1          C:  GRSTAT(ident) = 1;
 *     Fortran:  PGXSZ(PGID)                C:  PGXSZ(pgid)
 *
 * All macros MUST be used with valid 1-based identifiers exactly as
 * in the original code.
 */
#ifndef PGPLOT_PGSTATE_H
#define PGPLOT_PGSTATE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Parameters (grpckg1.inc). */
#define GRIMAX  8    /* maximum number of concurrent devices */
#define GRFNMX  90   /* maximum length of file names */
/* Default char width/height in pixels (grinit.f/GRCHSZ use these). */
#define GRCXSZ  7.0f
#define GRCYSZ  9.0f

/* Parameters (pgplot.inc). */
#define PGMAXD  8    /* should match GRIMAX */

typedef struct pg_gr_state {
    int  grcide;                 /* identifier of current plot */
    int  grgtyp;                 /* device type of current plot */
    int  grstat[GRIMAX];         /* 0 closed / 1 open / 2 picture open */
    int  grpltd[GRIMAX];         /* plot transferred to device? (logical) */
    int  grdash[GRIMAX];         /* software dashing in effect? (logical) */
    int  gradju[GRIMAX];         /* GRSETS (PGPAP) has been called? */
    int  grunit[GRIMAX];         /* unit associated with id */
    int  grfnln[GRIMAX];         /* length of filename */
    int  grtype[GRIMAX];         /* device type */
    int  grxmxa[GRIMAX];         /* x size of plotting surface (ASCII 'a') */
    int  grymxa[GRIMAX];         /* y size of plotting surface */
    float grxmin[GRIMAX];        /* blc of plotting window */
    float grymin[GRIMAX];
    float grxmax[GRIMAX];        /* trc of plotting window */
    float grymax[GRIMAX];
    int  grstyl[GRIMAX];         /* line style (integer code) */
    int  grwidt[GRIMAX];         /* line width (signed: negative => thick) */
    int  grccol[GRIMAX];         /* current color index */
    int  grcmrk[GRIMAX];         /* marker number */
    int  griipat[GRIMAX];        /* software dash pattern index (GRIPAT) */
    int  grcfnt[GRIMAX];         /* character font */
    int  grmnci[GRIMAX];         /* minimum color index on device */
    int  grmxci[GRIMAX];         /* maximum color index on device */
    float grxpre[GRIMAX];        /* previous (current) pen position */
    float grypre[GRIMAX];
    float grxorg[GRIMAX];        /* transformation variables (GRTRAN) */
    float gryorg[GRIMAX];
    float grxscl[GRIMAX];
    float gryscl[GRIMAX];
    float grcscl[GRIMAX];        /* character scaling factor */
    float grcfac[GRIMAX];
    float grpoff[GRIMAX];        /* dash phase offset */
    float grpatn[GRIMAX][8];     /* software dash pattern */
    float grpxpi[GRIMAX];        /* pixels per inch in x */
    float grpypi[GRIMAX];        /* pixels per inch in y */
    char grfile[GRIMAX][GRFNMX + 1];  /* file name (blank-padded, NUL-terminated) */
    char grgcap[GRIMAX][12 + 1];      /* device capabilities string */
} pg_gr_state;

typedef struct pg_pg_state {
    int  pgid;                   /* identifier of currently selected device */
    int  pgdevs[PGMAXD];         /* 0 not open / 1 open */
    int  pgadvs[PGMAXD];         /* 0 by PGBEGIN, 1 by PGPAGE */
    int  pgblev[PGMAXD];         /* buffering level */
    int  pgprmp[PGMAXD];         /* prompt before clearing page (logical) */
    int  pgpfix[PGMAXD];         /* PGPAP has been called (logical) */
    int  pgnx[PGMAXD];           /* panels in x direction */
    int  pgny[PGMAXD];           /* panels in y direction */
    int  pgnxc[PGMAXD];          /* current X panel */
    int  pgnyc[PGMAXD];          /* current Y panel */
    int  pgrows[PGMAXD];         /* row order? (logical) */
    float pgxsz[PGMAXD];         /* x dimension of panel (device units) */
    float pgysz[PGMAXD];
    int  pgclp[PGMAXD];          /* clipping enabled? */
    int  pgfas[PGMAXD];          /* fill-area style */
    float pgchsz[PGMAXD];        /* character height */
    int  pgahs[PGMAXD];          /* arrow-head fill style */
    float pgaha[PGMAXD];         /* arrow-head angle */
    float pgahv[PGMAXD];         /* arrow-head vent */
    int  pgtbci[PGMAXD];         /* text background color index */
    int  pgmnci[PGMAXD];         /* lower color index for PGGRAY/PGIMAG */
    int  pgmxci[PGMAXD];         /* upper color index for PGGRAY/PGIMAG */
    int  pgitf[PGMAXD];          /* image transfer function */
    float pghsa[PGMAXD];         /* hatching line angle */
    float pghss[PGMAXD];         /* hatching line separation */
    float pghsp[PGMAXD];         /* hatching line phase */
    float pgxoff[PGMAXD];        /* blc of viewport (device coords) */
    float pgyoff[PGMAXD];
    float pgxvp[PGMAXD];         /* blc of viewport, relative to subpage */
    float pgyvp[PGMAXD];
    float pgxlen[PGMAXD];        /* width of viewport */
    float pgylen[PGMAXD];
    float pgxorg[PGMAXD];        /* device coord of world X=0 */
    float pgyorg[PGMAXD];
    float pgxscl[PGMAXD];        /* device units per world unit */
    float pgyscl[PGMAXD];
    float pgxpin[PGMAXD];        /* device units per inch */
    float pgypin[PGMAXD];
    float pgxsp[PGMAXD];         /* character spacing (device units) */
    float pgysp[PGMAXD];
    float pgxblc[PGMAXD];        /* world X at blc of window */
    float pgxtrc[PGMAXD];
    float pgyblc[PGMAXD];
    float pgytrc[PGMAXD];
    /* Contour communication (not indexed). */
    int   pgcint;
    int   pgcmin;
    float trans[6];
    char  pgclab[32 + 1];
} pg_pg_state;

/* Global state lives in the shared library.  On Windows the import
 * library provides only the __imp_ form of a DATA export, so
 * consumers built against the DLL declare it dllimport; the library
 * itself (and static-library consumers) keep the plain extern. */
#if defined(_WIN32) && defined(PGPLOT_DLL_IMPORTS)
#define PGPLOT_DATA_IMPORT __declspec(dllimport)
#else
#define PGPLOT_DATA_IMPORT
#endif

extern PGPLOT_DATA_IMPORT pg_gr_state pg_gr;
extern PGPLOT_DATA_IMPORT pg_pg_state pg_pg;

/* Scalar accessors (direct members, uppercase like the originals). */
#define GRCIDE  (pg_gr.grcide)
#define GRGTYP  (pg_gr.grgtyp)
#define PGID    (pg_pg.pgid)

/* 1-based indexed accessors. */
#define GRSTAT(i)     (pg_gr.grstat[(i) - 1])
#define GRPLTD(i)     (pg_gr.grpltd[(i) - 1])
#define GRDASH(i)     (pg_gr.grdash[(i) - 1])
#define GRADJU(i)     (pg_gr.gradju[(i) - 1])
#define GRUNIT(i)     (pg_gr.grunit[(i) - 1])
#define GRFNLN(i)     (pg_gr.grfnln[(i) - 1])
#define GRTYPE(i)     (pg_gr.grtype[(i) - 1])
#define GRXMXA(i)     (pg_gr.grxmxa[(i) - 1])
#define GRYMXA(i)     (pg_gr.grymxa[(i) - 1])
#define GRXMIN(i)     (pg_gr.grxmin[(i) - 1])
#define GRYMIN(i)     (pg_gr.grymin[(i) - 1])
#define GRXMAX(i)     (pg_gr.grxmax[(i) - 1])
#define GRYMAX(i)     (pg_gr.grymax[(i) - 1])
#define GRSTYL(i)     (pg_gr.grstyl[(i) - 1])
#define GRWIDT(i)     (pg_gr.grwidt[(i) - 1])
#define GRCCOL(i)     (pg_gr.grccol[(i) - 1])
#define GRCMRK(i)     (pg_gr.grcmrk[(i) - 1])
#define GRIPAT(i)     (pg_gr.griipat[(i) - 1])
#define GRCFNT(i)     (pg_gr.grcfnt[(i) - 1])
#define GRMNCI(i)     (pg_gr.grmnci[(i) - 1])
#define GRMXCI(i)     (pg_gr.grmxci[(i) - 1])
#define GRXPRE(i)     (pg_gr.grxpre[(i) - 1])
#define GRYPRE(i)     (pg_gr.grypre[(i) - 1])
#define GRXORG(i)     (pg_gr.grxorg[(i) - 1])
#define GRYORG(i)     (pg_gr.gryorg[(i) - 1])
#define GRXSCL(i)     (pg_gr.grxscl[(i) - 1])
#define GRYSCL(i)     (pg_gr.gryscl[(i) - 1])
#define GRCSCL(i)     (pg_gr.grcscl[(i) - 1])
#define GRCFAC(i)     (pg_gr.grcfac[(i) - 1])
#define GRPOFF(i)     (pg_gr.grpoff[(i) - 1])
#define GRPATN(i, l)  (pg_gr.grpatn[(i) - 1][(l) - 1])
#define GRPXPI(i)     (pg_gr.grpxpi[(i) - 1])
#define GRPYPI(i)     (pg_gr.grpypi[(i) - 1])
#define GRFILE(i)     (pg_gr.grfile[(i) - 1])
#define GRGCAP(i)     (pg_gr.grgcap[(i) - 1])

#define PGDEVS(i)     (pg_pg.pgdevs[(i) - 1])
#define PGADVS(i)     (pg_pg.pgadvs[(i) - 1])
#define PGBLEV(i)     (pg_pg.pgblev[(i) - 1])
#define PGPRMP(i)     (pg_pg.pgprmp[(i) - 1])
#define PGPFIX(i)     (pg_pg.pgpfix[(i) - 1])
#define PGNX(i)       (pg_pg.pgnx[(i) - 1])
#define PGNY(i)       (pg_pg.pgny[(i) - 1])
#define PGNXC(i)      (pg_pg.pgnxc[(i) - 1])
#define PGNYC(i)      (pg_pg.pgnyc[(i) - 1])
#define PGROWS(i)     (pg_pg.pgrows[(i) - 1])
#define PGXSZ(i)      (pg_pg.pgxsz[(i) - 1])
#define PGYSZ(i)      (pg_pg.pgysz[(i) - 1])
#define PGCLP(i)      (pg_pg.pgclp[(i) - 1])
#define PGFAS(i)      (pg_pg.pgfas[(i) - 1])
#define PGCHSZ(i)     (pg_pg.pgchsz[(i) - 1])
#define PGAHS(i)      (pg_pg.pgahs[(i) - 1])
#define PGAHA(i)      (pg_pg.pgaha[(i) - 1])
#define PGAHV(i)      (pg_pg.pgahv[(i) - 1])
#define PGTBCI(i)     (pg_pg.pgtbci[(i) - 1])
#define PGMNCI(i)     (pg_pg.pgmnci[(i) - 1])
#define PGMXCI(i)     (pg_pg.pgmxci[(i) - 1])
#define PGITF(i)      (pg_pg.pgitf[(i) - 1])
#define PGHSA(i)      (pg_pg.pghsa[(i) - 1])
#define PGHSS(i)      (pg_pg.pghss[(i) - 1])
#define PGHSP(i)      (pg_pg.pghsp[(i) - 1])
#define PGXOFF(i)     (pg_pg.pgxoff[(i) - 1])
#define PGYOFF(i)     (pg_pg.pgyoff[(i) - 1])
#define PGXVP(i)      (pg_pg.pgxvp[(i) - 1])
#define PGYVP(i)      (pg_pg.pgyvp[(i) - 1])
#define PGXLEN(i)     (pg_pg.pgxlen[(i) - 1])
#define PGYLEN(i)     (pg_pg.pgylen[(i) - 1])
#define PGXORG(i)     (pg_pg.pgxorg[(i) - 1])
#define PGYORG(i)     (pg_pg.pgyorg[(i) - 1])
#define PGXSCL(i)     (pg_pg.pgxscl[(i) - 1])
#define PGYSCL(i)     (pg_pg.pgyscl[(i) - 1])
#define PGXPIN(i)     (pg_pg.pgxpin[(i) - 1])
#define PGYPIN(i)     (pg_pg.pgypin[(i) - 1])
#define PGXSP(i)      (pg_pg.pgxsp[(i) - 1])
#define PGYSP(i)      (pg_pg.pgysp[(i) - 1])
#define PGXBLC(i)     (pg_pg.pgxblc[(i) - 1])
#define PGXTRC(i)     (pg_pg.pgxtrc[(i) - 1])
#define PGYBLC(i)     (pg_pg.pgyblc[(i) - 1])
#define PGYTRC(i)     (pg_pg.pgytrc[(i) - 1])

/* 1-based accessors for TRANS(6). */
#define TRANSE(i)     (pg_pg.trans[(i) - 1])

#ifdef __cplusplus
}
#endif

#endif /* PGPLOT_PGSTATE_H */
