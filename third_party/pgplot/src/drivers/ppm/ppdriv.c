/* ppdriv.c -- PGPLOT PPM (Portable Pixel Map, P6) driver.
 * Port of drivers/ppdriv.f.in; rendering through the shared analytic-
 * coverage engine (raster_aa.h).
 *
 * Devices: /PPM (landscape, default 1700x1360) and /VPPM (portrait).
 * Default file pgplot.ppm; a '#' in the device name is replaced by the
 * page number; later pages otherwise become name_N (via the 'pgplot#'
 * fallback when the name has no '#').
 * Environment: PGPLOT_PPM_WIDTH / PGPLOT_PPM_HEIGHT (pixels, >= 8).
 * Resolution model: dpi = 170 * width/1700, so the plot's physical
 * width stays 10 inches whatever the pixel dimensions.  Line widths,
 * polygon fill and dashes go through the analytic engine (native thick
 * lines, capability 'T'); text stays Hershey strokes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pgprot.h"
#include "pgstr.h"
#include "raster_aa.h"

#define PP_DWD 1700
#define PP_DHT 1360
#define PP_BASE_WIDTH  1700
#define PP_BASE_DPI    170.0f
#define PP_MAXCOLORS 256
#define PP_CAPABILITIES "HNNATRPNYNNN"

static const char *pp_ltype =
    "PPM   (Portable Pixel Map file, landscape orientation)";
static const char *pp_ptype =
    "VPPM  (Portable Pixel Map file, portrait orientation)";
static const char *pp_defnam = "pgplot.ppm";

static FILE *pp_unit;
static pnr_ctx pp_rc;
static int   pp_npict;
static int   pp_state;
static char  pp_filenm[128];
static int   pp_filenmlen;
static int   pp_first = 1;
static float pp_dpi = PP_BASE_DPI;

/* Polygon fill state (GRFA contract, opcode 20). */
static int   pp_npts, pp_ptgot;
static float pp_vx[256], pp_vy[256];

static void pp_init(void)
{
    static const int cdeflt[16][3] = {
        {   0,   0,   0 }, { 255, 255, 255 }, { 255,   0,   0 },
        {   0, 255,   0 }, {   0,   0, 255 }, {   0, 255, 255 },
        { 255,   0, 255 }, { 255, 255,   0 }, { 255, 128,   0 },
        { 128, 255,   0 }, {   0, 255, 128 }, {   0, 128, 255 },
        { 128,   0, 255 }, { 255,   0, 128 }, {  85,  85,  85 },
        { 170, 170, 170 }
    };
    int i;
    if (!pp_first)
        return;
    pp_first = 0;
    for (i = 0; i < 16; i++)
        pnr_set_crep(&pp_rc, i, cdeflt[i][0] / 255.0f,
                     cdeflt[i][1] / 255.0f, cdeflt[i][2] / 255.0f);
    for (i = 16; i < PP_MAXCOLORS; i++)
        pnr_set_crep(&pp_rc, i, 128.0f / 255.0f, 128.0f / 255.0f,
                     128.0f / 255.0f);
}

/* Name for page NP: '#' -> page number; otherwise "_N" appended;
 * otherwise the default pgplot#.ppm. */
static void pp_page_name(int np, char *out, int outsz)
{
    const char *hash = strchr(pp_filenm, '#');
    int n;

    if (hash != NULL) {
        int pre = (int)(hash - pp_filenm);
        n = snprintf(out, (size_t)outsz, "%.*s%d%s", pre, pp_filenm, np,
                     hash + 1);
    } else if (np == 1) {
        snprintf(out, (size_t)outsz, "%.*s", pp_filenmlen, pp_filenm);
        return;
    } else if (pp_filenmlen + 2 <= (int)sizeof(pp_filenm)) {
        n = snprintf(out, (size_t)outsz, "%.*s_%d", pp_filenmlen,
                     pp_filenm, np);
    } else {
        n = snprintf(out, (size_t)outsz, "pgplot%d.ppm", np);
    }
    (void)n;
    {
        char msg[200];
        int ml = snprintf(msg, sizeof(msg),
                          "Writing new PPM image as: %s", out);
        grwarn_(msg, ml);
    }
}

/* Write the P6 file header + pixel data, then close the unit.  The
 * engine buffer has row 0 at the bottom; PPM rows start at the top. */
static int pp_write_image(void)
{
    char head[160];
    int i, n;
    unsigned char *row;
    int bad = 0;

    {
        char user[64];
        int ul;
        char date[64];
        int dl;
        gruser_(user, &ul, (int)sizeof(user));
        ul = grtrim_(user, (int)sizeof(user));
        grdate_(date, &dl, (int)sizeof(date));
        dl = grtrim_(date, (int)sizeof(date));
        n = snprintf(head, sizeof(head),
                     "P6 # PGPLOT PPM image %.*s %.*s\n%5d %5d\n%3d\n",
                     ul, user, dl, date, pp_rc.w, pp_rc.h, 255);
    }
    if (fwrite(head, 1, (size_t)n, pp_unit) != (size_t)n)
        bad = 1;
    row = malloc((size_t)pp_rc.w * 3);
    if (row == NULL)
        return 0;
    for (i = pp_rc.h - 1; i >= 0 && !bad; i--) {
        const unsigned char *src = &pp_rc.px[(size_t)i * pp_rc.w * 4];
        int x;
        for (x = 0; x < pp_rc.w; x++) {
            row[x * 3 + 0] = src[x * 4 + 0];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 2];
        }
        if (fwrite(row, 1, (size_t)pp_rc.w * 3, pp_unit) !=
            (size_t)pp_rc.w * 3)
            bad = 1;
    }
    free(row);
    if (bad) {
        grwarn_("Failed writing PPM data", 24);
        return 0;
    }
    return 1;
}

void ppdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    pp_init();

    switch (*ifunc) {
    case 1:
        if (*mode == 1) {
            pgstr_assign(chr, chr_cap, pp_ltype, (int)strlen(pp_ltype));
            *lchr = (int)strlen(pp_ltype);
        } else if (*mode == 2) {
            pgstr_assign(chr, chr_cap, pp_ptype, (int)strlen(pp_ptype));
            *lchr = (int)strlen(pp_ptype);
        } else {
            grwarn_("Requested MODE not implemented in PPM driver", 42);
        }
        return;

    case 2:
        rbuf[0] = 0.0f; rbuf[1] = -1.0f;
        rbuf[2] = 0.0f; rbuf[3] = -1.0f;
        rbuf[4] = 0.0f; rbuf[5] = 255.0f;
        *nbuf = 6;
        return;

    case 3:
        rbuf[0] = pp_dpi; rbuf[1] = pp_dpi; rbuf[2] = 1.0f;
        *nbuf = 3;
        return;

    case 4:
        pgstr_assign(chr, chr_cap, PP_CAPABILITIES,
                     (int)strlen(PP_CAPABILITIES));
        *lchr = (int)strlen(PP_CAPABILITIES);
        return;

    case 5:
        pgstr_assign(chr, chr_cap, pp_defnam, (int)strlen(pp_defnam));
        *lchr = (int)strlen(pp_defnam);
        return;

    case 6: {
        /* Environment size (portrait reorders at open); before open
         * report the landscape defaults. */
        int userw = PP_DWD, userh = PP_DHT, lv;
        char instr[80];
        grgenv_("PPM_WIDTH", instr, &lv, 9, (int)sizeof(instr));
        if (lv > 0) {
            int p = 1, v = grctoi_(instr, &p, lv);
            if (v >= 8) userw = v;
        }
        grgenv_("PPM_HEIGHT", instr, &lv, 10, (int)sizeof(instr));
        if (lv > 0) {
            int p = 1, v = grctoi_(instr, &p, lv);
            if (v >= 8) userh = v;
        }
        rbuf[0] = 0.0f;
        rbuf[1] = (float)(userw - 1);
        rbuf[2] = 0.0f;
        rbuf[3] = (float)(userh - 1);
        *nbuf = 4;
        return;
    }

    case 7:
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;

    case 8:
        return;

    case 9: { /* Open workstation */
        int userw = 0, userh = 0, lv;
        char instr[80];
        if (pp_state == 1) {
            grwarn_("a PGPLOT PPM file is already open", 36);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
            *nbuf = 2;
            return;
        }
        grgenv_("PPM_WIDTH", instr, &lv, 9, (int)sizeof(instr));
        if (lv > 0) {
            int p = 1;
            userw = grctoi_(instr, &p, lv);
        }
        grgenv_("PPM_HEIGHT", instr, &lv, 10, (int)sizeof(instr));
        if (lv > 0) {
            int p = 1;
            userh = grctoi_(instr, &p, lv);
        }
        if (*mode == 1) {
            pp_rc.w = PP_DWD;
            if (userw >= 8) pp_rc.w = userw;
            pp_rc.h = PP_DHT;
            if (userh >= 8) pp_rc.h = userh;
        } else {
            pp_rc.w = PP_DHT;
            if (userh >= 8) pp_rc.w = userh;
            pp_rc.h = PP_DWD;
            if (userw >= 8) pp_rc.h = userw;
        }
        /* dpi follows the requested width (landscape interpretation),
         * keeping the physical width at PP_BASE_WIDTH/PP_BASE_DPI. */
        {
            int wd = (userw >= 8) ? userw : PP_DWD;
            pp_dpi = PP_BASE_DPI * ((float)wd / (float)PP_BASE_WIDTH);
        }
        pp_rc.dpi = pp_dpi;
        pnr_set_lw_units(&pp_rc, 1);
        pp_npict = 1;
        pp_filenmlen = *lchr;
        if (pp_filenmlen > (int)sizeof(pp_filenm) - 1)
            pp_filenmlen = (int)sizeof(pp_filenm) - 1;
        memcpy(pp_filenm, chr, (size_t)pp_filenmlen);
        pp_filenm[pp_filenmlen] = '\0';
        {
            char name[160];
            pp_page_name(pp_npict, name, (int)sizeof(name));
            pp_unit = fopen(name, "wb");
        }
        if (pp_unit == NULL) {
            grwarn_("Cannot open output file for PPM plot", 38);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
        } else {
            rbuf[0] = 1.0f;
            rbuf[1] = 1.0f;
            pp_state = 1;
        }
        *nbuf = 2;
        return;
    }

    case 10:
        pp_state = 0;
        return;

    case 11: /* Begin picture */
        pp_npts = 0;
        pp_ptgot = 0;
        if (!pnr_set_size(&pp_rc, pp_rc.w, pp_rc.h)) {
            grwarn_("Failed to allocate plot buffer.", 33);
            pp_rc.w = 0;
            pp_rc.h = 0;
            return;
        }
        if (pp_npict > 1) {
            char name[160];
            pp_page_name(pp_npict, name, (int)sizeof(name));
            pp_unit = fopen(name, "wb");
            if (pp_unit == NULL)
                grwarn_("Cannot open output file for PPM plot", 38);
        }
        return;

    case 12: /* Draw line */
        pnr_stroke(&pp_rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        return;

    case 13: /* Draw dot */
        pnr_dot(&pp_rc, rbuf[0], rbuf[1]);
        return;

    case 14: /* End picture */
        if (pp_rc.px != NULL) {
            if (pp_unit != NULL && pp_write_image()) {
                fclose(pp_unit);
                pp_unit = NULL;
            }
            pp_npict++;
            pnr_free(&pp_rc);
        }
        return;

    case 15: /* Set color index */
        pnr_set_index(&pp_rc, nintf_(rbuf[0]));
        return;

    case 16: /* Flush */
    case 18: /* Erase alpha */
    case 23: /* Escape */
    case 25:
    case 27:
    case 28:
        return;

    case 19:
        goto unimplemented;

    case 20: { /* Polygon fill (capability 'A'); GRFA contract */
        if (pp_npts == 0) {
            int nv = nintf_(rbuf[0]);
            if (nv < 3 || nv > 256)
                return;
            pp_npts = nv;
            pp_ptgot = 0;
            return;
        }
        pp_vx[pp_ptgot] = rbuf[0];
        pp_vy[pp_ptgot] = rbuf[1];
        pp_ptgot++;
        if (pp_ptgot >= pp_npts) {
            pnr_fill_polygon(&pp_rc, pp_npts, pp_vx, pp_vy);
            pp_npts = 0;
            pp_ptgot = 0;
        }
        return;
    }

    case 21: { /* Set color representation */
        int i = nintf_(rbuf[0]);
        pnr_set_crep(&pp_rc, i, rbuf[1], rbuf[2], rbuf[3]);
        return;
    }

    case 22: /* Set line width (native; capability 'T') */
        pnr_set_lw_units(&pp_rc, nintf_(rbuf[0]));
        return;

    case 24: { /* Rectangle fill */
        pnr_fill_rect(&pp_rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        return;
    }

    case 26: { /* Line of pixels */
        int i0 = nintf_(rbuf[0]);
        int j = nintf_(rbuf[1]);
        int n;
        for (n = 2; n < *nbuf; n++)
            pnr_put_pixel(&pp_rc, i0 + (n - 2), j, nintf_(rbuf[n]));
        return;
    }

    case 29: { /* Query color representation */
        int i = nintf_(rbuf[0]);
        if (i < 0 || i > 255)
            i = 1;
        rbuf[1] = pp_rc.ctable[i * 3 + 0] / 255.0f;
        rbuf[2] = pp_rc.ctable[i * 3 + 1] / 255.0f;
        rbuf[3] = pp_rc.ctable[i * 3 + 2] / 255.0f;
        *nbuf = 4;
        return;
    }

    default:
        break;
    }

unimplemented:
    {
        char msg[60];
        int ml = snprintf(msg, sizeof(msg),
                          "Unimplemented function in PPM device driver: %d",
                          *ifunc);
        grwarn_(msg, ml);
        *nbuf = -1;
    }
}
