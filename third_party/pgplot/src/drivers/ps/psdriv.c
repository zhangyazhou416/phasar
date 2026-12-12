/* psdriv.c -- PGPLOT PostScript drivers (port of drivers/psdriv.f,
 * version 6.6, including GRPS02/GRPS03 support routines).
 *
 * Device types: /PS /VPS /CPS /VCPS (MODE 1..4). Default file name:
 * pgplot.ps ('-' = stdout).
 *
 * The Fortran file I/O maps to stdio: GRPS02 writes one line per call;
 * GROPTX mode 1 (STATUS='UNKNOWN') maps to fopen(name, "w").
 */
#include "pgprot.h"
#include "pgstr.h"
#include "pgfont.h"
#include "corefonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const char *ps_ltype  = "PS    (PostScript file, landscape orientation)";
static const char *ps_ptype  = "VPS   (PostScript file, portrait orientation)";
static const char *ps_cltype = "CPS   (Colour PostScript file, landscape orientation)";
static const char *ps_cptype = "VCPS  (Colour PostScript file, portrait orientation)";
static const char *ps_defnam = "pgplot.ps";
#define PS_DWD   7800
#define PS_DHT  10500
#define PS_DOFFW  350
#define PS_DOFFH  250

/* SAVE variables */
static int ps_width, ps_height, ps_offw, ps_offh;
static int ps_lasti, ps_lastj, ps_lobuf;
static int ps_npts, ps_npage, ps_ioerr, ps_fname_len;
static int ps_state, ps_nseg;
static int ps_nxp, ps_nyp, ps_xorg, ps_yorg, ps_xlen, ps_ylen;
static int ps_bbox[4];
static int ps_stdout;
static float ps_lw;
static float ps_bbxmin, ps_bbxmax, ps_bbymin, ps_bbymax;
static float ps_rvalue[256], ps_gvalue[256], ps_bvalue[256];
static char ps_fname[256];
static int ps_marker[32];
static float ps_mfac;
static FILE *ps_file;
static char ps_obuf[132 + 1];
static int ps_start, ps_color, ps_landscape;
static int ps_unit_counter = 20;
static int ps_fontsused;        /* bit 1-4: native fonts actually used */

static const char ps_hexdig[16] = { '0','1','2','3','4','5','6','7',
                                    '8','9','A','B','C','D','E','F' };
static const float ps_shade[16] = { 1.00f, 0,0,0,0,0,0,0,0,0,0,0,0,0,
                                    0.33f, 0.67f };
static const float ps_rinit[16] = { 1.00f, 0.00f, 1.00f, 0.00f, 0.00f,
    0.00f, 1.00f, 1.00f, 1.00f, 0.50f, 0.00f, 0.00f, 0.50f, 1.00f,
    0.33f, 0.67f };
static const float ps_ginit[16] = { 1.00f, 0.00f, 0.00f, 1.00f, 0.00f,
    1.00f, 0.00f, 1.00f, 0.50f, 1.00f, 1.00f, 0.50f, 0.00f, 0.00f,
    0.33f, 0.67f };
static const float ps_binit[16] = { 1.00f, 0.00f, 0.00f, 0.00f, 1.00f,
    1.00f, 1.00f, 0.00f, 0.00f, 0.00f, 0.50f, 1.00f, 1.00f, 0.50f,
    0.33f, 0.67f };
static const int ps_rad[32] = { 6,  1,  7,  6, 7, 5, 6, 8,
                                7,  7,  9, 10, 9, 8, 6, 8,
                                4,  5,  9, 12, 2, 4, 5, 7,
                               11, 17, 22, 41, 9, 9, 9, 9 };

/* GRPS02: write one line to the output file. */
static void grps02_(int *ier, FILE *unit, const char *s, int s_len)
{
    if (*ier == 0) {
        if (fwrite(s, 1, (size_t)s_len, unit) != (size_t)s_len ||
            fputc('\n', unit) == EOF) {
            *ier = 1;
            grwarn_("++WARNING++ Error writing PostScript file", 42);
        }
    }
}

static void grps02s(int *ier, FILE *unit, const char *s)
{
    grps02_(ier, unit, s, (int)strlen(s));
}

/* GRPS03: PostScript instructions for marker NSYM. */
static void grps03_(int *ioerr, int nsym, FILE *unit)
{
    const char *t[6];
    int n = 0, i;

    if (nsym < 0 || nsym > 31)
        return;
    switch (nsym) {
    case 0:
        t[0] = "/M0 {MB -6 -6 moveto 0 12 rlineto 12 0 rlineto";
        t[1] = "0 -12 rlineto closepath stroke ME} bind def"; n = 2; break;
    case 1:
        t[0] = "/M1 {MB 0 0 1 FC ME} bind def"; n = 1; break;
    case 2:
        t[0] = "/M2 {MB 0 7 moveto 0 -14 rlineto -7 0 moveto";
        t[1] = "14 0 rlineto stroke ME} bind def"; n = 2; break;
    case 3:
        t[0] = "/M3 {MB 0 6 moveto 0 -6 lineto -5 3 moveto 5 -3 lineto";
        t[1] = "5 3 moveto -5 -3 lineto stroke ME} bind def"; n = 2; break;
    case 4:
        t[0] = "/M4 {MB 0 0 7 CC ME} bind def"; n = 1; break;
    case 5:
        t[0] = "/M5 {MB -5 -5 moveto 10 10 rlineto -5 5 moveto";
        t[1] = "10 -10 rlineto stroke ME} bind def"; n = 2; break;
    case 6:
        t[0] = "/M6 {MB -6 -6 moveto 0 12 rlineto 12 0 rlineto";
        t[1] = "0 -12 rlineto closepath stroke ME} bind def"; n = 2; break;
    case 7:
        t[0] = "/M7 {MB 0 8 moveto -7 -4 lineto 7 -4 lineto closepath";
        t[1] = "stroke ME} bind def"; n = 2; break;
    case 8:
        t[0] = "/M8 {MB 0 7 moveto 0 -14 rlineto -7 0 moveto 14 0 rlineto";
        t[1] = "stroke 0 0 7 CC ME} bind def"; n = 2; break;
    case 9:
        t[0] = "/M9 {MB 0 0 1 FC 0 0 7 CC ME} bind def"; n = 1; break;
    case 10:
        t[0] = "/M10 {MB -9 9 moveto -8 7 lineto -7 3 lineto -7 -3 lineto";
        t[1] = "-8 -7 lineto -9 -9 lineto -7 -8 lineto -3 -7 lineto";
        t[2] = "3 -7 lineto 7 -8 lineto 9 -9 lineto 8 -7 lineto";
        t[3] = "7 -3 lineto 7 3 lineto 8 7 lineto 9 9 lineto 7 8 lineto";
        t[4] = "3 7 lineto -3 7 lineto  -7 8 lineto closepath stroke";
        t[5] = "ME} bind def"; n = 6; break;
    case 11:
        t[0] = "/M11 {MB 0 10 moveto -6 0 lineto 0 -10 lineto 6 0 lineto";
        t[1] = "closepath stroke ME} bind def"; n = 2; break;
    case 12:
        t[0] = "/M12 {MB 0 9 moveto -2 3 lineto -8 3 lineto -3 -1 lineto";
        t[1] = "-5 -7 lineto 0 -3 lineto 5 -7 lineto 3 -1 lineto 8 3";
        t[2] = "lineto 2 3 lineto closepath stroke ME} bind def"; n = 3; break;
    case 13:
        t[0] = "/M13 {MB 0 8 moveto -7 -4 lineto 7 -4 lineto closepath";
        t[1] = "fill ME} bind def"; n = 2; break;
    case 14:
        t[0] = "/M14 {MB -2 6 moveto -2 2 lineto -6 2 lineto -6 -2 lineto";
        t[1] = "-2 -2 lineto -2 -6 lineto 2 -6 lineto 2 -2 lineto";
        t[2] = "6 -2 lineto 6 2 lineto 2 2 lineto 2 6 lineto closepath";
        t[3] = "stroke ME} bind def"; n = 4; break;
    case 15:
        t[0] = "/M15 {MB 0 8 moveto -7 -4 lineto 7 -4 lineto closepath";
        t[1] = "0 -8 moveto 7 4 lineto -7 4 lineto closepath stroke ME}";
        t[2] = "bind def"; n = 3; break;
    case 16:
        t[0] = "/M16 {MB -4 -4 moveto 0 8 rlineto 8 0 rlineto 0 -8";
        t[1] = "rlineto closepath fill ME} bind def"; n = 2; break;
    case 17:
        t[0] = "/M17 {MB 0 0 4.5 FC ME} bind def"; n = 1; break;
    case 18:
        t[0] = "/M18 {MB 0 9 moveto -2 3 lineto -8 3 lineto -3 -1 lineto";
        t[1] = " -5 -7 lineto 0 -3 lineto 5 -7 lineto 3 -1 lineto 8 3";
        t[2] = "lineto 2 3 lineto closepath fill ME} bind def"; n = 3; break;
    case 19:
        t[0] = "/M19 {MB -12 -12 moveto 0 24 rlineto 24 0 rlineto 0 -24";
        t[1] = "rlineto closepath stroke ME} bind def"; n = 2; break;
    case 20:
        t[0] = "/M20 {MB 0 0 2 CC ME} bind def"; n = 1; break;
    case 21:
        t[0] = "/M21 {MB 0 0 4 CC ME} bind def"; n = 1; break;
    case 22:
        t[0] = "/M22 {MB 0 0 5 CC ME} bind def"; n = 1; break;
    case 23:
        t[0] = "/M23 {MB 0 0 7 CC ME} bind def"; n = 1; break;
    case 24:
        t[0] = "/M24 {MB 0 0 11 CC ME} bind def"; n = 1; break;
    case 25:
        t[0] = "/M25 {MB 0 0 17 CC ME} bind def"; n = 1; break;
    case 26:
        t[0] = "/M26 {MB 0 0 22 CC ME} bind def"; n = 1; break;
    case 27:
        t[0] = "/M27 {MB 0 0 41 CC ME} bind def"; n = 1; break;
    case 28:
        t[0] = "/M28 {MB -6 2 moveto -9 0 lineto -6 -2 lineto -3 5";
        t[1] = "moveto -8 0 lineto -3 -5 lineto -8 0 moveto 9 0 lineto";
        t[2] = "stroke ME} bind def"; n = 3; break;
    case 29:
        t[0] = "/M29 {MB 6 2 moveto 9 0 lineto 6 -2 lineto 3 5 moveto";
        t[1] = "8 0 lineto 3 -5 lineto 8 0 moveto -9 0 lineto stroke ME}";
        t[2] = "bind def"; n = 3; break;
    case 30:
        t[0] = "/M30 {MB 2 6 moveto 0 9 lineto -2 6 lineto 5 3 moveto";
        t[1] = "0 8 lineto -5 3 lineto 0 8 moveto 0 -9 lineto stroke ME}";
        t[2] = "bind def"; n = 3; break;
    case 31:
        t[0] = "/M31 {MB 2 -6 moveto 0 -9 lineto -2 -6 lineto 5 -3";
        t[1] = "moveto 0 -8 lineto -5 -3 lineto 0 -8 moveto 0 9 lineto";
        t[2] = "stroke ME} bind def"; n = 3; break;
    }
    for (i = 0; i < n; i++)
        grps02s(ioerr, unit, t[i]);
}

void psdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    char instr[258], msg[160];
    int i0, j0, i1, j1, l, ll, i, k, kmax, n, rgb[3];
    int high, low, ci, posn;
    int bb1, bb2, bb3, bb4;
    float bbxmin, bbxmax, bbymin, bbymax;

    switch (*ifunc) {

    case 1: /* Return device name. */
        if (*mode == 1) {
            pgstr_assign(chr, chr_cap, ps_ltype, (int)strlen(ps_ltype));
            *lchr = (int)strlen(ps_ltype);
        } else if (*mode == 2) {
            pgstr_assign(chr, chr_cap, ps_ptype, (int)strlen(ps_ptype));
            *lchr = (int)strlen(ps_ptype);
        } else if (*mode == 3) {
            pgstr_assign(chr, chr_cap, ps_cltype, (int)strlen(ps_cltype));
            *lchr = (int)strlen(ps_cltype);
        } else {
            pgstr_assign(chr, chr_cap, ps_cptype, (int)strlen(ps_cptype));
            *lchr = (int)strlen(ps_cptype);
        }
        return;

    case 2: /* Physical min/max and color-index range. */
        rbuf[0] = 0.0f;
        rbuf[1] = -1.0f;
        rbuf[2] = 0.0f;
        rbuf[3] = -1.0f;
        rbuf[4] = 0.0f;
        rbuf[5] = 255.0f;
        *nbuf = 6;
        return;

    case 3: /* Device resolution. */
        rbuf[0] = 1000.0f;
        rbuf[1] = 1000.0f;
        rbuf[2] = 5.0f;
        *nbuf = 3;
        return;

    case 4: /* Misc device info (capabilities). */
        pgstr_assign(chr, chr_cap, "HNNATNQNYMNT", 12);
        {
            int lv;
            grgenv_("PS_MARKERS", instr, &lv, 10, (int)sizeof(instr));
            if (lv >= 2) {
                if (strncmp(instr, "NO", 2) == 0 ||
                    strncmp(instr, "no", 2) == 0)
                    chr[9] = 'N';
            }
        }
        *lchr = 12;
        return;

    case 5: /* Default file name. */
        pgstr_assign(chr, chr_cap, ps_defnam, (int)strlen(ps_defnam));
        *lchr = (int)strlen(ps_defnam);
        return;

    case 6: /* Default physical size. */
        rbuf[0] = 0.0f;
        rbuf[2] = 0.0f;
        ps_landscape = (*mode == 1 || *mode == 3);
        if (ps_landscape) {
            rbuf[1] = (float)(ps_height - 1);
            rbuf[3] = (float)(ps_width - 1);
        } else {
            rbuf[1] = (float)(ps_width - 1);
            rbuf[3] = (float)(ps_height - 1);
        }
        *nbuf = 4;
        return;

    case 7: /* Misc defaults. */
        rbuf[0] = 8.0f;
        *nbuf = 1;
        return;

    case 8: /* Select plot. */
        return;

    case 9: { /* Open workstation. */
        int lv;
        if (ps_state == 1) {
            grwarn_("a PGPLOT PostScript file is already open", 40);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
            return;
        }
        grgenv_("PS_COLOR", instr, &lv, 9, (int)sizeof(instr));
        ps_color = lv > 0 || *mode == 3 || *mode == 4;
        ps_fontsused = 0;
        if (ps_color) {
            for (ci = 0; ci < 16; ci++) {
                ps_rvalue[ci] = ps_rinit[ci];
                ps_gvalue[ci] = ps_ginit[ci];
                ps_bvalue[ci] = ps_binit[ci];
            }
        } else {
            for (ci = 0; ci < 16; ci++) {
                ps_rvalue[ci] = ps_shade[ci];
                ps_gvalue[ci] = ps_shade[ci];
                ps_bvalue[ci] = ps_shade[ci];
            }
        }
        for (ci = 16; ci < 256; ci++) {
            ps_rvalue[ci] = 0.0f;
            ps_gvalue[ci] = 0.0f;
            ps_bvalue[ci] = 0.0f;
        }
        ps_width = PS_DWD;
        ps_height = PS_DHT;
        ps_offw = PS_DOFFW;
        ps_offh = PS_DOFFH;
        grgenv_("PS_WIDTH", instr, &lv, 9, (int)sizeof(instr));
        if (lv > 0) { ll = 1; ps_width = grctoi_(instr, &ll, lv); }
        grgenv_("PS_HEIGHT", instr, &lv, 10, (int)sizeof(instr));
        if (lv > 0) { ll = 1; ps_height = grctoi_(instr, &ll, lv); }
        grgenv_("PS_HOFFSET", instr, &lv, 11, (int)sizeof(instr));
        if (lv > 0) { ll = 1; ps_offw = grctoi_(instr, &ll, lv); }
        grgenv_("PS_VOFFSET", instr, &lv, 11, (int)sizeof(instr));
        if (lv > 0) { ll = 1; ps_offh = grctoi_(instr, &ll, lv); }
        /* STDOUT = CHR(1:LCHR).EQ.'-' */
        ps_stdout = (*lchr >= 1 && chr[0] == '-');
        if (ps_stdout) {
            ps_file = stdout;
            rbuf[1] = 1.0f;
            strcpy(ps_fname, "-");
            ps_fname_len = 1;
        } else {
            char name[257];
            int name_len = grtrim_(chr, *lchr);
            if (name_len < 1)
                name_len = 1;
            memcpy(name, chr, (size_t)name_len);
            name[name_len] = '\0';
            ps_file = fopen(name, "w");  /* GROPTX mode 1: UNKNOWN */
            if (ps_file == NULL) {
                int ml = snprintf(msg, sizeof(msg),
                    "Cannot open output file for PostScript plot: %.*s",
                    name_len, name);
                grwarn_(msg, ml);
                rbuf[1] = 0.0f;
                return;
            }
            rbuf[1] = 1.0f;
            memcpy(ps_fname, name, (size_t)name_len);
            ps_fname[name_len] = '\0';
            ps_fname_len = name_len;
            /* INQUIRE NAME=CHR: write the opened name back. */
            pgstr_assign(chr, chr_cap, name, name_len);
            *lchr = name_len;
        }
        ps_state = 1;
        ps_ioerr = 0;
        ps_lobuf = 0;
        ps_lasti = -1;
        ps_lastj = -1;
        ps_lw = 1.0f;
        ps_npts = 0;
        grgenv_("PS_EOF", instr, &lv, 6, (int)sizeof(instr));
        if (lv > 0)
            grps02_(&ps_ioerr, ps_file, "\004", 1);
        grps02s(&ps_ioerr, ps_file, "%!PS-Adobe-3.0 EPSF-3.0");
        {
            int ul;
            char user[64];
            gruser_(user, &ul, (int)sizeof(user));
            if (ul > 0) {
                char line[128];
                int ml = snprintf(line, sizeof(line), "%%%%For: %.*s",
                                  ul, user);
                grps02_(&ps_ioerr, ps_file, line, ml);
            }
        }
        grps02s(&ps_ioerr, ps_file, "%%Title: PGPLOT PostScript plot");
        grps02s(&ps_ioerr, ps_file, "%%Creator: PGPLOT [PSDRIV 6.6]");
        {
            int dl;
            char date[64];
            grdate_(date, &dl, (int)sizeof(date));
            dl = grtrim_(date, (int)sizeof(date));
            if (dl > 0) {
                char line[128];
                int ml = snprintf(line, sizeof(line), "%%%%CreationDate: %.*s",
                                  dl, date);
                grps02_(&ps_ioerr, ps_file, line, ml);
            }
        }
        grgenv_("PS_BBOX", instr, &lv, 7, (int)sizeof(instr));
        grtoup_(instr, instr, 3, 3);
        if (pgstr_eq(instr, 3, "MAX", 3)) {
            int b1 = nintf_(ps_offw * 0.072f);
            int b2 = nintf_(ps_offh * 0.072f);
            int b3 = nintf_((ps_width + ps_offw) * 0.072f);
            int b4 = nintf_((ps_height + ps_offh) * 0.072f);
            l = snprintf(instr, sizeof(instr), "%%BoundingBox: %d %d %d %d",
                         b1, b2, b3, b4);
            grps02_(&ps_ioerr, ps_file, instr, l);
        } else {
            grps02s(&ps_ioerr, ps_file, "%%BoundingBox: (atend)");
        }
        grps02s(&ps_ioerr, ps_file, "%%DocumentFonts: (atend)");
        grps02s(&ps_ioerr, ps_file, "%%LanguageLevel: 1");
        ps_landscape = (*mode == 1 || *mode == 3);
        if (ps_landscape)
            grps02s(&ps_ioerr, ps_file, "%%Orientation: Landscape");
        else
            grps02s(&ps_ioerr, ps_file, "%%Orientation: Portrait");
        grps02s(&ps_ioerr, ps_file, "%%Pages: (atend)");
        grps02s(&ps_ioerr, ps_file, "%%EndComments");
        grps02s(&ps_ioerr, ps_file, "%%BeginProlog");
        grps02s(&ps_ioerr, ps_file,
            "/L {moveto rlineto currentpoint stroke moveto} bind def");
        grps02s(&ps_ioerr, ps_file,
            "/C {rlineto currentpoint stroke moveto} bind def");
        grps02s(&ps_ioerr, ps_file,
            "/D {moveto 0 0 rlineto currentpoint stroke moveto} bind def");
        grps02s(&ps_ioerr, ps_file, "/LW {5 mul setlinewidth} bind def");
        grps02s(&ps_ioerr, ps_file, "/BP {newpath moveto} bind def");
        grps02s(&ps_ioerr, ps_file, "/LP /rlineto load def");
        grps02s(&ps_ioerr, ps_file,
            "/EP {rlineto closepath eofill} bind def");
        grps02s(&ps_ioerr, ps_file, "/MB {gsave translate MFAC dup scale "
            "1 setlinewidth 2 setlinecap 0 setlinejoin newpath} bind def");
        grps02s(&ps_ioerr, ps_file, "/ME /grestore load def");
        grps02s(&ps_ioerr, ps_file, "/CC {0 360 arc stroke} bind def");
        grps02s(&ps_ioerr, ps_file, "/FC {0 360 arc fill} bind def");
        grps02s(&ps_ioerr, ps_file, "/G {1024 div setgray} bind def");
        grps02s(&ps_ioerr, ps_file, "/K {3 -1 roll 1024 div 3 -1 roll 1024"
            " div 3 -1 roll 1024 div setrgbcolor} bind def");
        grps02s(&ps_ioerr, ps_file,
            "% Uncomment next line to convert color to grey shades");
        grps02s(&ps_ioerr, ps_file, "%/K {3 -1 roll 3413 div 3 -1 roll 1739"
            " div 3 -1 roll 9309 div add add setgray} bind def");
        grgenv_("IDENT", instr, &lv, 5, (int)sizeof(instr));
        if (lv > 0) {
            grps02s(&ps_ioerr, ps_file,
                "/RS{findfont exch scalefont setfont moveto dup"
                " stringwidth neg exch neg exch rmoveto show} bind def");
        }
        grps02s(&ps_ioerr, ps_file, "%%EndProlog");
        grps02s(&ps_ioerr, ps_file, "%%BeginSetup");
        grps02s(&ps_ioerr, ps_file, "/#copies 1 def");
        grps02s(&ps_ioerr, ps_file, "%%EndSetup");
        ps_npage = 0;
        rbuf[0] = (float)ps_unit_counter++;
        rbuf[1] = 1.0f;
        *nbuf = 2;
        return;
    }

    case 10: /* Close workstation. */
        grps02s(&ps_ioerr, ps_file, " ");
        grps02s(&ps_ioerr, ps_file, "%%Trailer");
        {
            int lv;
            grgenv_("PS_BBOX", instr, &lv, 7, (int)sizeof(instr));
            grtoup_(instr, instr, 3, 3);
            if (!pgstr_eq(instr, 3, "MAX", 3)) {
                l = snprintf(instr, sizeof(instr),
                             "%%%%BoundingBox: %d %d %d %d",
                             ps_bbox[0], ps_bbox[1], ps_bbox[2], ps_bbox[3]);
                grps02_(&ps_ioerr, ps_file, instr, l);
            }
        }
        {
            char fonts[128];
            int fp = 0, fi;
            fonts[0] = '\0';
            for (fi = 1; fi <= 4; fi++) {
                if (ps_fontsused & (1 << fi)) {
                    int fn = snprintf(fonts + fp,
                                      sizeof(fonts) - (size_t)fp,
                                      "%s%s", fp ? " " : "",
                                      PG_COREFONT(fi)->ps_name);
                    if (fn > 0 && fp + fn < (int)sizeof(fonts))
                        fp += fn;
                }
            }
            if (fp > 0)
                l = snprintf(instr, sizeof(instr),
                             "%%%%DocumentFonts: %s", fonts);
            else
                l = snprintf(instr, sizeof(instr),
                             "%%%%DocumentFonts: ");
            grps02_(&ps_ioerr, ps_file, instr, l);
        }
        l = snprintf(instr, sizeof(instr), "%%%%Pages: %d", ps_npage);
        grps02_(&ps_ioerr, ps_file, instr, l);
        grps02s(&ps_ioerr, ps_file, "%%EOF");
        {
            int lv;
            grgenv_("PS_EOF", instr, &lv, 6, (int)sizeof(instr));
            if (lv > 0)
                grps02_(&ps_ioerr, ps_file, "\004", 1);
        }
        if (ps_ioerr != 0) {
            grwarn_("++WARNING++ Error "
                    "writing PostScript file: file is incomplete", 64);
            grwarn_("Check for device full or quota exceeded", 39);
            {
                int ml = snprintf(msg, sizeof(msg), "Filename: %.*s",
                                  ps_fname_len, ps_fname);
                grwarn_(msg, ml);
            }
        }
        if (!ps_stdout) {
            if (fclose(ps_file) != 0) {
                int ml = snprintf(msg, sizeof(msg),
                    "Error closing PostScript file %.*s",
                    ps_fname_len, ps_fname);
                grwarn_(msg, ml);
            }
        }
        ps_state = 0;
        return;

    case 11: /* Begin picture. */
        ps_landscape = (*mode == 1 || *mode == 3);
        if (ps_landscape) {
            ps_height = nintf_(rbuf[0]);
            ps_width = nintf_(rbuf[1]);
        } else {
            ps_width = nintf_(rbuf[0]);
            ps_height = nintf_(rbuf[1]);
        }
        ps_npage++;
        grps02s(&ps_ioerr, ps_file, " ");
        l = snprintf(instr, sizeof(instr), "%%%%Page: %d %d",
                     ps_npage, ps_npage);
        grps02_(&ps_ioerr, ps_file, instr, l);
        grps02s(&ps_ioerr, ps_file, "%%BeginPageSetup");
        grps02s(&ps_ioerr, ps_file, "/PGPLOT save def");
        grps02s(&ps_ioerr, ps_file, "0.072 0.072 scale");
        ps_landscape = (*mode == 1 || *mode == 3);
        if (ps_landscape)
            l = snprintf(instr, sizeof(instr), "%d %d translate 90 rotate",
                         ps_width + ps_offw, ps_offh);
        else
            l = snprintf(instr, sizeof(instr), "%d %d translate",
                         ps_offw, ps_offh);
        grps02_(&ps_ioerr, ps_file, instr, l);
        grps02s(&ps_ioerr, ps_file, "1 setlinejoin 1 setlinecap 1 LW 1");
        grps02s(&ps_ioerr, ps_file, "%%EndPageSetup");
        grps02s(&ps_ioerr, ps_file, "%%PageBoundingBox: (atend)");
        for (i = 0; i < 32; i++)
            ps_marker[i] = 0;
        ps_mfac = 0.0f;
        ps_bbxmin = (float)ps_width;
        ps_bbymin = (float)ps_height;
        ps_bbxmax = 0.0f;
        ps_bbymax = 0.0f;
        return;

    case 12: /* Draw line. */
        i0 = nintf_(rbuf[0]);
        j0 = nintf_(rbuf[1]);
        i1 = nintf_(rbuf[2]);
        j1 = nintf_(rbuf[3]);
        if (i0 == ps_lasti && j0 == ps_lastj) {
            if (i0 == i1 && j0 == j1)
                return;
            l = snprintf(instr, sizeof(instr), "%d %d C", i1 - i0, j1 - j0);
            ps_nseg++;
        } else {
            ps_nseg = 1;
            l = snprintf(instr, sizeof(instr), "%d %d %d %d L",
                         i1 - i0, j1 - j0, i0, j0);
        }
        ps_lasti = i1;
        if (ps_nseg > 200)
            ps_lasti = -1;
        ps_lastj = j1;
        bbxmin = (float)i0 - ps_lw * 5.0f;
        bbxmax = (float)i0 + ps_lw * 5.0f;
        bbymin = (float)j0 - ps_lw * 5.0f;
        bbymax = (float)j0 + ps_lw * 5.0f;
        if ((float)i1 - ps_lw * 5.0f < ps_bbxmin) ps_bbxmin = (float)i1 - ps_lw * 5.0f;
        if ((float)i1 + ps_lw * 5.0f > ps_bbxmax) ps_bbxmax = (float)i1 + ps_lw * 5.0f;
        if ((float)j1 - ps_lw * 5.0f < ps_bbymin) ps_bbymin = (float)j1 - ps_lw * 5.0f;
        if ((float)j1 + ps_lw * 5.0f > ps_bbymax) ps_bbymax = (float)j1 + ps_lw * 5.0f;
        if (bbxmin < ps_bbxmin) ps_bbxmin = bbxmin;
        if (bbxmax > ps_bbxmax) ps_bbxmax = bbxmax;
        if (bbymin < ps_bbymin) ps_bbymin = bbymin;
        if (bbymax > ps_bbymax) ps_bbymax = bbymax;
        goto buffer;

    case 13: /* Draw dot. */
        i1 = nintf_(rbuf[0]);
        j1 = nintf_(rbuf[1]);
        l = snprintf(instr, sizeof(instr), "%d %d D", i1, j1);
        ps_lasti = i1;
        ps_lastj = j1;
        bbxmin = (float)i1 - ps_lw * 5.0f;
        bbxmax = (float)i1 + ps_lw * 5.0f;
        bbymin = (float)j1 - ps_lw * 5.0f;
        bbymax = (float)j1 + ps_lw * 5.0f;
        if (bbxmin < ps_bbxmin) ps_bbxmin = bbxmin;
        if (bbxmax > ps_bbxmax) ps_bbxmax = bbxmax;
        if (bbymin < ps_bbymin) ps_bbymin = bbymin;
        if (bbymax > ps_bbymax) ps_bbymax = bbymax;
        goto buffer;

    case 14: /* End picture. */
        if (ps_lobuf != 0) {
            grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
            ps_lobuf = 0;
        }
        ps_landscape = (*mode == 1 || *mode == 3);
        {
            int lv, ul, dl;
            char user[64], date[64];
            grgenv_("IDENT", instr, &lv, 5, (int)sizeof(instr));
            if (lv > 0) {
                gruser_(user, &ul, (int)sizeof(user));
                grdate_(date, &dl, (int)sizeof(date));
                posn = ps_width - 1;
                if (ps_landscape)
                    posn = ps_height - 1;
                l = snprintf(instr, sizeof(instr),
                             "(%.*s %.*s [%d]) %d %d 100 /Helvetica RS",
                             ul, user, grtrim_(date, (int)sizeof(date)),
                             date, ps_npage, posn, 50);
                grps02s(&ps_ioerr, ps_file, "0 G");
                grps02_(&ps_ioerr, ps_file, instr, l);
            }
            grgenv_("PS_DRAW_BBOX", instr, &lv, 13, (int)sizeof(instr));
            if (lv > 0) {
                l = snprintf(instr, sizeof(instr),
                             "0 G 0 LW newpath %d %d moveto",
                             (int)ps_bbxmin, (int)ps_bbymin);
                grps02_(&ps_ioerr, ps_file, instr, l);
                l = snprintf(instr, sizeof(instr),
                             "%d %d lineto %d %d lineto",
                             (int)ps_bbxmin, (int)ps_bbymax,
                             (int)ps_bbxmax, (int)ps_bbymax);
                grps02_(&ps_ioerr, ps_file, instr, l);
                l = snprintf(instr, sizeof(instr),
                             "%d %d lineto closepath stroke",
                             (int)ps_bbxmax, (int)ps_bbymin);
                grps02_(&ps_ioerr, ps_file, instr, l);
            }
        }
        grps02s(&ps_ioerr, ps_file, "PGPLOT restore showpage");
        grps02s(&ps_ioerr, ps_file, "%%PageTrailer");
        if (ps_landscape) {
            bb1 = (int)((ps_width - ps_bbymax + ps_offw) * 0.072f);
            bb2 = (int)((ps_bbxmin + ps_offh) * 0.072f);
            bb3 = 1 + (int)((ps_width - ps_bbymin + ps_offw) * 0.072f);
            bb4 = 1 + (int)((ps_bbxmax + ps_offh) * 0.072f);
        } else {
            bb1 = (int)((ps_bbxmin + ps_offw) * 0.072f);
            bb2 = (int)((ps_bbymin + ps_offh) * 0.072f);
            bb3 = 1 + (int)((ps_bbxmax + ps_offw) * 0.072f);
            bb4 = 1 + (int)((ps_bbymax + ps_offh) * 0.072f);
        }
        l = snprintf(instr, sizeof(instr), "%%%%PageBoundingBox: %d %d %d %d",
                     bb1, bb2, bb3, bb4);
        grps02_(&ps_ioerr, ps_file, instr, l);
        if (ps_npage == 1) {
            ps_bbox[0] = bb1;
            ps_bbox[1] = bb2;
            ps_bbox[2] = bb3;
            ps_bbox[3] = bb4;
        } else {
            if (bb1 < ps_bbox[0]) ps_bbox[0] = bb1;
            if (bb2 < ps_bbox[1]) ps_bbox[1] = bb2;
            if (bb3 > ps_bbox[2]) ps_bbox[2] = bb3;
            if (bb4 > ps_bbox[3]) ps_bbox[3] = bb4;
        }
        return;

    case 15: /* Select color index. */
        ci = nintf_(rbuf[0]);
        if (ps_color) {
            l = snprintf(instr, sizeof(instr), "%d %d %d K",
                         nintf_(1024.0f * ps_rvalue[ci]),
                         nintf_(1024.0f * ps_gvalue[ci]),
                         nintf_(1024.0f * ps_bvalue[ci]));
        } else {
            l = snprintf(instr, sizeof(instr), "%d G",
                         nintf_(1024.0f * ps_rvalue[ci]));
        }
        ps_lasti = -1;
        goto buffer;

    case 16: /* Flush buffer. */
        if (ps_lobuf != 0) {
            grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
            ps_lobuf = 0;
        }
        return;

    case 17: /* Read cursor: not implemented. */
        goto unimplemented;

    case 18: /* Erase alpha screen: no-op. */
        return;

    case 19: /* Set line style: not implemented. */
        goto unimplemented;

    case 20: /* Polygon fill. */
        if (ps_npts == 0) {
            ps_npts = (int)rbuf[0];
            ps_start = 1;
            return;
        } else {
            ps_npts--;
            i0 = nintf_(rbuf[0]);
            j0 = nintf_(rbuf[1]);
            if (ps_start) {
                l = snprintf(instr, sizeof(instr), "%d %d BP", i0, j0);
                ps_start = 0;
                ps_lasti = i0;
                ps_lastj = j0;
            } else if (ps_npts == 0) {
                l = snprintf(instr, sizeof(instr), "%d %d EP",
                             i0 - ps_lasti, j0 - ps_lastj);
                ps_lasti = -1;
                ps_lastj = -1;
            } else {
                l = snprintf(instr, sizeof(instr), "%d %d LP",
                             i0 - ps_lasti, j0 - ps_lastj);
                ps_lasti = i0;
                ps_lastj = j0;
            }
            bbxmin = (float)i0 - ps_lw * 5.0f;
            bbxmax = (float)i0 + ps_lw * 5.0f;
            bbymin = (float)j0 - ps_lw * 5.0f;
            bbymax = (float)j0 + ps_lw * 5.0f;
            if (bbxmin < ps_bbxmin) ps_bbxmin = bbxmin;
            if (bbxmax > ps_bbxmax) ps_bbxmax = bbxmax;
            if (bbymin < ps_bbymin) ps_bbymin = bbymin;
            if (bbymax > ps_bbymax) ps_bbymax = bbymax;
            goto buffer;
        }

    case 21: /* Set color representation. */
        ci = (int)rbuf[0];
        if (ps_color) {
            ps_rvalue[ci] = rbuf[1];
            ps_gvalue[ci] = rbuf[2];
            ps_bvalue[ci] = rbuf[3];
        } else {
            ps_rvalue[ci] = 0.30f * rbuf[1] + 0.59f * rbuf[2] +
                            0.11f * rbuf[3];
            ps_gvalue[ci] = ps_rvalue[ci];
            ps_bvalue[ci] = ps_rvalue[ci];
        }
        return;

    case 22: /* Set line width. */
        ps_lw = rbuf[0];
        if ((int)ps_lw == ps_lw) {
            l = snprintf(instr, sizeof(instr), "%d LW", (int)ps_lw);
        } else {
            l = snprintf(instr, sizeof(instr), "%6.2f LW", ps_lw);
            l = 9;
        }
        ps_lasti = -1;
        goto buffer;

    case 23: /* Escape. */
        if (ps_lobuf != 0) {
            grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
            ps_lobuf = 0;
        }
        grps02_(&ps_ioerr, ps_file, chr, *lchr);
        ps_lasti = -1;
        return;

    case 26: /* Image. */
        n = (int)rbuf[0];
        if (n == 0) {
            ps_nxp = (int)rbuf[1];
            ps_nyp = (int)rbuf[2];
            ps_xorg = (int)rbuf[3];
            ps_xlen = (int)rbuf[4] - ps_xorg;
            ps_yorg = (int)rbuf[5];
            ps_ylen = (int)rbuf[6] - ps_yorg;
            if (rbuf[3] < ps_bbxmin) ps_bbxmin = rbuf[3];
            if (rbuf[4] < ps_bbxmin) ps_bbxmin = rbuf[4];
            if (rbuf[3] > ps_bbxmax) ps_bbxmax = rbuf[3];
            if (rbuf[4] > ps_bbxmax) ps_bbxmax = rbuf[4];
            if (rbuf[5] < ps_bbymin) ps_bbymin = rbuf[5];
            if (rbuf[6] < ps_bbymin) ps_bbymin = rbuf[6];
            if (rbuf[5] > ps_bbymax) ps_bbymax = rbuf[5];
            if (rbuf[6] > ps_bbymax) ps_bbymax = rbuf[6];
            grps02s(&ps_ioerr, ps_file, "gsave newpath");
            l = snprintf(instr, sizeof(instr),
                         "%d %d moveto %d 0 rlineto 0 %d rlineto",
                         ps_xorg, ps_yorg, ps_xlen, ps_ylen);
            grps02_(&ps_ioerr, ps_file, instr, l);
            l = snprintf(instr, sizeof(instr),
                         "%d 0 rlineto closepath clip", -ps_xlen);
            grps02_(&ps_ioerr, ps_file, instr, l);
            l = snprintf(instr, sizeof(instr), "/picstr %d string def",
                         ps_nxp);
            grps02_(&ps_ioerr, ps_file, instr, l);
            l = snprintf(instr, sizeof(instr), "%d %d 8 [",
                         ps_nxp, ps_nyp);
            grps02_(&ps_ioerr, ps_file, instr, l);
            {
                int p, off = 0;
                char line[128];
                for (p = 0; p < 6; p++)
                    off += snprintf(line + off, sizeof(line) - off,
                                    "%10.3E ", rbuf[7 + p]);
                snprintf(line + off, sizeof(line) - off, "]");
                grps02_(&ps_ioerr, ps_file, line, 67);
            }
            if (ps_color)
                grps02s(&ps_ioerr, ps_file,
                    "{currentfile picstr readhexstring pop} false 3 colorimage");
            else
                grps02s(&ps_ioerr, ps_file,
                    "{currentfile picstr readhexstring pop} image");
        } else if (n == -1) {
            grps02s(&ps_ioerr, ps_file, "grestore");
        } else {
            l = 0;
            kmax = 1;
            if (ps_color)
                kmax = 3;
            for (i = 1; i <= n; i++) {
                ci = (int)rbuf[i];
                rgb[0] = nintf_(255.0f * ps_rvalue[ci]);
                rgb[1] = nintf_(255.0f * ps_gvalue[ci]);
                rgb[2] = nintf_(255.0f * ps_bvalue[ci]);
                for (k = 0; k < kmax; k++) {
                    high = rgb[k] / 16;
                    low = rgb[k] - 16 * high;
                    instr[l++] = ps_hexdig[high];
                    instr[l++] = ps_hexdig[low];
                }
            }
            grps02_(&ps_ioerr, ps_file, instr, l);
        }
        return;

    case 28: /* Marker. */
        {
            int nsym = nintf_(rbuf[0]);
            if (ps_marker[nsym] == 0) {
                if (ps_lobuf > 0)
                    grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
                ps_lobuf = 0;
                grps03_(&ps_ioerr, nsym, ps_file);
                ps_marker[nsym] = 1;
            }
            if (rbuf[3] != ps_mfac) {
                if (ps_lobuf > 0)
                    grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
                ps_lobuf = 0;
                ps_mfac = rbuf[3];
                {
                    char line[32];
                    snprintf(line, sizeof(line), "%10.3f def",
                             ps_mfac);
                    /* '/MFAC ' + F10.3 + ' def' padded to 24, as the
                     * original's internal WRITE pads INSTR with blanks. */
                    char full[32];
                    int fl = snprintf(full, sizeof(full), "/MFAC %s",
                                      line);
                    while (fl < 24)
                        full[fl++] = ' ';
                    grps02_(&ps_ioerr, ps_file, full, 24);
                }
            }
            i1 = nintf_(rbuf[1]);
            j1 = nintf_(rbuf[2]);
            l = snprintf(instr, sizeof(instr), "%d %d M%d", i1, j1, nsym);
            ps_lasti = -1;
            bbxmin = (float)i1 - ps_mfac * (float)ps_rad[nsym];
            bbxmax = (float)i1 + ps_mfac * (float)ps_rad[nsym];
            bbymin = (float)j1 - ps_mfac * (float)ps_rad[nsym];
            bbymax = (float)j1 + ps_mfac * (float)ps_rad[nsym];
            if (bbxmin < ps_bbxmin) ps_bbxmin = bbxmin;
            if (bbxmax > ps_bbxmax) ps_bbxmax = bbxmax;
            if (bbymin < ps_bbymin) ps_bbymin = bbymin;
            if (bbymax > ps_bbymax) ps_bbymax = bbymax;
            goto buffer;
        }

    case 29: /* Query color representation. */
        ci = nintf_(rbuf[0]);
        *nbuf = 4;
        rbuf[1] = ps_rvalue[ci];
        rbuf[2] = ps_gvalue[ci];
        rbuf[3] = ps_bvalue[ci];
        return;

    case 31: { /* native text: draw one glyph, return its advance */
        int fi = nintf_(rbuf[4]);
        int code = nintf_(rbuf[5]);
        const pg_corefont *cf;
        float size, adv, asc, desc, rad, ca, sa;
        float gx[4], gy[4];
        char esc[4];
        int el = 0, k;
        *nbuf = 0;
        if (ps_state != 1 || ps_file == NULL || fi < 1 || fi > 4 ||
            code < 32 || code > 126 || rbuf[3] <= 0.0f)
            return;
        cf = PG_COREFONT(fi);
        size = rbuf[3] / ((float)cf->cap_height / 1000.0f);
        adv = (float)cf->width[code - 32] / 1000.0f * size;
        asc = (float)cf->ascender / 1000.0f * size;
        desc = (float)cf->descender / 1000.0f * size;
        if (rbuf[6] == 0.0f) {
            ps_fontsused |= 1 << fi;
            if (code == '(' || code == ')' || code == '\\')
                esc[el++] = '\\';
            esc[el++] = (char)code;
            esc[el] = '\0';
            if (ps_lobuf != 0) {
                grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
                ps_lobuf = 0;
            }
            l = snprintf(instr, sizeof(instr),
                         "gsave %.2f %.2f translate %.4f rotate 0 0 "
                         "moveto /%s findfont %.4f scalefont setfont "
                         "(%s) show grestore",
                         rbuf[0], rbuf[1], rbuf[2], cf->ps_name, size,
                         esc);
            grps02_(&ps_ioerr, ps_file, instr, l);
            rad = rbuf[2] * (float)(3.14159265359 / 180.0);
            ca = cosf(rad);
            sa = sinf(rad);
            gx[0] = 0.0f;  gy[0] = desc;
            gx[1] = adv;   gy[1] = desc;
            gx[2] = adv;   gy[2] = asc;
            gx[3] = 0.0f;  gy[3] = asc;
            for (k = 0; k < 4; k++) {
                float x = rbuf[0] + gx[k] * ca - gy[k] * sa;
                float y = rbuf[1] + gx[k] * sa + gy[k] * ca;
                if (x < ps_bbxmin) ps_bbxmin = x;
                if (x > ps_bbxmax) ps_bbxmax = x;
                if (y < ps_bbymin) ps_bbymin = y;
                if (y > ps_bbymax) ps_bbymax = y;
            }
            ps_lasti = -1;
        } else {
            rbuf[1] = asc;
            rbuf[2] = desc;
        }
        rbuf[0] = adv;
        *nbuf = 1;
        return;
    } /* end case 31 block */
    } /* end switch (*ifunc) */

    /* Error: unimplemented function. */
unimplemented:
    {
        int ml = snprintf(msg, sizeof(msg),
            "Unimplemented function in PS device driver: %10d", *ifunc);
        grwarn_(msg, ml);
        *nbuf = -1;
    }
    return;

buffer:
    /* Buffer output if possible (port of label 800). */
    if (ps_lobuf + l + 1 > 132) {
        grps02_(&ps_ioerr, ps_file, ps_obuf, ps_lobuf);
        memcpy(ps_obuf, instr, (size_t)l);
        ps_lobuf = l;
    } else {
        if (ps_lobuf > 1) {
            ps_lobuf++;
            ps_obuf[ps_lobuf - 1] = ' ';
        }
        memcpy(ps_obuf + ps_lobuf, instr, (size_t)l);
        ps_lobuf += l;
    }
    ps_obuf[ps_lobuf] = '\0';
    return;
}
