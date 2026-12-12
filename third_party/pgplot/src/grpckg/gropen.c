/* gropen.c -- open device for graphics (port of src/gropen.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>
#include <string.h>

int gropen_(const int *type, const int *dummy, const char *file,
            int *ident, int file_len)
{
    int ier, ftype, nbuf, lchr;
    float rbuf[6];
    int append;
    char ffile[128], chr[128];
    int chr_cap = (int)sizeof(chr);
    int one = 1;

    (void)dummy;

    /* Initialize GRPCKG; read font file (if necessary). */
    grinit_();

    /* Allocate an identifier. */
    *ident = 1;
    while (GRSTAT(*ident) != 0) {
        (*ident)++;
        if (*ident > GRIMAX) {
            grwarn_("Too many active plots.", 21);
            return -1;
        }
    }

    /* Validate the device specification. */
    ier = grpars_(file, ffile, &ftype, &append, file_len, (int)sizeof(ffile));
    if (ier != 1) {
        char msg[160];
        int ml = snprintf(msg, sizeof(msg),
                          "Invalid device specification: %.*s",
                          file_len, file);
        grwarn_(msg, ml);
        return -1;
    }
    if (ftype == 0)
        ftype = *type;
    if (ftype >= 1) {
        GRTYPE(*ident) = ftype;
    } else {
        char msg[160];
        int ml = snprintf(msg, sizeof(msg),
                          "Device type omitted or invalid: %.*s",
                          file_len, file);
        grwarn_(msg, ml);
        return -1;
    }

    /* Install the file name, or assign default.
     * CALL GREXEC(GRTYPE(IDENT), 5, ...) */
    if (pgstr_eq(ffile, (int)sizeof(ffile), " ", 1)) {
        int t = GRTYPE(*ident);
        grexec_(&t, (const int[]){5}, rbuf, &nbuf, ffile, &lchr,
                (int)sizeof(ffile));
    }
    pgstr_assign(GRFILE(*ident), GRFNMX + 1, ffile, (int)sizeof(ffile));
    GRFNLN(*ident) = grtrim_(GRFILE(*ident), GRFNMX + 1);
    if (GRFNLN(*ident) < 1)
        GRFNLN(*ident) = 1;

    /* Open workstation: CALL GREXEC(GRGTYP, 9, RBUF, NBUF,
     *    GRFILE(IDENT), GRFNLN(IDENT)) -- note GRGTYP (set by the
     *    GRDTYP call inside GRPARS), and the character argument is
     *    GRFILE(IDENT) with its *current* length as LCHR. */
    rbuf[2] = 0.0f;
    if (append)
        rbuf[2] = 1.0f;
    nbuf = 3;
    lchr = GRFNLN(*ident);
    grexec_(&GRGTYP, (const int[]){9}, rbuf, &nbuf, GRFILE(*ident),
            &lchr, GRFNMX + 1);
    int istat = (int)(rbuf[1] + 0.5f);
    if (istat != 1) {
        *ident = 0;
        return istat != 0 ? istat : -1;
    }
    GRGTYP = GRTYPE(*ident);
    GRUNIT(*ident) = (int)(rbuf[0] + 0.5f);
    GRPLTD(*ident) = 0;
    GRSTAT(*ident) = 1;
    grslct_(ident);

    /* Install the default plot parameters. */
    /* --- Inquire color-index range. */
    grexec_(&GRGTYP, (const int[]){2}, rbuf, &nbuf, chr, &lchr, chr_cap);
    GRMNCI(*ident) = (int)(rbuf[4] + 0.5f);
    GRMXCI(*ident) = (int)(rbuf[5] + 0.5f);
    /* --- Inquire resolution. */
    grexec_(&GRGTYP, (const int[]){3}, rbuf, &nbuf, chr, &lchr, chr_cap);
    GRPXPI(*ident) = rbuf[0];
    GRPYPI(*ident) = rbuf[1];
    /* --- Inquire default character size. */
    grexec_(&GRGTYP, (const int[]){7}, rbuf, &nbuf, chr, &lchr, chr_cap);
    GRCSCL(*ident) = rbuf[0];
    GRCFAC(*ident) = rbuf[0];
    /* --- Inquire default plot size. */
    grexec_(&GRGTYP, (const int[]){6}, rbuf, &nbuf, chr, &lchr, chr_cap);
    GRXMXA(*ident) = (int)(rbuf[1] + 0.5f);
    GRYMXA(*ident) = (int)(rbuf[3] + 0.5f);
    GRXMIN(*ident) = rbuf[0];
    GRXMAX(*ident) = rbuf[1];
    GRYMIN(*ident) = rbuf[2];
    GRYMAX(*ident) = rbuf[3];
    /* --- Inquire device capabilities. */
    strcpy(GRGCAP(*ident), "NNNNNNNNNNNN");
    grexec_(&GRGTYP, (const int[]){4}, rbuf, &nbuf, chr, &lchr, chr_cap);
    if (lchr > 12)
        lchr = 12;
    if (lchr > 0)
        memcpy(GRGCAP(*ident), chr, (size_t)lchr);
    /* --- Current pen position. */
    GRXPRE(*ident) = 0.0f;
    GRYPRE(*ident) = 0.0f;
    /* --- GRSETS has not been called. */
    GRADJU(*ident) = 0;
    /* --- Default scaling. */
    { const float x0=0.0f, y0=0.0f, sx=1.0f, sy=1.0f;
      grtrn0_(&x0, &y0, &sx, &sy); }

    /* Default attributes. */
    GRCFNT(*ident) = 1;
    GRCCOL(*ident) = 1;
    GRSTYL(*ident) = 1;
    GRWIDT(*ident) = 1;
    GRCMRK(*ident) = 1;
    GRDASH(*ident) = 0;

    (void)one;
    return 1;
}
