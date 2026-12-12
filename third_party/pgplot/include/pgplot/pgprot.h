/*
 * pgprot.h -- internal prototypes for translated PGPLOT routines.
 *
 * Naming: every translated Fortran routine keeps its original exported
 * symbol (lowercase + trailing underscore, gfortran convention), so
 * these are simultaneously the internal prototypes and the Fortran
 * ABI surface.
 *
 * ABI rules (gfortran, verified empirically -- see DESIGN.md 4.1b):
 *   - ALL scalar arguments (INTEGER, REAL, LOGICAL) are passed by
 *     REFERENCE (pointers), exactly as Fortran does;
 *   - CHARACTER arguments carry their hidden length as a trailing
 *     int parameter (by value);
 *   - INTEGER functions return int.
 * Internal callers must pass addresses, mirroring the original
 * Fortran CALL sites 1:1.
 */
#ifndef PGPLOT_PGPROT_H
#define PGPLOT_PGPROT_H

#include "pgstate.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- util (pgstr.c/pgsys.c) ---- */
int   grtrim_(const char *s, int s_len);
int   nintf_(float v);   /* Fortran NINT: round half away from zero */
float fsign2(float x, float y); /* Fortran SIGN(x,y) */
int   pgstr_index_c(const char *s, int n, char c);
void  pgqcs_(const int *units, float *xch, float *ych);
void  pglen_(const int *units, const char *string, float *xl, float *yl,
             int string_len);
void  pgnpl_(const int *nmax, const int *n, int *npl);
void  pgtbox_(const char *xopt, const float *xtick, const int *nxsub,
              const char *yopt, const float *ytick, const int *nysub,
              int xopt_len, int yopt_len);
void  grtoup_(char *dst, const char *src, int dst_len, int src_len);
int   gritoc_(const int *ival, char *str, int str_len);
int   grctoi_(const char *s, int *ipos, int s_len);
void  grgenv_(const char *name, char *value, int *l,
              int name_len, int value_len);
void  grwarn_(const char *text, int text_len);
void  grgmsg_(const int *status);
void  grgfil_(const char *type, char *name, int type_len, int name_len);

/* ---- GRPCKG layer ---- */
void  grinit_(void);
int   gropen_(const int *type, const int *dummy, const char *file,
              int *ident, int file_len);
int   grpars_(const char *spec, char *dev, int *type, int *append,
              int spec_len, int dev_len);
int   grdtyp_(const char *text, int text_len);
void  grslct_(const int *ident);
void  grclos_(void);
void  grterm_(void);
void  grbpic_(void);
int   grcurs_(const int *ident, int *ix, int *iy, const int *ixref,
              const int *iyref, const int *mode, const int *posn, char *ch,
              int ch_len);
void  grepic_(void);
void  grpage_(void);
void  gretxt_(void);
void  grprom_(void);
void  grqcap_(char *string, int string_len);
void  grarea_(const int *ident, const float *x0, const float *y0,
              const float *xsize, const float *ysize);
void  grsetc_(const int *ident, const float *xsize);
void  grchsz_(const int *ident, float *xsize, float *ysize,
              float *xspace, float *yspace);
void  grsize_(const int *ident, float *xszdef, float *yszdef,
              float *xszmax, float *yszmax, float *xperin, float *yperin);
void  grtrn0_(const float *xorg, const float *yorg,
              const float *xscale, const float *yscale);
void  grtran_(const int *ident, const float *xorg, const float *yorg,
              const float *xscale, const float *yscale);
void  grqtyp_(char *type, int *inter, int type_len);
void  grqcol_(int *ci1, int *ci2);
void  grsci_(const int *ic);
void  grqci_(int *c);
void  grslw_(const int *iw);
void  grqlw_(int *iwidth);
void  grsls_(const int *is);
void  grqls_(int *istyle);
void  grsfnt_(const int *if_);
void  grqfnt_(int *if_);
void  grscr_(const int *ci, const float *cr, const float *cg,
             const float *cb);
void  grsets_(const int *ident, const float *xsize, const float *ysize);
void  grfao_(const char *format, int *l, char *str,
             const int *v1, const int *v2, const int *v3, const int *v4,
             int format_len, int str_len);
void  grexec_(const int *idev, const int *ifunc, float *rbuf, int *nbuf,
              char *chr, int *lchr, int chr_cap);
void  grskpb_(const char *s, int *i, int s_len);
void  grqdev_(char *device, int *l, int device_len);
void  grqdt_(char *device, int device_len);
void  grmova_(const float *x, const float *y);
void  grlina_(const float *x, const float *y);
void  grmovr_(const float *dx, const float *dy);
void  grlinr_(const float *dx, const float *dy);
void  grlin0_(const float *xp, const float *yp);
void  grlin1_(const float *x0, const float *y0, const float *x1,
              const float *y1, const int *reset);
void  grlin2_(const float *x0, const float *y0,
              const float *x1, const float *y1);
void  grlin3_(const float *x0, const float *y0,
              const float *x1, const float *y1);
void  grclip_(const float *x, const float *y,
              const float *xmin, const float *xmax,
              const float *ymin, const float *ymax, int *c);
void  grclpl_(float *x0, float *y0, float *x1, float *y1, int *vis);
void  grtxy0_(const int *absxy, const float *x, const float *y,
              float *xt, float *yt);
void  grvct0_(const int *mode, const int *absxy, const int *points,
              const float x[], const float y[]);
void  grvect_(const int *ident, const int *mode, const int *absxy,
              const int *points, const float x[], const float y[]);
void  grfa_(const int *n, const float px[], const float py[]);
void  grpocl_(const int *n, const float px[], const float py[],
              const int *edge, const float *val, const int *maxout,
              int *nout, float qx[], float qy[]);
void  grdot0_(const float *x, const float *y);
void  grdot1_(const int *points, const float x[], const float y[]);
void  grrec0_(const float *x0, const float *y0,
              const float *x1, const float *y1);
void  grrect_(const float *x0, const float *y0,
              const float *x1, const float *y1);
void  grmker_(const int *symbol, const int *absxy, const int *n,
              const float x[], const float y[]);
void  grsyxd_(const int *symbol, int xygrid[], int *unused);
void  grsymk_(const int *code, const int *font, int *symbol);
void  grsyds_(int symbol[], int *nsymbs, const char *text, const int *font,
              int text_len);
void  grsydc_(int symbol[], int *nsymbs, const char *text, const int *font,
              int codes[], int fonts[], int text_len);
void  grtext_(const int *center, const float *orient, const int *absxy,
              const float *x0, const float *y0, const char *string,
              int string_len);
int   gr_native_text(void);
void  grlen_(const char *string, float *d, int string_len);
void  grqtxt_(const float *orient, const float *x0, const float *y0,
              const char *string, float xbox[], float ybox[],
              int string_len);
void  psdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
void  pndriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
void  sdldriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
               int *lchr, int chr_cap, const int *mode);
void  pdfdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
               int *lchr, int chr_cap, const int *mode);
void  xwdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
void  ppdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
void  gidriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
void  lxdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
void  cgdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);

/* ---- sys layer ---- */
void  gruser_(char *string, int *length, int maxlen);
void  grdate_(char *string, int *slen, int maxlen);
int   grgcom_(char *string, const char *prompt, int *l,
              int string_len, int prompt_len);
void  grtter_(const char *string, int *same, int string_len);

/* ---- device drivers ---- */
void  nuldriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
               int *lchr, int chr_cap, const int *mode);

/* ---- PGPLOT layer ---- */
void  pginit_(void);
int   pgnoto_(const char *rtn, int rtn_len);
int   pgopen_(const char *device, int device_len);
int   pgbeg_(const int *unit, const char *file, const int *nxsub,
             const int *nysub, int file_len);
int   pgbegin_(const int *unit, const char *file, const int *nxsub,
               const int *nysub, int file_len);
void  pgend_(void);
void  pgclos_(void);
void  pgslct_(const int *id);
void  pgask_(const int *flag);
void  pgbbuf_(void);
void  pgebuf_(void);
void  pgupdt_(void);
void  pgpage_(void);
void  pgpanl_(const int *ix, const int *iy);
void  pgpap_(const float *width, const float *aspect);
void  pgsubp_(const int *nxsub, const int *nysub);
void  pgsvp_(const float *xleft, const float *xright,
             const float *ybot, const float *ytop);
void  pgvsiz_(const float *xleft, const float *xright,
              const float *ybot, const float *ytop);
void  pgvstd_(void);
void  pgswin_(const float *x1, const float *x2,
              const float *y1, const float *y2);
void  pgvw_(void);
void  pgsch_(const float *size);
void  pgsci_(const int *ci);
void  pgslw_(const int *lw);
void  pgsls_(const int *ls);
void  pgscf_(const int *font);
void  pgsfs_(const int *fs);
void  pgsah_(const int *fs, const float *angle, const float *barb);
void  pgshs_(const float *angle, const float *sepn, const float *phase);
void  pgstbg_(const int *tbci);
void  pgsclp_(const int *state);
void  pgscir_(const int *icilo, const int *icihi);
void  pgsitf_(const int *itf);
void  pgscr_(const int *ci, const float *cr, const float *cg,
             const float *cb);
void  pgscrn_(const int *ci, const char *name, int *ier, int name_len);
void  pgqci_(int *ci);
void  pgqlw_(int *lw);
void  pgqls_(int *ls);
void  pgqch_(float *size);
void  pgqcf_(int *font);
void  pgqfs_(int *fs);
void  pgqah_(int *fs, float *angle, float *barb);
void  pgqhs_(float *angle, float *sepn, float *phase);
void  pgqtbg_(int *tbci);
void  pgqclp_(int *state);
void  pgqcir_(int *icilo, int *icihi);
void  pgqitf_(int *itf);
void  pgqvp_(const int *units, float *x1, float *x2, float *y1, float *y2);
void  pgqwin_(float *x1, float *x2, float *y1, float *y2);
void  pgqvsz_(const int *units, float *x1, float *x2, float *y1, float *y2);
void  pgqpos_(float *x, float *y);
void  pgqid_(int *id);
void  pgqinf_(const char *item, char *value, int *length,
              int item_len, int value_len);
void  pgqdt_(const int *n, char *type, int *tlen, char *descr, int *dlen,
             int *inter, int type_len, int descr_len);
void  pgqndt_(int *ndev);
void  pgline_(const int *n, const float xpts[], const float ypts[]);
void  pgmove_(const float *x, const float *y);
void  pgdraw_(const float *x, const float *y);
void  pgpt_(const int *n, const float xpts[], const float ypts[],
            const int *symbol);
void  pgpt1_(const float *xpt, const float *ypt, const int *symbol);
void  pgpoly_(const int *n, const float xpts[], const float ypts[]);
void  pghtch_(const int *n, const float x[], const float y[],
              const float *da);
void  pgrect_(const float *x1, const float *x2,
              const float *y1, const float *y2);
void  pgeras_(void);
void  pgpixl_(const int ia[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *x1, const float *x2, const float *y1,
              const float *y2);
void  pgtext_(const float *x, const float *y, const char *text,
              int text_len);
void  pglab_(const char *xlbl, const char *ylbl, const char *toplbl,
             int xlbl_len, int ylbl_len, int toplbl_len);
void  pgmtxt_(const char *side, const float *disp, const float *coord,
              const float *fjust, const char *text,
              int side_len, int text_len);
void  pgptxt_(const float *x, const float *y, const float *angle,
              const float *fjust, const char *text, int text_len);
void  pgnumb_(const int *mm, const int *pp, const int *form,
              char *string, int *nc, int string_len);
void  pgenv_(const float *xmin, const float *xmax,
             const float *ymin, const float *ymax,
             const int *just, const int *axis);
void  pgwnad_(const float *x1, const float *x2,
              const float *y1, const float *y2);
void  pgbox_(const char *xopt, const float *xtick, const int *nxsub,
             const char *yopt, const float *ytick, const int *nysub,
             int xopt_len, int yopt_len);
void  pgbox1_(const float *xa, const float *xb, const float *xd,
              int *i1, int *i2);
float pgrnd_(const float *x, int *nsub);
void  pgtikl_(const float *t, float *xl, float *yl);
void  pgerr1_(const int *dir, const float *x, const float *y,
              const float *e, const float *t);
void  pgerrx_(const int *n, const float x1[], const float x2[],
              const float y[], const float *t);
void  pgerry_(const int *n, const float x[], const float y1[],
              const float y2[], const float *t);
void  pgerrb_(const int *dir, const int *n, const float x[],
              const float y[], const float e[], const float *t);
void  pghist_(const int *n, const float data[], const float *datmin,
              const float *datmax, const int *nbin, const int *pgflag);
float pghis1_(const float x[], const int *nelmx, const int *center,
              const int *ixv);
void  pghi2d_(const float data[], const int *nxv, const int *nyv,
              const int *ix1, const int *ix2, const int *iy1,
              const int *iy2, const float x[], const int *ioff,
              const float *bias, const int *center, const float ylims[]);
void  pgcirc_(const float *xcent, const float *ycent,
              const float *radius);
void  pgarro_(const float *x1, const float *y1,
              const float *x2, const float *y2);
void  pgbin_(const int *nbin, const float x[], const float data[],
             const int *center);
void  pgvect_(const float a[], const float b[], const int *idim,
              const int *jdim, const int *i1, const int *i2,
              const int *j1, const int *j2, const float *c,
              const int *nc, const float tr[], const float *blank);
void  pgfunx_(float (*fy)(const float *), const int *n,
              const float *xmin, const float *xmax, const int *pgflag);
void  pgfuny_(float (*fx)(const float *), const int *n,
              const float *ymin, const float *ymax, const int *pgflag);
void  pgfunt_(float (*fx)(const float *), float (*fy)(const float *),
              const int *n, const float *tmin, const float *tmax,
              const int *pgflag);
void  pgiden_(void);
void  pgldev_(void);
void  pgsave_(void);
void  pgunsa_(void);
void  pgscrl_(const float *dx, const float *dy);
void  pgshls_(const int *ci, const float *ch, const float *cl,
              const float *cs);
void  pgqcr_(const int *ci, float *cr, float *cg, float *cb);
void  pgaxlg_(const char *opt, const float *x1, const float *y1,
              const float *x2, const float *y2, const float *v1,
              const float *v2, const float *step, const float *dmajl,
              const float *dmajr, const float *fmin, const float *disp,
              const float *orient, int opt_len);
void  pgtick_(const float *x1, const float *y1, const float *x2,
              const float *y2, const float *v, const float *tikl,
              const float *tikr, const float *disp, const float *orient,
              const char *str, int str_len);
void  grscrl_(const int *dx, const int *dy);
void  grxrgb_(const float *h, const float *l, const float *s,
              float *r, float *g, float *b);
void  grqcr_(const int *ci, float *cr, float *cg, float *cb);
void  grmsg_(const char *text, int text_len);
void  pgrnge_(const float *x1, const float *x2,
              float *xlo, float *xhi);
void  pgqcol_(int *ci1, int *ci2);
int   pgband_(const int *mode, const int *posn, const float *xref,
              const float *yref, float *x, float *y, char *ch, int ch_len);
int   pgcurs_(float *x, float *y, char *ch, int ch_len);
int   pglcur_(const int *n, const float *x, const float *y, int *npt,
              int ch_len);
int   pgolin_(const int *n, const float *x, const float *y, int *npt,
              int ch_len);
int   pgncur_(const int *n, const float *x, const float *y, int *npt,
              int ch_len);
void  pgcont_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float c[], const int *nc, const float tr[]);
void  pgconx_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float c[], const int *nc,
              void (*plot)(const int *, const float *, const float *,
                           const float *));
void  pgcons_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float c[], const int *nc, const float tr[]);
void  pgconb_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float c[], const int *nc, const float tr[],
              const float *blank);
void  pgconf_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *c1, const float *c2, const float tr[]);
void  pgconl_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *c, const float tr[], const char *label,
              const int *intval, const int *minint, int label_len);
void  pgcp_(const int *k, const float *x, const float *y, const float *z);
void  pgaxis_(const char *opt, const float *x1, const float *y1,
              const float *x2, const float *y2, const float *v1,
              const float *v2, const float *step, const int *nsub,
              const float *dmajl, const float *dmajr, const float *fmin,
              const float *disp, const float *orient, int opt_len);
void  pgetxt_(void);
void  pgcl_(const int *k, const float *x, const float *y, const float *z);
void  grpixl_(const int ia[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *x1, const float *x2, const float *y1,
              const float *y2);
void  pgqtxt_(const float *x, const float *y, const float *angle,
              const float *fjust, const char *text, float xbox[],
              float ybox[], int text_len);
void  pggray_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *fg, const float *bg, const float tr[]);
void  pgimag_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *a1, const float *a2, const float tr[]);
void  pgctab_(const float l[], const float r[], const float g[],
              const float b[], const int *nc, const float *contr,
              const float *bright);
void  pgwedg_(const char *side, const float *disp, const float *width,
              const float *fg, const float *bg, const char *label,
              int side_len, int label_len);
void  grgray_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *fg, const float *bg, const float pa[],
              const int *minind, const int *maxind, const int *itrans);
void  grimg0_(const float a[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *a1, const float *a2, const float pa[],
              const int *minind, const int *maxind, const int *mode);
void  grpixl_(const int ia[], const int *idim, const int *jdim,
              const int *i1, const int *i2, const int *j1, const int *j2,
              const float *x1, const float *x2, const float *y1,
              const float *y2);

#ifdef __cplusplus
}
#endif

#endif /* PGPLOT_PGPROT_H */
