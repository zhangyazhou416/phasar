/* grcurs.c -- read cursor position (port of src/grcurs.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>

int grcurs_(const int *ident, int *ix, int *iy, const int *ixref,
            const int *iyref, const int *mode, const int *posn, char *ch,
            int ch_len)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0, icurs = 0;
    char chr[16];
    char cap, c;

    /* Validate identifier, and select device. */
    grslct_(ident);
    grterm_();

    /* Begin picture if necessary. */
    if (!GRPLTD(GRCIDE))
        grbpic_();

    /* Make sure cursor is on view surface.  (It does not have to be
     * in the viewport.) */
    if (*ix < 0)
        *ix = 0;
    if (*ix > GRXMXA(GRCIDE))
        *ix = GRXMXA(GRCIDE);
    if (*iy < 0)
        *iy = 0;
    if (*iy > GRYMXA(GRCIDE))
        *iy = GRYMXA(GRCIDE);

    /* Does the device have a cursor? */
    cap = GRGCAP(GRCIDE)[1];
    if (cap == 'C' || cap == 'X')
        icurs = 1;

    if (icurs) {
        /* Initial position, reference point, rubber-band mode and
         * position-cursor flag; the driver returns the final
         * position in rbuf[0..1] and the key in chr[0]. */
        chr[0] = '\0';
        rbuf[0] = (float)*ix;
        rbuf[1] = (float)*iy;
        rbuf[2] = (float)*ixref;
        rbuf[3] = (float)*iyref;
        rbuf[4] = (float)*mode;
        rbuf[5] = (float)*posn;
        nbuf = 6;
        lchr = 0;
        grexec_(&GRGTYP, (const int[]){17}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        *ix = (int)rbuf[0];
        *iy = (int)rbuf[1];
        c = chr[0];
        pgstr_assign(ch, ch_len, &c, 1);
        /* Error if the driver returns NUL. */
        return c != '\0';
    }

    /* Other devices are illegal. */
    {
        static int errcnt = 0;
        char text[80 + GRFNMX + 1];
        int l;
        grexec_(&GRGTYP, (const int[]){1}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        if (lchr < 0)
            lchr = 0;
        l = snprintf(text, sizeof(text),
                     "output device has no cursor: %.*s", lchr, chr);
        if (errcnt <= 10)
            grwarn_(text, l);
        errcnt++;
    }
    pgstr_assign(ch, ch_len, "\0", 1);
    return 0;
}
