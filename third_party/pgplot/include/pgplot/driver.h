/*
 * pgplot/driver.h -- formalized device driver interface.
 *
 * The original PGPLOT drivers export a single Fortran routine
 *     XXDRIV(IFUNC, RBUF, NBUF, CHR, LCHR [, MODE])
 * dispatched through a build-time generated jump table (grexec.f).
 * This header formalizes that implicit ABI as an explicit C contract:
 * each driver provides one pg_driver_fn plus its device-type names,
 * and drivers/registry.c holds the static dispatch table.
 *
 * Opcode semantics follow the reference implementations
 * drivers/psdriv.f and drivers/xwdriv.c of pgplot 5.2.2.
 */
#ifndef PGPLOT_DRIVER_H
#define PGPLOT_DRIVER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Device driver opcodes. */
enum {
    PG_DRV_DEVNAME    = 1,  /* return device-type name (per MODE variant) */
    PG_DRV_PHYSICAL   = 2,  /* physical extent + color-index range (RBUF 1-6) */
    PG_DRV_RESOLUTION = 3,  /* device resolution (RBUF 1-3) */
    PG_DRV_CAPABILITIES = 4,/* capability string in CHR (12 chars max;
                               position 12 = 'T' for native text) */
    PG_DRV_FILENAME   = 5,  /* default file name */
    PG_DRV_DEFSIZE    = 6,  /* default physical size in inches */
    PG_DRV_DEFMISC    = 7,  /* miscellaneous defaults (RBUF 1-4) */
    PG_DRV_SELECTPLOT = 8,  /* select plot */
    PG_DRV_OPEN       = 9,  /* open workstation */
    PG_DRV_CLOSE      = 10, /* close workstation */
    PG_DRV_BEGINPIC   = 11, /* begin picture (clear/display) */
    PG_DRV_DRAWLINE   = 12, /* draw single line segment (4 coords) */
    PG_DRV_DRAWDOT    = 13, /* draw dot at point */
    PG_DRV_ENDPIC     = 14, /* end picture */
    PG_DRV_SETCI      = 15, /* select color index */
    PG_DRV_FLUSH      = 16, /* flush pending output */
    PG_DRV_CURSOR     = 17, /* read cursor (with band option) */
    PG_DRV_ERASETEXT  = 18, /* erase last text (alpha screen) */
    PG_DRV_SETLSTYLE  = 19, /* set line style */
    PG_DRV_POLYFILL   = 20, /* polygon fill: first call passes vertex count,
                               one call per subsequent vertex */
    PG_DRV_SETCREP    = 21, /* set color representation (ci, r, g, b) */
    PG_DRV_SETLW      = 22, /* set line width */
    PG_DRV_ESCAPE     = 23, /* driver-specific escape */
    PG_DRV_FILLRECT   = 24, /* fill rectangle (4 coords) */
    PG_DRV_PIXELLINE  = 26, /* line of pixels (image transfer) */
    PG_DRV_MARKER     = 28, /* draw marker */
    PG_DRV_QCREP      = 29, /* query color representation */
    PG_DRV_SCROLL     = 30, /* scroll rectangle */
    PG_DRV_TEXTGLYPH  = 31  /* native text glyph: RBUF = {x, y, angle in
                               degrees, cap height, font 1-4, character
                               code, measure-only flag}. Draw one glyph
                               at (x,y) with the current color (or only
                               measure it when RBUF[6] != 0); return its
                               advance width in RBUF[0] and NBUF=1.
                               NBUF=0 means the driver cannot render
                               this glyph; the core falls back to
                               Hershey strokes. */
};

/* Capacity of the CHR buffer passed across the driver interface. */
#define PG_DRV_CHR_CAP 64

/*
 * Driver entry point. Signature mirrors the original Fortran convention
 * with explicit argument-passing:
 *   ifunc  -- opcode (one of the PG_DRV_* values above)
 *   rbuf   -- REAL input/output array (float, matching REAL*4)
 *   nbuf   -- number of valid elements in rbuf (in/out)
 *   chr    -- character buffer, Fortran fixed-length semantics
 *   lchr   -- length of data in chr (in/out)
 *   chr_cap-- capacity of chr
 *   mode   -- driver variant selector (0 when the driver has 1 variant)
 */
typedef void (*pg_driver_fn)(const int *ifunc, float *rbuf, int *nbuf,
                             char *chr, int *lchr, int chr_cap,
                             const int *mode);

/* A driver: device-type names (e.g. "PS", "CPS", "VPS", "VCPS") and
 * the single entry point handling all variants via *mode. */
#define PG_DRIVER_MAX_VARIANTS 4
typedef struct pg_driver {
    const char  *devnames[PG_DRIVER_MAX_VARIANTS]; /* NULL-terminated */
    pg_driver_fn fn;
} pg_driver;

/* Static dispatch table (replaces the generated grexec.f jump table).
 * Order defines device numbers reported by PGQDT and must match the
 * original BUILT_DRIVERS ordering for a like-for-like configuration. */
extern const pg_driver *const pg_driver_table[];
extern const int pg_driver_count;

#ifdef __cplusplus
}
#endif

#endif /* PGPLOT_DRIVER_H */
