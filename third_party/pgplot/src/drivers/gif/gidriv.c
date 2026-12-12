/* gidriv.c -- PGPLOT GIF driver with its own LZW encoder.
 * Port of drivers/gidriv.f.in (GIF87a, single image per page).
 *
 * Devices: /GIF (landscape, default 850x680) and /VGIF (portrait).
 * Default file pgplot.gif; '#' in the device name is replaced by the
 * page number, later pages otherwise get "_N" appended.
 * Environment: PGPLOT_GIF_WIDTH / PGPLOT_GIF_HEIGHT (pixels, >= 8).
 * Nominal resolution 85 pixels/inch. Colour indices 0..255.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pgprot.h"
#include "pgstr.h"

#define GI_DWD 850
#define GI_DHT 680
#define GI_MAXCOLORS 256
#define GI_MAXCODE 4096

static const char *gi_ltype =
    "GIF   (Graphics Interchange Format file, landscape orientation)";
static const char *gi_ptype =
    "VGIF  (Graphics Interchange Format file, portrait orientation)";
static const char *gi_defnam = "pgplot.gif";

static FILE *gi_unit;
static int   gi_ic;
static int   gi_ctable[GI_MAXCOLORS][3];
static int   gi_bx, gi_by;
static unsigned char *gi_pixmap;    /* palette indices */
static int   gi_npict;
static int   gi_maxidx;
static int   gi_state;
static char  gi_filenm[128];
static int   gi_filenmlen;
static int   gi_first = 1;

/* LZW bit/block writer state (COMMON /GRGICO/ in the original) */
static int gi_bmax, gi_bmult, gi_brest, gi_bout;
static unsigned char gi_blkout[255];

static void gi_init(void)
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
    if (!gi_first)
        return;
    gi_first = 0;
    for (i = 0; i < 16; i++) {
        gi_ctable[i][0] = cdeflt[i][0];
        gi_ctable[i][1] = cdeflt[i][1];
        gi_ctable[i][2] = cdeflt[i][2];
    }
    for (i = 16; i < GI_MAXCOLORS; i++)
        gi_ctable[i][0] = gi_ctable[i][1] = gi_ctable[i][2] = 128;
}

static void gi_page_name(int np, char *out, int outsz)
{
    const char *hash = strchr(gi_filenm, '#');
    if (hash != NULL) {
        int pre = (int)(hash - gi_filenm);
        snprintf(out, (size_t)outsz, "%.*s%d%s", pre, gi_filenm, np,
                 hash + 1);
    } else if (np == 1) {
        snprintf(out, (size_t)outsz, "%.*s", gi_filenmlen, gi_filenm);
        return;
    } else if (gi_filenmlen + 2 <= (int)sizeof(gi_filenm)) {
        snprintf(out, (size_t)outsz, "%.*s_%d", gi_filenmlen,
                 gi_filenm, np);
    } else {
        snprintf(out, (size_t)outsz, "pgplot%d.gif", np);
    }
    {
        char msg[200];
        int ml = snprintf(msg, sizeof(msg),
                          "Writing new GIF image as: %s", out);
        grwarn_(msg, ml);
    }
}

/* GRGI01: straight line into the byte pixmap (1-based coords). */
static void gi_line(int x0, int y0, int x1, int y1, int ic)
{
    int ix, iy, is;
    float d;
    unsigned char val = (unsigned char)(ic & 0xFF);

    if (gi_pixmap == NULL)
        return;
    if (x0 == x1 && y0 == y1) {
        if (x0 >= 1 && x0 <= gi_bx && y0 >= 1 && y0 <= gi_by)
            gi_pixmap[(y0 - 1) * gi_bx + (x0 - 1)] = val;
    } else if (abs(y1 - y0) > abs(x1 - x0)) {
        d = (float)(x1 - x0) / (float)(y1 - y0);
        is = y1 < y0 ? -1 : 1;
        for (iy = y0; is > 0 ? iy <= y1 : iy >= y1; iy += is) {
            ix = nintf_((float)x0 + (float)(iy - y0) * d);
            if (ix >= 1 && ix <= gi_bx && iy >= 1 && iy <= gi_by)
                gi_pixmap[(iy - 1) * gi_bx + (ix - 1)] = val;
        }
    } else {
        d = (float)(y1 - y0) / (float)(x1 - x0);
        is = x1 < x0 ? -1 : 1;
        for (ix = x0; is > 0 ? ix <= x1 : ix >= x1; ix += is) {
            iy = nintf_((float)y0 + (float)(ix - x0) * d);
            if (ix >= 1 && ix <= gi_bx && iy >= 1 && iy <= gi_by)
                gi_pixmap[(iy - 1) * gi_bx + (ix - 1)] = val;
        }
    }
}

/* GRGI03: rectangle fill. */
static void gi_fill(int x0, int y0, int x1, int y1, int ic)
{
    int ix, iy;
    unsigned char val = (unsigned char)(ic & 0xFF);
    if (gi_pixmap == NULL)
        return;
    for (iy = y0; iy <= y1; iy++) {
        for (ix = x0; ix <= x1; ix++) {
            if (ix >= 1 && ix <= gi_bx && iy >= 1 && iy <= gi_by)
                gi_pixmap[(iy - 1) * gi_bx + (ix - 1)] = val;
        }
    }
}

/* GRGI08: emit one byte into the GIF sub-block buffer. */
static void gi08(int incode)
{
    int j = incode & 0xFF;
    gi_bout++;
    gi_blkout[gi_bout] = (unsigned char)j;
    if (gi_bout < 254)
        return;
    gi_blkout[0] = (unsigned char)254;
    fwrite(gi_blkout, 1, 255, gi_unit);
    gi_bout = 0;
}

/* GRGI07: append one LZW code to the bit stream. */
static void gi07(int incode)
{
    gi_brest += gi_bmult * incode;
    gi_bmult *= gi_bmax;
    while (gi_bmult >= 256) {
        gi08(gi_brest);
        gi_brest /= 256;
        gi_bmult /= 256;
    }
}

/* GRGI09: little-endian 2-byte word. */
static void gi09(int i, unsigned char *out)
{
    out[0] = (unsigned char)(i & 0xFF);
    out[1] = (unsigned char)((i >> 8) & 0xFF);
}

/* GRGI06: write a complete GIF87a image from the index pixmap. */
static void gi_write_image(void)
{
    int bits = 1;
    int pixel, clear, eoi, table, in, total, pre, ext, oldpre;
    int m, k, i;
    static short code[4098][256];
    unsigned char buf[16];

    while (gi_maxidx >= (1 << bits))
        bits++;
    pixel = bits < 2 ? 2 : bits;
    clear = 1 << pixel;
    eoi = clear + 1;

    fwrite("GIF87a", 1, 6, gi_unit);
    gi09(gi_bx, buf);
    gi09(gi_by, buf + 2);
    buf[4] = (unsigned char)(128 + 17 * (bits - 1));
    buf[5] = 0;
    buf[6] = 0;
    fwrite(buf, 1, 7, gi_unit);
    for (i = 0; i < (1 << bits); i++) {
        unsigned char c[3];
        c[0] = (unsigned char)gi_ctable[i][0];
        c[1] = (unsigned char)gi_ctable[i][1];
        c[2] = (unsigned char)gi_ctable[i][2];
        fwrite(c, 1, 3, gi_unit);
    }
    buf[0] = ',';
    gi09(0, buf + 1);
    gi09(0, buf + 3);
    gi09(gi_bx, buf + 5);
    gi09(gi_by, buf + 7);
    buf[9] = 0;
    fwrite(buf, 1, 10, gi_unit);
    {
        unsigned char mb = (unsigned char)pixel;
        fwrite(&mb, 1, 1, gi_unit);
    }

    memset(code, 0, sizeof(code));
    gi_brest = 0;
    gi_bout = 0;
    gi_bmult = 1;
    gi_bmax = clear * 2;
    gi07(clear);

    in = 0;
    total = gi_bx * gi_by;
    pre = gi_pixmap[in];
    table = eoi;
    gi_bmax = clear * 2;
    for (;;) {
        if (in >= total - 1)
            break;
        in++;
        ext = gi_pixmap[in];
        oldpre = pre;
        pre = code[pre][ext];
        if (pre > 0)
            continue;
        table++;
        gi07(oldpre);
        code[oldpre][ext] = (short)table;
        pre = ext;
        if (table == gi_bmax)
            gi_bmax *= 2;
        if (table < 4095)
            continue;
        gi07(clear);
        memset(code, 0, sizeof(code));
        table = eoi;
        gi_bmax = clear * 2;
    }
    gi07(pre);
    gi07(eoi);
    if (gi_bmult > 1)
        gi08(gi_brest);
    if (gi_bout > 0) {
        gi_blkout[0] = (unsigned char)gi_bout;
        fwrite(gi_blkout, 1, (size_t)gi_bout + 1, gi_unit);
        gi_bout = 0;
    }
    {
        unsigned char z = 0;
        fwrite(&z, 1, 1, gi_unit);   /* block terminator */
    }
    fwrite(";", 1, 1, gi_unit);
    (void)m; (void)k;
}

void gidriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    gi_init();

    switch (*ifunc) {
    case 1:
        if (*mode == 1) {
            pgstr_assign(chr, chr_cap, gi_ltype, (int)strlen(gi_ltype));
            *lchr = (int)strlen(gi_ltype);
        } else if (*mode == 2) {
            pgstr_assign(chr, chr_cap, gi_ptype, (int)strlen(gi_ptype));
            *lchr = (int)strlen(gi_ptype);
        } else {
            grwarn_("Requested MODE not implemented in GIF driver", 42);
        }
        return;

    case 2:
        rbuf[0] = 0.0f; rbuf[1] = 65536.0f;
        rbuf[2] = 0.0f; rbuf[3] = 65536.0f;
        rbuf[4] = 0.0f; rbuf[5] = 255.0f;
        *nbuf = 6;
        return;

    case 3:
        rbuf[0] = 85.0f; rbuf[1] = 85.0f; rbuf[2] = 1.0f;
        *nbuf = 3;
        return;

    case 4:
        pgstr_assign(chr, chr_cap, "HNNNNRPNYN", 10);
        *lchr = 10;
        return;

    case 5:
        pgstr_assign(chr, chr_cap, gi_defnam, (int)strlen(gi_defnam));
        *lchr = (int)strlen(gi_defnam);
        return;

    case 6:
        rbuf[0] = 0.0f;
        rbuf[1] = (float)(gi_bx ? gi_bx - 1 : GI_DWD - 1);
        rbuf[2] = 0.0f;
        rbuf[3] = (float)(gi_by ? gi_by - 1 : GI_DHT - 1);
        *nbuf = 4;
        return;

    case 7:
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;

    case 8:
        return;

    case 9: {
        int userw = 0, userh = 0, lv;
        char instr[80];
        if (gi_state == 1) {
            grwarn_("a PGPLOT GIF file is already open", 36);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
            *nbuf = 2;
            return;
        }
        grgenv_("GIF_WIDTH", instr, &lv, 9, (int)sizeof(instr));
        if (lv > 0) { int p = 1; userw = grctoi_(instr, &p, lv); }
        grgenv_("GIF_HEIGHT", instr, &lv, 10, (int)sizeof(instr));
        if (lv > 0) { int p = 1; userh = grctoi_(instr, &p, lv); }
        if (*mode == 1) {
            gi_bx = GI_DWD;
            if (userw >= 8) gi_bx = userw;
            gi_by = GI_DHT;
            if (userh >= 8) gi_by = userh;
        } else {
            gi_bx = GI_DHT;
            if (userh >= 8) gi_bx = userh;
            gi_by = GI_DWD;
            if (userw >= 8) gi_by = userw;
        }
        gi_npict = 1;
        gi_maxidx = 0;
        gi_filenmlen = *lchr;
        if (gi_filenmlen > (int)sizeof(gi_filenm) - 1)
            gi_filenmlen = (int)sizeof(gi_filenm) - 1;
        memcpy(gi_filenm, chr, (size_t)gi_filenmlen);
        gi_filenm[gi_filenmlen] = '\0';
        {
            char name[160];
            gi_page_name(gi_npict, name, (int)sizeof(name));
            gi_unit = fopen(name, "wb");
        }
        if (gi_unit == NULL) {
            grwarn_("Cannot open output file for GIF plot", 38);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
        } else {
            rbuf[0] = 1.0f;
            rbuf[1] = 1.0f;
            gi_state = 1;
        }
        *nbuf = 2;
        return;
    }

    case 10:
        gi_state = 0;
        return;

    case 11: {
        gi_bx = nintf_(rbuf[0]) + 1;
        gi_by = nintf_(rbuf[1]) + 1;
        free(gi_pixmap);
        gi_pixmap = malloc((size_t)gi_bx * (size_t)gi_by);
        if (gi_pixmap == NULL) {
            grwarn_("Failed to allocate plot buffer.", 34);
            gi_bx = 0;
            gi_by = 0;
        } else {
            gi_fill(1, 1, gi_bx, gi_by, 0);
        }
        if (gi_npict > 1) {
            char name[160];
            gi_page_name(gi_npict, name, (int)sizeof(name));
            gi_unit = fopen(name, "wb");
            if (gi_unit == NULL)
                grwarn_("Cannot open output file for GIF plot", 38);
        }
        return;
    }

    case 12:
        gi_line(nintf_(rbuf[0]) + 1, gi_by - nintf_(rbuf[1]),
                nintf_(rbuf[2]) + 1, gi_by - nintf_(rbuf[3]), gi_ic);
        return;

    case 13: {
        int x = nintf_(rbuf[0]) + 1;
        int y = gi_by - nintf_(rbuf[1]);
        gi_line(x, y, x, y, gi_ic);
        return;
    }

    case 14:
        if (gi_unit != NULL && gi_pixmap != NULL) {
            gi_write_image();
            fclose(gi_unit);
            gi_unit = NULL;
        }
        gi_npict++;
        free(gi_pixmap);
        gi_pixmap = NULL;
        return;

    case 15:
        gi_ic = nintf_(rbuf[0]);
        if (gi_ic > gi_maxidx)
            gi_maxidx = gi_ic;
        return;

    case 16:
        return;

    case 17:
        goto unimplemented;

    case 18:
        return;

    case 19:
        goto unimplemented;

    case 20:
        goto unimplemented;

    case 21: {
        int i = nintf_(rbuf[0]);
        if (i >= 0 && i <= 255) {
            gi_ctable[i][0] = nintf_(rbuf[1] * 255.0f);
            gi_ctable[i][1] = nintf_(rbuf[2] * 255.0f);
            gi_ctable[i][2] = nintf_(rbuf[3] * 255.0f);
        }
        return;
    }

    case 22:
        goto unimplemented;

    case 23:
        return;

    case 24:
        gi_fill(nintf_(rbuf[0]) + 1, gi_by - nintf_(rbuf[3]),
                nintf_(rbuf[2]) + 1, gi_by - nintf_(rbuf[1]), gi_ic);
        return;

    case 25:
        return;

    case 26: { /* Line of pixels */
        int i0 = nintf_(rbuf[0]) + 1;
        int j = gi_by - nintf_(rbuf[1]);
        int n;
        for (n = 2; n < *nbuf; n++) {
            int ic = nintf_(rbuf[n]);
            if (ic > gi_maxidx)
                gi_maxidx = ic;
            if (gi_pixmap != NULL) {
                int x = i0 + (n - 2);
                if (x >= 1 && x <= gi_bx && j >= 1 && j <= gi_by)
                    gi_pixmap[(j - 1) * gi_bx + (x - 1)] =
                        (unsigned char)(ic & 0xFF);
            }
        }
        return;
    }

    case 27:
        return;

    case 28:
        return;

    case 29: {
        int i = nintf_(rbuf[0]);
        if (i < 0 || i > 255)
            i = 1;
        rbuf[1] = gi_ctable[i][0] / 255.0f;
        rbuf[2] = gi_ctable[i][1] / 255.0f;
        rbuf[3] = gi_ctable[i][2] / 255.0f;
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
                          "Unimplemented function in GIF device driver: %d",
                          *ifunc);
        grwarn_(msg, ml);
        *nbuf = -1;
    }
}
