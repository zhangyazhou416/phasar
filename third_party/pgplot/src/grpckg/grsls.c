/* grsls.c -- set line style (port of src/grsls.f). */
#include "pgprot.h"

void grsls_(const int *is)
{
    static const float patern[5][8] = {
        { 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f },
        { 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f },
        {  8.0f,  6.0f,  1.0f,  6.0f,  8.0f,  6.0f,  1.0f,  6.0f },
        {  1.0f,  6.0f,  1.0f,  6.0f,  1.0f,  6.0f,  1.0f,  6.0f },
        {  8.0f,  6.0f,  1.0f,  6.0f,  1.0f,  6.0f,  1.0f,  6.0f }
    };
    int i, l, idash, nbuf;
    float rbuf[6], tmp;
    int lchr = 0;
    char chr[10];

    if (GRCIDE < 1) {
        grwarn_("GRSLS - no graphics device is active.", 37);
        return;
    }
    i = *is;
    if (i < 1 || i > 5) {
        grwarn_("GRSLS - invalid line-style requested.", 38);
        i = 1;
    }
    idash = 0;
    if (GRGCAP(GRCIDE)[2] == 'D')
        idash = 1;
    if (idash != 0) {
        /* Hardware dash. */
        GRDASH(GRCIDE) = 0;
        if (GRPLTD(GRCIDE)) {
            rbuf[0] = (float)i;
            nbuf = 1;
            grexec_(&GRGTYP, (const int[]){19}, rbuf, &nbuf, chr, &lchr,
                    (int)sizeof(chr));
        }
    } else {
        /* Software dash. */
        if (i == 1) {
            GRDASH(GRCIDE) = 0;
        } else {
            GRDASH(GRCIDE) = 1;
            GRIPAT(GRCIDE) = 1;
            GRPOFF(GRCIDE) = 0.0f;
            tmp = (float)GRYMXA(GRCIDE) / 1000.0f;
            for (l = 1; l <= 8; l++)
                GRPATN(GRCIDE, l) = patern[i - 1][l - 1] * tmp;
        }
    }
    GRSTYL(GRCIDE) = i;
}
