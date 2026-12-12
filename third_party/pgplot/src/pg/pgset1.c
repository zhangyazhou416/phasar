/* pgset1.c -- simple attribute setters: PGSCI, PGSLW, PGSLS, PGSCF,
 * PGSFS, PGSAH, PGSHS, PGSTBG, PGSCLP, PGSCIR, PGSITF, PGSCR
 * (ports of the same-named src/pg*.f; grouped here until the 1:1
 * file split is completed in P3 -- each is only a guard plus a
 * one-line forward). */
#include "pgprot.h"

void pgsci_(const int *ci)
{
    if (!pgnoto_("PGSCI", 5))
        grsci_(ci);
}

void pgslw_(const int *lw)
{
    if (!pgnoto_("PGSLW", 5))
        grslw_(lw);
}

void pgsls_(const int *ls)
{
    if (!pgnoto_("PGSLS", 5))
        grsls_(ls);
}

void pgscf_(const int *font)
{
    if (!pgnoto_("PGSCF", 5))
        grsfnt_(font);
}

void pgsfs_(const int *fs)
{
    if (pgnoto_("PGSFS", 5))
        return;
    if (*fs < 1 || *fs > 4) {
        grwarn_("illegal fill-area style requested", 33);
        PGFAS(PGID) = 2;
    } else {
        PGFAS(PGID) = *fs;
    }
}

void pgsah_(const int *fs, const float *angle, const float *barb)
{
    if (pgnoto_("PGSAH", 5))
        return;
    PGAHS(PGID) = *fs;
    if (PGAHS(PGID) != 1)
        PGAHS(PGID) = 2;
    PGAHA(PGID) = *angle;
    PGAHV(PGID) = *barb;
}

void pgshs_(const float *angle, const float *sepn, const float *phase)
{
    if (pgnoto_("PGSHS", 5))
        return;
    PGHSA(PGID) = *angle;
    if (*sepn == 0.0f) {
        grwarn_("PGSHS: zero hatch line spacing requested", 41);
        PGHSS(PGID) = 1.0f;
    } else {
        PGHSS(PGID) = *sepn;
    }
    if (*phase < 0.0f || *phase > 1.0f)
        grwarn_("PGSHS: hatching phase must be in (0.0,1.0)", 41);
    PGHSP(PGID) = *phase;
}

void pgstbg_(const int *tbci)
{
    if (pgnoto_("PGSTBG", 6))
        return;
    if (*tbci < 0)
        PGTBCI(PGID) = -1;
    else
        PGTBCI(PGID) = *tbci;
}

void pgsclp_(const int *state)
{
    if (pgnoto_("PGSCLP", 6))
        return;
    if (*state == 0) {
        grarea_(&PGID, (const float[]){0.0f}, (const float[]){0.0f},
                (const float[]){-1.0f}, (const float[]){-1.0f});
        PGCLP(PGID) = 0;
    } else {
        grarea_(&PGID, &PGXOFF(PGID), &PGYOFF(PGID),
                &PGXLEN(PGID), &PGYLEN(PGID));
        PGCLP(PGID) = 1;
    }
}

void pgscir_(const int *icilo, const int *icihi)
{
    int ic1, ic2;
    if (pgnoto_("PGSCIR", 6))
        return;
    grqcol_(&ic1, &ic2);
    {
        int lo = ic2 < (ic1 > *icilo ? ic1 : *icilo)
                 ? ic2 : (ic1 > *icilo ? ic1 : *icilo);
        int hi = ic2 < (ic1 > *icihi ? ic1 : *icihi)
                 ? ic2 : (ic1 > *icihi ? ic1 : *icihi);
        PGMNCI(PGID) = lo;
        PGMXCI(PGID) = hi;
    }
}

void pgsitf_(const int *itf)
{
    if (pgnoto_("PGSITF", 6))
        return;
    if (*itf < 0 || *itf > 2) {
        PGITF(PGID) = 0;
        grwarn_("PGSITF: argument must be 0, 1, or 2", 37);
    } else {
        PGITF(PGID) = *itf;
    }
}

void pgscr_(const int *ci, const float *cr, const float *cg,
            const float *cb)
{
    if (!pgnoto_("PGSCR", 5))
        grscr_(ci, cr, cg, cb);
}
