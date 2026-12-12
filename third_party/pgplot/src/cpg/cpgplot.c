/* cpgplot.c -- C binding wrappers for PGPLOT (C11 rewrite).
 * Each cpgXXX() function is a thin wrapper that calls the underlying
 * Fortran-ABI pgXXX_() function with correct hidden string lengths.
 * Signatures match the original pgbind-generated cpgplot.c exactly. */
#include <string.h>
#include <math.h>
#include "pgplot/cpgplot.h"

/* Fortran ABI prototypes (defined in libpgplot) */
extern void pgarro_(const float *, const float *, const float *, const float *);
extern void pgask_(const int *);
extern void pgaxis_(const char *, const float *, const float *,
                    const float *, const float *, const float *,
                    const float *, const float *, const int *,
                    const float *, const float *, const float *,
                    const float *, const float *, int);
extern int pgband_(const int *, const int *, const float *, const float *,
                   float *, float *, char *, int);
extern void pgbbuf_(void);
extern int pgbeg_(const int *, const char *, const int *, const int *, int);
extern void pgbin_(const int *, const float *, const float *, const int *);
extern void pgbox_(const char *, const float *, const int *,
                   const char *, const float *, const int *, int, int);
extern void pgcirc_(const float *, const float *, const float *);
extern void pgclos_(void);
extern void pgconb_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const int *, const float *, const float *);
extern void pgconf_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *,
                    const float *, const float *, const float *);
extern void pgconl_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const float *, const char *, const int *, const int *,
                    int);
extern void pgcons_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const int *, const float *);
extern void pgcont_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const int *, const float *);
extern void pgctab_(const float *, const float *, const float *,
                    const float *, const int *, const float *,
                    const float *);
extern int pgcurs_(float *, float *, char *, int);
extern void pgdraw_(const float *, const float *);
extern void pgebuf_(void);
extern void pgend_(void);
extern void pgenv_(const float *, const float *, const float *,
                   const float *, const int *, const int *);
extern void pgeras_(void);
extern void pgerr1_(const int *, const float *, const float *,
                    const float *, const float *);
extern void pgerrb_(const int *, const int *, const float *, const float *,
                    const float *, const float *);
extern void pgerrx_(const int *, const float *, const float *,
                    const float *, const float *);
extern void pgerry_(const int *, const float *, const float *,
                    const float *, const float *);
extern void pgetxt_(void);
extern void pggray_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const float *, const float *);
extern void pghi2d_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const int *, const float *, const int *, float *);
extern void pghist_(const int *, const float *, const float *,
                    const float *, const int *, const int *);
extern void pgiden_(void);
extern void pgimag_(const float *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const float *, const float *);
extern void pglab_(const char *, const char *, const char *, int, int, int);
extern int pglcur_(const int *, const float *, const float *, int *, int);
extern void pgldev_(void);
extern void pglen_(const int *, const char *, float *, float *, int);
extern void pgline_(const int *, const float *, const float *);
extern void pgmove_(const float *, const float *);
extern void pgmtxt_(const char *, const float *, const float *,
                    const float *, const char *, int, int);
extern int pgncur_(const int *, const float *, const float *,
                   int *, int *);
extern void pgnumb_(const int *, const int *, const int *, char *,
                    int *, int);
extern int pgolin_(const int *, const float *, const float *, int *, int *);
extern int pgopen_(const char *, int);
extern void pgpage_(void);
extern void pgpanl_(const int *, const int *);
extern void pgpap_(const float *, const float *);
extern void pgpixl_(const int *, const int *, const int *, const int *,
                    const int *, const int *, const int *, const float *,
                    const float *, const float *, const float *);
extern void pgpoly_(const int *, const float *, const float *);
extern void pgpt1_(const float *, const float *, const int *);
extern void pgpt_(const int *, const float *, const float *, const int *);
extern void pgptxt_(const float *, const float *, const float *,
                    const float *, const char *, int);
extern void pgqah_(int *, float *, float *);
extern void pgqcf_(int *);
extern void pgqch_(float *);
extern void pgqci_(int *);
extern void pgqcir_(int *, int *);
extern void pgqclp_(int *);
extern void pgqcol_(int *, int *);
extern void pgqcr_(const int *, float *, float *, float *);
extern void pgqcs_(const int *, float *, float *);
extern void pgqdt_(const int *, char *, int *, char *, int *, int *,
                   int, int);
extern void pgqfs_(int *);
extern void pgqhs_(float *, float *, float *);
extern void pgqid_(int *);
extern void pgqinf_(const char *, char *, int *, int, int);
extern void pgqitf_(int *);
extern void pgqls_(int *);
extern void pgqlw_(int *);
extern void pgqndt_(int *);
extern void pgqpos_(float *, float *);
extern void pgqtbg_(int *);
extern void pgqtxt_(const float *, const float *, const float *,
                    const float *, const char *, float *, float *, int);
extern void pgqvp_(const int *, float *, float *, float *, float *);
extern void pgqvsz_(const int *, float *, float *, float *, float *);
extern void pgqwin_(float *, float *, float *, float *);
extern void pgrect_(const float *, const float *, const float *,
                    const float *);
extern float pgrnd_(const float *, int *);
extern void pgrnge_(const float *, const float *, float *, float *);
extern void pgsah_(const int *, const float *, const float *);
extern void pgsave_(void);
extern void pgunsa_(void);
extern void pgscf_(const int *);
extern void pgsch_(const float *);
extern void pgsci_(const int *);
extern void pgscir_(const int *, const int *);
extern void pgsclp_(const int *);
extern void pgscr_(const int *, const float *, const float *,
                   const float *);
extern void pgscrl_(const float *, const float *);
extern void pgscrn_(const int *, const char *, int *, int);
extern void pgsfs_(const int *);
extern void pgshls_(const int *, const float *, const float *,
                    const float *);
extern void pgshs_(const float *, const float *, const float *);
extern void pgsitf_(const int *);
extern void pgslct_(const int *);
extern void pgsls_(const int *);
extern void pgslw_(const int *);
extern void pgstbg_(const int *);
extern void pgsubp_(const int *, const int *);
extern void pgsvp_(const float *, const float *, const float *,
                   const float *);
extern void pgswin_(const float *, const float *, const float *,
                    const float *);
extern void pgtbox_(const char *, const float *, const int *,
                    const char *, const float *, const int *, int, int);
extern void pgtext_(const float *, const float *, const char *, int);
extern void pgtick_(const float *, const float *, const float *,
                    const float *, const float *, const float *,
                    const float *, const float *, const float *,
                    const char *, int);
extern void pgupdt_(void);
extern void pgvect_(const float *, const float *, const int *, const int *,
                    const int *, const int *, const int *, const int *,
                    const float *, const int *, const float *,
                    const float *);
extern void pgvsiz_(const float *, const float *, const float *,
                    const float *);
extern void pgvstd_(void);
extern void pgwedg_(const char *, const float *, const float *,
                    const float *, const float *, const char *, int, int);
extern void pgwnad_(const float *, const float *, const float *,
                    const float *);

/* ---- wrappers ---- */

void cpgarro(float x1, float y1, float x2, float y2) {
    pgarro_(&x1, &y1, &x2, &y2);
}

void cpgask(Logical flag) {
    pgask_(&flag);
}

void cpgaxis(const char *opt, float x1, float y1, float x2, float y2,
             float v1, float v2, float step, int nsub, float dmajl,
             float dmajr, float fmin, float disp, float orient) {
    pgaxis_(opt, &x1, &y1, &x2, &y2, &v1, &v2, &step, &nsub,
            &dmajl, &dmajr, &fmin, &disp, &orient, strlen(opt));
}

int cpgband(int mode, int posn, float xref, float yref, float *x,
            float *y, char *ch_scalar) {
    int ret;
    char ch = '\0';
    ret = pgband_(&mode, &posn, &xref, &yref, x, y, &ch, 1);
    *ch_scalar = ch;
    return ret;
}

void cpgbbuf(void) { pgbbuf_(); }

int cpgbeg(int unit, const char *file, int nxsub, int nysub) {
    return pgbeg_(&unit, file, &nxsub, &nysub, strlen(file));
}

void cpgbin(int nbin, const float *x, const float *data, Logical center) {
    pgbin_(&nbin, x, data, &center);
}

void cpgbox(const char *xopt, float xtick, int nxsub,
            const char *yopt, float ytick, int nysub) {
    pgbox_(xopt, &xtick, &nxsub, yopt, &ytick, &nysub,
           strlen(xopt), strlen(yopt));
}

void cpgcirc(float xcent, float ycent, float radius) {
    pgcirc_(&xcent, &ycent, &radius);
}

void cpgclos(void) { pgclos_(); }

void cpgconb(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, const float *c, int nc, const float *tr,
             float blank) {
    pgconb_(a, &idim, &jdim, &i1, &i2, &j1, &j2, c, &nc, tr, &blank);
}

void cpgconf(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, float c1, float c2, const float *tr) {
    pgconf_(a, &idim, &jdim, &i1, &i2, &j1, &j2, &c1, &c2, tr);
}

void cpgconl(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, float c, const float *tr, const char *label,
             int intval, int minint) {
    pgconl_(a, &idim, &jdim, &i1, &i2, &j1, &j2, &c, tr, label,
            &intval, &minint, strlen(label));
}

void cpgcons(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, const float *c, int nc, const float *tr) {
    pgcons_(a, &idim, &jdim, &i1, &i2, &j1, &j2, c, &nc, tr);
}

void cpgcont(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, const float *c, int nc, const float *tr) {
    pgcont_(a, &idim, &jdim, &i1, &i2, &j1, &j2, c, &nc, tr);
}

void cpgctab(const float *l, const float *r, const float *g,
             const float *b, int nc, float contra, float bright) {
    pgctab_(l, r, g, b, &nc, &contra, &bright);
}

int cpgcurs(float *x, float *y, char *ch_scalar) {
    return pgcurs_(x, y, ch_scalar, 1);
}

void cpgdraw(float x, float y) { pgdraw_(&x, &y); }
void cpgebuf(void) { pgebuf_(); }
void cpgend(void) { pgend_(); }

void cpgenv(float xmin, float xmax, float ymin, float ymax, int just,
            int axis) {
    pgenv_(&xmin, &xmax, &ymin, &ymax, &just, &axis);
}

void cpgeras(void) { pgeras_(); }

void cpgerr1(int dir, float x, float y, float e, float t) {
    pgerr1_(&dir, &x, &y, &e, &t);
}

void cpgerrb(int dir, int n, const float *x, const float *y,
             const float *e, float t) {
    pgerrb_(&dir, &n, x, y, e, &t);
}

void cpgerrx(int n, const float *x1, const float *x2, const float *y,
             float t) {
    pgerrx_(&n, x1, x2, y, &t);
}

void cpgerry(int n, const float *x, const float *y1, const float *y2,
             float t) {
    pgerry_(&n, x, y1, y2, &t);
}

void cpgetxt(void) { pgetxt_(); }

void cpggray(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, float fg, float bg, const float *tr) {
    pggray_(a, &idim, &jdim, &i1, &i2, &j1, &j2, &fg, &bg, tr);
}

void cpghi2d(const float *data, int nxv, int nyv, int ix1, int ix2,
             int iy1, int iy2, const float *x, int ioff, float bias,
             Logical center, float *ylims) {
    pghi2d_(data, &nxv, &nyv, &ix1, &ix2, &iy1, &iy2, x, &ioff, &bias,
            &center, ylims);
}

void cpghist(int n, const float *data, float datmin, float datmax,
             int nbin, int pgflag) {
    pghist_(&n, data, &datmin, &datmax, &nbin, &pgflag);
}

void cpgiden(void) { pgiden_(); }

void cpgimag(const float *a, int idim, int jdim, int i1, int i2,
             int j1, int j2, float a1, float a2, const float *tr) {
    pgimag_(a, &idim, &jdim, &i1, &i2, &j1, &j2, &a1, &a2, tr);
}

void cpglab(const char *xlbl, const char *ylbl, const char *toplbl) {
    pglab_(xlbl, ylbl, toplbl, strlen(xlbl), strlen(ylbl), strlen(toplbl));
}

void cpglcur(int maxpt, int *npt, float *x, float *y) {
    pglcur_(&maxpt, x, y, npt, 0);
}

void cpgldev(void) { pgldev_(); }

void cpglen(int units, const char *string, float *xl, float *yl) {
    pglen_(&units, string, xl, yl, strlen(string));
}

void cpgline(int n, const float *xpts, const float *ypts) {
    pgline_(&n, xpts, ypts);
}

void cpgmove(float x, float y) { pgmove_(&x, &y); }

void cpgmtxt(const char *side, float disp, float coord, float fjust,
             const char *text) {
    pgmtxt_(side, &disp, &coord, &fjust, text, strlen(side), strlen(text));
}

void cpgncur(int maxpt, int *npt, float *x, float *y, int symbol) {
    pgncur_(&maxpt, x, y, npt, &symbol);
}

void cpgnumb(int mm, int pp, int form, char *string, int *string_length) {
    pgnumb_(&mm, &pp, &form, string, string_length,
            *string_length > 0 ? *string_length : 20);
}

void cpgolin(int maxpt, int *npt, float *x, float *y, int symbol) {
    pgolin_(&maxpt, x, y, npt, &symbol);
}

int cpgopen(const char *device) {
    return pgopen_(device, strlen(device));
}

void cpgpage(void) { pgpage_(); }
void cpgpanl(int nxc, int nyc) { pgpanl_(&nxc, &nyc); }
void cpgpap(float width, float aspect) { pgpap_(&width, &aspect); }

void cpgpixl(const int *ia, int idim, int jdim, int i1, int i2,
             int j1, int j2, float x1, float x2, float y1, float y2) {
    pgpixl_(ia, &idim, &jdim, &i1, &i2, &j1, &j2, &x1, &x2, &y1, &y2);
}

void cpgpnts(int n, const float *x, const float *y, const int *symbol,
             int ns) {
    /* PGPNTS is PGPPT with different args in the original; we use PGPT */
    (void)ns;
    pgpt_(&n, x, y, symbol);
}

void cpgpoly(int n, const float *xpts, const float *ypts) {
    pgpoly_(&n, xpts, ypts);
}

void cpgpt1(float xpt, float ypt, int symbol) {
    pgpt1_(&xpt, &ypt, &symbol);
}

void cpgpt(int n, const float *xpts, const float *ypts, int symbol) {
    pgpt_(&n, xpts, ypts, &symbol);
}

void cpgptxt(float x, float y, float angle, float fjust,
             const char *text) {
    pgptxt_(&x, &y, &angle, &fjust, text, strlen(text));
}

void cpgqah(int *fs, float *angle, float *barb) { pgqah_(fs, angle, barb); }
void cpgqcf(int *font) { pgqcf_(font); }
void cpgqch(float *size) { pgqch_(size); }
void cpgqci(int *ci) { pgqci_(ci); }
void cpgqcir(int *icilo, int *icihi) { pgqcir_(icilo, icihi); }
void cpgqclp(int *state) { pgqclp_(state); }
void cpgqcol(int *ci1, int *ci2) { pgqcol_(ci1, ci2); }
void cpgqcr(int ci, float *cr, float *cg, float *cb) {
    pgqcr_(&ci, cr, cg, cb);
}
void cpgqcs(int units, float *xch, float *ych) { pgqcs_(&units, xch, ych); }

void cpgqdt(int n, char *type, int *type_length, char *descr,
            int *descr_length, int *inter) {
    pgqdt_(&n, type, type_length, descr, descr_length, inter,
           *type_length > 0 ? *type_length : 16,
           *descr_length > 0 ? *descr_length : 64);
}

void cpgqfs(int *fs) { pgqfs_(fs); }
void cpgqhs(float *angle, float *sepn, float *phase) {
    pgqhs_(angle, sepn, phase);
}
void cpgqid(int *id) { pgqid_(id); }

void cpgqinf(const char *item, char *value, int *value_length) {
    pgqinf_(item, value, value_length, strlen(item),
            *value_length > 0 ? *value_length : 64);
}

void cpgqitf(int *itf) { pgqitf_(itf); }
void cpgqls(int *ls) { pgqls_(ls); }
void cpgqlw(int *lw) { pgqlw_(lw); }
void cpgqndt(int *n) { pgqndt_(n); }
void cpgqpos(float *x, float *y) { pgqpos_(x, y); }
void cpgqtbg(int *tbci) { pgqtbg_(tbci); }

void cpgqtxt(float x, float y, float angle, float fjust,
             const char *text, float *xbox, float *ybox) {
    pgqtxt_(&x, &y, &angle, &fjust, text, xbox, ybox, strlen(text));
}

void cpgqvp(int units, float *x1, float *x2, float *y1, float *y2) {
    pgqvp_(&units, x1, x2, y1, y2);
}

void cpgqvsz(int units, float *x1, float *x2, float *y1, float *y2) {
    pgqvsz_(&units, x1, x2, y1, y2);
}

void cpgqwin(float *x1, float *x2, float *y1, float *y2) {
    pgqwin_(x1, x2, y1, y2);
}

void cpgrect(float x1, float x2, float y1, float y2) {
    pgrect_(&x1, &x2, &y1, &y2);
}

float cpgrnd(float x, int *nsub) { return pgrnd_(&x, nsub); }

void cpgrnge(float x1, float x2, float *xlo, float *xhi) {
    pgrnge_(&x1, &x2, xlo, xhi);
}

void cpgsah(int fs, float angle, float barb) {
    pgsah_(&fs, &angle, &barb);
}

void cpgsave(void) { pgsave_(); }
void cpgunsa(void) { pgunsa_(); }
void cpgscf(int font) { pgscf_(&font); }
void cpgsch(float size) { pgsch_(&size); }
void cpgsci(int ci) { pgsci_(&ci); }
void cpgscir(int icilo, int icihi) { pgscir_(&icilo, &icihi); }
void cpgsclp(int state) { pgsclp_(&state); }

void cpgscr(int ci, float cr, float cg, float cb) {
    pgscr_(&ci, &cr, &cg, &cb);
}

void cpgscrl(float dx, float dy) { pgscrl_(&dx, &dy); }

void cpgscrn(int ci, const char *name, int *ier) {
    pgscrn_(&ci, name, ier, strlen(name));
}

void cpgsfs(int fs) { pgsfs_(&fs); }

void cpgshls(int ci, float ch, float cl, float cs) {
    pgshls_(&ci, &ch, &cl, &cs);
}

void cpgshs(float angle, float sepn, float phase) {
    pgshs_(&angle, &sepn, &phase);
}

void cpgsitf(int itf) { pgsitf_(&itf); }
void cpgslct(int id) { pgslct_(&id); }
void cpgsls(int ls) { pgsls_(&ls); }
void cpgslw(int lw) { pgslw_(&lw); }
void cpgstbg(int tbci) { pgstbg_(&tbci); }
void cpgsubp(int nxsub, int nysub) { pgsubp_(&nxsub, &nysub); }

void cpgsvp(float xleft, float xright, float ybot, float ytop) {
    pgsvp_(&xleft, &xright, &ybot, &ytop);
}

void cpgswin(float x1, float x2, float y1, float y2) {
    pgswin_(&x1, &x2, &y1, &y2);
}

void cpgtbox(const char *xopt, float xtick, int nxsub,
             const char *yopt, float ytick, int nysub) {
    pgtbox_(xopt, &xtick, &nxsub, yopt, &ytick, &nysub,
            strlen(xopt), strlen(yopt));
}

void cpgtext(float x, float y, const char *text) {
    pgtext_(&x, &y, text, strlen(text));
}

void cpgtick(float x1, float y1, float x2, float y2, float v,
             float tikl, float tikr, float disp, float orient,
             const char *str) {
    pgtick_(&x1, &y1, &x2, &y2, &v, &tikl, &tikr, &disp, &orient,
            str, strlen(str));
}

void cpgupdt(void) { pgupdt_(); }

void cpgvect(const float *a, const float *b, int idim, int jdim,
             int i1, int i2, int j1, int j2, float c, int nc,
             const float *tr, float blank) {
    pgvect_(a, b, &idim, &jdim, &i1, &i2, &j1, &j2, &c, &nc, tr, &blank);
}

void cpgvsiz(float xleft, float xright, float ybot, float ytop) {
    pgvsiz_(&xleft, &xright, &ybot, &ytop);
}

void cpgvstd(void) { pgvstd_(); }

void cpgwedg(const char *side, float disp, float width, float fg,
             float bg, const char *label) {
    pgwedg_(side, &disp, &width, &fg, &bg, label,
            strlen(side), strlen(label));
}

void cpgwnad(float x1, float x2, float y1, float y2) {
    pgwnad_(&x1, &x2, &y1, &y2);
}
