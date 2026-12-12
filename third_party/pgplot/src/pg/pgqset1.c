/* pgqset1.c -- simple attribute queries: PGQCI, PGQLW, PGQLS, PGQCH,
 * PGQCF, PGQFS, PGQAH, PGQHS, PGQTBG, PGQCLP, PGQCIR, PGQITF, PGQPOS,
 * PGQID (ports of the same-named src/pg*.f; grouped here until the
 * 1:1 file split is completed in P3). */
#include "pgprot.h"

void pgqci_(int *ci)
{
    if (pgnoto_("PGQCI", 5))
        *ci = 1;
    else
        grqci_(ci);
}

void pgqlw_(int *lw)
{
    if (pgnoto_("PGQLW", 5))
        *lw = 1;
    else
        grqlw_(lw);
}

void pgqls_(int *ls)
{
    if (pgnoto_("PGQLS", 5))
        *ls = 1;
    else
        grqls_(ls);
}

void pgqch_(float *size)
{
    if (pgnoto_("PGQCH", 5))
        *size = 1.0f;
    else
        *size = PGCHSZ(PGID);
}

void pgqcf_(int *font)
{
    if (pgnoto_("PGQCF", 5))
        *font = 1;
    else
        grqfnt_(font);
}

void pgqfs_(int *fs)
{
    if (pgnoto_("PGQFS", 5))
        *fs = 1;
    else
        *fs = PGFAS(PGID);
}

void pgqah_(int *fs, float *angle, float *barb)
{
    (void)pgnoto_("PGQAH", 5);
    *fs = PGAHS(PGID);
    *angle = PGAHA(PGID);
    *barb = PGAHV(PGID);
}

void pgqhs_(float *angle, float *sepn, float *phase)
{
    (void)pgnoto_("PGQHS", 5);
    *angle = PGHSA(PGID);
    *sepn = PGHSS(PGID);
    *phase = PGHSP(PGID);
}

void pgqtbg_(int *tbci)
{
    if (pgnoto_("PGQTBG", 6))
        *tbci = 0;
    else
        *tbci = PGTBCI(PGID);
}

void pgqclp_(int *state)
{
    if (pgnoto_("PGQCLP", 6))
        *state = 1;
    else
        *state = PGCLP(PGID);
}

void pgqcir_(int *icilo, int *icihi)
{
    (void)pgnoto_("PGQCIR", 6);
    *icilo = PGMNCI(PGID);
    *icihi = PGMXCI(PGID);
}

void pgqitf_(int *itf)
{
    if (pgnoto_("PGQITF", 6))
        *itf = 0;
    else
        *itf = PGITF(PGID);
}

void pgqpos_(float *x, float *y)
{
    /* GRQPOS: X = (GRXPRE-GRXORG)/GRXSCL etc. */
    if (GRCIDE >= 1) {
        *x = (GRXPRE(GRCIDE) - GRXORG(GRCIDE)) / GRXSCL(GRCIDE);
        *y = (GRYPRE(GRCIDE) - GRYORG(GRCIDE)) / GRYSCL(GRCIDE);
    } else {
        *x = 0.0f;
        *y = 0.0f;
    }
}

void pgqid_(int *id)
{
    *id = PGID;
}
