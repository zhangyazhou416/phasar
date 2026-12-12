/* grsyxd.c -- obtain polyline digitization of a symbol
 * (port of src/grsyxd.f; reads the pgfont state = /GRSYMB/). */
#include "pgprot.h"
#include "pgfont.h"

void grsyxd_(const int *symbol, int xygrid[], int *unused)
{
    int ix, iy, k, l, locbuf;

    if (*symbol < pg_font_.nc1 || *symbol > pg_font_.nc2)
        goto undefined;
    l = *symbol - pg_font_.nc1 + 1;
    locbuf = (int)pg_font_.index[l - 1];
    if (locbuf == 0)
        goto undefined;
    xygrid[0] = pg_font_.buffer[locbuf - 1];
    locbuf++;
    k = 2;
    iy = -1;
    while (iy != -64) {
        ix = pg_font_.buffer[locbuf - 1] / 128;
        iy = pg_font_.buffer[locbuf - 1] - 128 * ix - 64;
        xygrid[k - 1] = ix - 64;
        xygrid[k] = iy;
        k += 2;
        locbuf++;
    }
    *unused = 0;
    return;

undefined:
    xygrid[0] = -16;
    xygrid[1] = -9;
    xygrid[2] = 12;
    xygrid[3] = 0;
    xygrid[4] = 0;
    xygrid[5] = -64;
    xygrid[6] = -64;
    *unused = 1;
}
