/* nuldriv.c -- PGPLOT Null device driver (port of drivers/nudriv.f).
 *
 * Supported device: /NULL -- suppresses all graphic output. If
 * environment variable PGPLOT_DEBUG is defined, some debugging
 * information is reported on standard output.
 *
 * Device type code: /NULL. Default file name: NL:. Pretends to be a
 * hardcopy device, 1000 pixels/inch, view surface 10.5in x 8in.
 * Color indices 0--255 accepted. No input capability.
 */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>
#include <string.h>

#define NU_MAXDEV 8
#define NU_MAXD1  (NU_MAXDEV + 1)
#define NU_NOPCOD 29

static const char *nu_lab[NU_NOPCOD] = {
    "qdev    ", "qmaxsize", "qscale  ", "qcapab  ",
    "qdefnam ", "qdefsize", "qmisc   ", "select  ",
    "open    ", "close   ", "beginpic", "line    ",
    "dot     ", "endpic  ", "set CI  ", "flush   ",
    "cursor  ", "eralpha ", "set LS  ", "polygon ",
    "set CR  ", "set LW  ", "escape  ", "rectangl",
    "set patt", "pix/imag", "scaling ", "marker  ",
    "query CR"
};

/* driver-local saved state (SAVE in the original) */
static int nu_count[NU_NOPCOD];
static int nu_state[NU_MAXD1];      /* 0 closed / 1 open / 2 picture */
static int nu_npic[NU_MAXDEV];
static int nu_debug;
static int nu_active = -1;
static int nu_ctable[3][256];
static const int nu_cdeflt[3][16] = {
    {   0, 255, 255,   0,   0,   0, 255, 255, 255, 128,   0,   0, 128, 255,  85, 170 },
    {   0, 255,   0, 255,   0, 255,   0, 255, 128, 255, 255, 128,   0,   0,  85, 170 },
    {   0, 255,   0,   0, 255, 255, 255,   0,   0,   0, 255, 255, 255, 128,  85, 170 }
};

/* GRNU00: report internal error */
static void grnu00_(int ifunc, int state)
{
    char msg[80];
    int l;
    grfao_("++ internal error: driver in state # for opcode #", &l, msg,
           &state, &ifunc, (const int[]){0}, (const int[]){0},
           (int)strlen("++ internal error: driver in state # for opcode #"),
           (int)sizeof(msg));
    grwarn_(msg, l);
}

void nuldriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode)
{
    static const char device[] = "NULL  (Null device, no output)";
    int i;
    char text[32];

    (void)mode;

    if (nu_active == -1) {
        int l;
        grgenv_("DEBUG", text, &l, 5, (int)sizeof(text));
        nu_debug = l > 0;
        nu_active = 0;
    }

    if (*ifunc < 1 || *ifunc > NU_NOPCOD)
        goto err900;
    nu_count[*ifunc - 1]++;
    switch (*ifunc) {

    case 1: /* Return device name. */
        pgstr_assign(chr, chr_cap, device, (int)strlen(device));
        *lchr = (int)strlen(device);
        return;

    case 2: /* Physical min/max and color-index range. */
        rbuf[0] = 0.0f;
        rbuf[1] = 65535.0f;
        rbuf[2] = 0.0f;
        rbuf[3] = 65535.0f;
        rbuf[4] = 0.0f;
        rbuf[5] = 255.0f;
        *nbuf = 6;
        return;

    case 3: /* Device resolution. */
        rbuf[0] = 1000.0f;
        rbuf[1] = 1000.0f;
        rbuf[2] = 1.0f;
        *nbuf = 3;
        return;

    case 4: /* Misc device info (capabilities string). */
        pgstr_assign(chr, chr_cap, "HNDATRQNYM", 10);
        *lchr = 10;
        return;

    case 5: /* Default file name. */
        pgstr_assign(chr, chr_cap, "NL:", 3);
        *lchr = 3;
        return;

    case 6: /* Default physical size. */
        rbuf[0] = 0.0f;
        rbuf[1] = 10499.0f;
        rbuf[2] = 0.0f;
        rbuf[3] = 7999.0f;
        *nbuf = 4;
        return;

    case 7: /* Misc defaults. */
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;

    case 8: /* Select plot. */
        i = (int)(rbuf[1] + 0.5f) - 67890;
        if (i < 1 || i > NU_MAXDEV) {
            grwarn_("internal error: NULL opcode 8",
                (int)strlen("internal error: NULL opcode 8"));
        } else if (nu_state[i] > 0) {
            nu_active = i;
        } else {
            grnu00_(*ifunc, 0);
        }
        return;

    case 9: { /* Open workstation. */
        for (i = 1; i <= NU_MAXDEV; i++) {
            if (nu_state[i] == 0) {
                nu_active = i;
                nu_state[nu_active] = 1;
                goto opened;
            }
        }
        if (nu_debug)
            grwarn_("09 Open workstation", (int)strlen("09 Open workstation"));
        grwarn_("maximum number of devices of type NULL exceeded",
                (int)strlen("maximum number of devices of type NULL exceeded"));
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return;
    opened:
        rbuf[0] = (float)(nu_active + 67890);
        rbuf[1] = 1.0f;
        *nbuf = 2;
        nu_npic[nu_active] = 0;
        for (i = 0; i < 16; i++) {
            nu_ctable[0][i] = nu_cdeflt[0][i];
            nu_ctable[1][i] = nu_cdeflt[1][i];
            nu_ctable[2][i] = nu_cdeflt[2][i];
        }
        for (i = 16; i < 256; i++) {
            nu_ctable[0][i] = 128;
            nu_ctable[1][i] = 128;
            nu_ctable[2][i] = 128;
        }
        if (nu_debug) {
            int l, dev = nu_active;
            grfao_("09 Open workstation: device #", &l, text,
                   &dev, (const int[]){0}, (const int[]){0},
                   (const int[]){0},
                   (int)strlen("09 Open workstation: device #"),
                   (int)sizeof(text));
            grwarn_(text, l);
        }
        return;
    }

    case 10: /* Close workstation. */
        if (nu_state[nu_active] != 1)
            grnu00_(*ifunc, nu_state[nu_active]);
        nu_state[nu_active] = 0;
        if (nu_debug) {
            int l, dev = nu_active;
            grfao_("10 Close workstation: device #", &l, text,
                   &dev, (const int[]){0}, (const int[]){0},
                   (const int[]){0},
                   (int)strlen("10 Close workstation: device #"),
                   (int)sizeof(text));
            grwarn_(text, l);
            grwarn_("Device driver calls:",
                    (int)strlen("Device driver calls:"));
            for (i = 1; i <= NU_NOPCOD; i++) {
                if (nu_count[i - 1] > 0) {
                    char line[40];
                    int ll = snprintf(line, sizeof(line),
                                      "   %2d %s%10d",
                                      i, nu_lab[i - 1], nu_count[i - 1]);
                    grwarn_(line, ll);
                }
            }
        }
        return;

    case 11: /* Begin picture. */
        if (nu_state[nu_active] != 1)
            grnu00_(*ifunc, nu_state[nu_active]);
        nu_state[nu_active] = 2;
        nu_npic[nu_active]++;
        if (nu_debug) {
            int l, np = nu_npic[nu_active], dev = nu_active;
            grfao_("11   Begin picture # on device #", &l, text,
                   &np, &dev, (const int[]){0}, (const int[]){0},
                   (int)strlen("11   Begin picture # on device #"),
                   (int)sizeof(text));
            grwarn_(text, l);
        }
        return;

    case 12: /* Draw line. */
    case 13: /* Draw dot. */
        if (nu_state[nu_active] != 2)
            grnu00_(*ifunc, nu_state[nu_active]);
        return;

    case 14: /* End picture. */
        if (nu_state[nu_active] != 2)
            grnu00_(*ifunc, nu_state[nu_active]);
        nu_state[nu_active] = 1;
        if (nu_debug) {
            int l, np = nu_npic[nu_active], dev = nu_active;
            grfao_("14   End picture   # on device #", &l, text,
                   &np, &dev, (const int[]){0}, (const int[]){0},
                   (int)strlen("14   End picture   # on device #"),
                   (int)sizeof(text));
            grwarn_(text, l);
        }
        return;

    case 15: /* Select color index. */
    case 16: /* Flush buffer. */
    case 18: /* Erase alpha screen. */
        if (nu_state[nu_active] < 1)
            grnu00_(*ifunc, nu_state[nu_active]);
        return;

    case 17: /* Read cursor: not implemented. */
        goto err900;

    case 19: /* Set line style. */
    case 20: /* Polygon fill. */
    case 22: /* Set line width. */
    case 26: /* Line of pixels. */
    case 27: /* Scaling info. */
    case 28: /* Draw marker. */
        if (nu_state[nu_active] != 2)
            grnu00_(*ifunc, nu_state[nu_active]);
        return;

    case 21: /* Set color representation. */
        if (nu_state[nu_active] < 1)
            grnu00_(*ifunc, nu_state[nu_active]);
        i = (int)(rbuf[0] + 0.5f);
        nu_ctable[0][i] = (int)(rbuf[1] * 255.0f + 0.5f);
        nu_ctable[1][i] = (int)(rbuf[2] * 255.0f + 0.5f);
        nu_ctable[2][i] = (int)(rbuf[3] * 255.0f + 0.5f);
        return;

    case 23: /* Escape. */
        return;

    case 24: /* Rectangle fill. */
        if (nu_debug && nu_state[nu_active] != 2)
            grnu00_(*ifunc, nu_state[nu_active]);
        return;

    case 25: /* Not implemented. */
        return;

    case 29: /* Query color representation. */
        if (nu_state[nu_active] < 1)
            grnu00_(*ifunc, nu_state[nu_active]);
        i = (int)(rbuf[0] + 0.5f);
        rbuf[1] = (float)nu_ctable[0][i] / 255.0f;
        rbuf[2] = (float)nu_ctable[1][i] / 255.0f;
        rbuf[3] = (float)nu_ctable[2][i] / 255.0f;
        *nbuf = 4;
        return;
    }

err900:
    {
        char msg[16];
        char full[96];
        int ml = snprintf(msg, sizeof(msg), "%10d", *ifunc);
        (void)ml;
        snprintf(full, sizeof(full),
                 "Unimplemented function in NULL device driver: %s", msg);
        grwarn_(full, (int)strlen(full));
        *nbuf = -1;
    }
}
