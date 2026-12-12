/* registry.c -- driver dispatch table.
 * Replaces the build-time generated grexec.f jump table of the
 * original. Drivers are appended in the original BUILT_DRIVERS order
 * as they are ported; device numbers therefore depend on the driver
 * set, exactly as in the original (where the order also followed the
 * configure-time BUILT_DRIVERS list).
 *
 * Original default order (gfortran/Linux configure output):
 *   1 EXDRIV  2 EXDRIV  3 PGDRIV  4 CADRIV  5 HGDRIV  6 LXDRIV
 *   7 HIDRIV  8 PSDRIV  ...      (NULL is slot 12 in the full build)
 * Until each driver is ported, only the NULL driver is registered. */
#include "pgprot.h"
#include "pgplot/pgplot_config.h"

#if PGPLOT_WITH_PNG
void pndriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
#endif
void pdfdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
#if PGPLOT_WITH_X11
void xwdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
#endif
#if PGPLOT_WITH_SDL
void sdldriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode);
#endif
#if PGPLOT_WITH_WG
void wgdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
#endif
void ppdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
void gidriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
void lxdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
void cgdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode);
#include "pgplot/driver.h"

#include <stddef.h>

static const pg_driver nudriv_driver = {
    { "NULL", NULL, NULL, NULL },
    nuldriv_
};

/* PSDRIV occupies four consecutive slots (MODE 1..4 selects
 * landscape/portrait x mono/color), as in the generated grexec.f. */
static const pg_driver psdriv_driver = {
    { "PS", "VPS", "CPS", "VCPS" },
    psdriv_
};

#if PGPLOT_WITH_PNG
static const pg_driver pndriv_driver = {
    { "PNG", "TPNG", NULL, NULL },
    pndriv_
};
#endif

#if PGPLOT_WITH_SDL
static const pg_driver sdldriv_driver = {
    { "SDL", NULL, NULL, NULL },
    sdldriv_
};
#endif

static const pg_driver pdfdriv_driver = {
    { "PDF", NULL, NULL, NULL },
    pdfdriv_
};

/* X11 window: two consecutive slots -> mode 1 (/XWINDOW) and mode 2
 * (/XSERVE, accepted as an alias of the same single-process window). */
#if PGPLOT_WITH_X11
static const pg_driver xwdriv_driver = {
    { "XWINDOW", NULL, NULL, NULL },
    xwdriv_
};
static const pg_driver xwserve_driver = {
    { "XSERVE", NULL, NULL, NULL },
    xwdriv_
};
#endif

static const pg_driver ppdriv_driver = {
    { "PPM", "VPPM", NULL, NULL },
    ppdriv_
};

static const pg_driver gidriv_driver = {
    { "GIF", "VGIF", NULL, NULL },
    gidriv_
};

static const pg_driver lxdriv_driver = {
    { "LATEX", NULL, NULL, NULL },
    lxdriv_
};

static const pg_driver cgdriv_driver = {
    { "CGM", "CGMD", NULL, NULL },
    cgdriv_
};

/* Windows GDI window: single-process, no helper daemon, no external
 * dependencies (user32/gdi32 ship with the OS). */
#if PGPLOT_WITH_WG
static const pg_driver wgdriv_driver = {
    { "WG", NULL, NULL, NULL },
    wgdriv_
};
#endif

const pg_driver *const pg_driver_table[] = {
    &nudriv_driver,
    &psdriv_driver,
    &psdriv_driver,
    &psdriv_driver,
    &psdriv_driver,
#if PGPLOT_WITH_PNG
    &pndriv_driver,
    &pndriv_driver,
#endif
#if PGPLOT_WITH_SDL
    &sdldriv_driver,
#endif
    &pdfdriv_driver,
#if PGPLOT_WITH_X11
    &xwdriv_driver,
    &xwserve_driver,
#endif
    &ppdriv_driver,
    &ppdriv_driver,
    &gidriv_driver,
    &gidriv_driver,
    &lxdriv_driver,
    &cgdriv_driver,
    &cgdriv_driver,
#if PGPLOT_WITH_WG
    &wgdriv_driver,
#endif
};

const int pg_driver_count =
    (int)(sizeof(pg_driver_table) / sizeof(pg_driver_table[0]));
