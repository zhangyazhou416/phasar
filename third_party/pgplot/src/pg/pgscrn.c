/* pgscrn.c -- set color representation by name from rgb.txt
 * (port of src/pgscrn.f). */
#include "pgprot.h"
#include "pgstr.h"
#include "pgsys.h"

#include <stdio.h>
#include <string.h>

#define PGSCRN_MAXCOL 1000

void pgscrn_(const int *ci, const char *name, int *ier, int name_len)
{
    /* SAVE NCOL, CNAME, RR, RG, RB */
    static int ncol = 0;
    static char cname[PGSCRN_MAXCOL][20 + 1];
    static float rr[PGSCRN_MAXCOL], rg[PGSCRN_MAXCOL], rb[PGSCRN_MAXCOL];
    char text[255 + 1];
    char creq[20];
    int i, j, l;

    if (ncol == 0) {
        FILE *f;
        grgfil_("RGB", text, 3, (int)sizeof(text));
        l = grtrim_(text, (int)sizeof(text));
        if (l < 1)
            l = 1;
        text[l] = '\0';
        f = fopen(text, "r");
        if (f == NULL)
            goto fail;
        ncol = 0;
        while (ncol < PGSCRN_MAXCOL) {
            char line[256];
            int ir, ig, ib;
            if (fgets(line, (int)sizeof(line), f) == NULL)
                break;
            /* READ(UNIT,'(A)') TEXT -- full line, blank padded. */
            pgstr_assign(text, (int)sizeof(text), line,
                         (int)strlen(line));
            j = 1;
            grskpb_(text, &j, (int)sizeof(text));
            ir = grctoi_(text, &j, (int)sizeof(text));
            grskpb_(text, &j, (int)sizeof(text));
            ig = grctoi_(text, &j, (int)sizeof(text));
            grskpb_(text, &j, (int)sizeof(text));
            ib = grctoi_(text, &j, (int)sizeof(text));
            grskpb_(text, &j, (int)sizeof(text));
            ncol++;
            /* CALL GRTOUP(CNAME(NCOL), TEXT(J:)) */
            grtoup_(cname[ncol - 1], text + j - 1, 20,
                    (int)sizeof(text) - (j - 1));
            rr[ncol - 1] = (float)ir / 255.0f;
            rg[ncol - 1] = (float)ig / 255.0f;
            rb[ncol - 1] = (float)ib / 255.0f;
        }
        fclose(f);
    }

    grtoup_(creq, name, (int)sizeof(creq), name_len);
    for (i = 1; i <= ncol; i++) {
        if (pgstr_eq(creq, (int)sizeof(creq), cname[i - 1], 20)) {
            pgscr_(ci, &rr[i - 1], &rg[i - 1], &rb[i - 1]);
            *ier = 0;
            return;
        }
    }
    *ier = 1;
    l = snprintf(text, sizeof(text), "Color not found: %.*s",
                 name_len, name);
    grwarn_(text, l);
    return;

fail:
    *ier = 1;
    ncol = -1;
    grwarn_("Unable to read color file: ", 26);
    grwarn_(text, l);
    grwarn_("Use environment variable PGPLOT_RGB to specify "
            "the location of the PGPLOT rgb.txt file.", 72);
}
