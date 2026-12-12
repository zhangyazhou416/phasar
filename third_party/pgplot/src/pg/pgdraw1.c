/* pgdraw1.c -- PGLINE, PGMOVE, PGDRAW, PGPT, PGPT1
 * (ports of the same-named src/pg*.f; grouped until the 1:1 split). */
#include "pgprot.h"

void pgline_(const int *n, const float xpts[], const float ypts[])
{
    int i;
    if (pgnoto_("PGLINE", 6))
        return;
    if (*n < 2)
        return;
    pgbbuf_();
    grmova_(&xpts[0], &ypts[0]);
    for (i = 2; i <= *n; i++)
        grlina_(&xpts[i - 1], &ypts[i - 1]);
    pgebuf_();
}

void pgmove_(const float *x, const float *y)
{
    grmova_(x, y);
}

void pgdraw_(const float *x, const float *y)
{
    pgbbuf_();
    grlina_(x, y);
    pgebuf_();
}

void pgpt_(const int *n, const float xpts[], const float ypts[],
           const int *symbol)
{
    if (*n < 1)
        return;
    if (pgnoto_("PGPT", 4))
        return;
    pgbbuf_();
    /* NOTE: the original condition SYMBOL.GE.0 .OR. SYMBOL.LE.-3 is
     * always true -- GRDOT1 is unreachable via PGPT (faithful port). */
    if (*symbol >= 0 || *symbol <= -3)
        grmker_(symbol, (const int[]){0}, n, xpts, ypts);
    else
        grdot1_(n, xpts, ypts);
    pgebuf_();
}

void pgpt1_(const float *xpt, const float *ypt, const int *symbol)
{
    float xpts[1], ypts[1];
    if (pgnoto_("PGPT1", 5))
        return;
    xpts[0] = *xpt;
    ypts[0] = *ypt;
    {
        const int one = 1;
        pgpt_(&one, xpts, ypts, symbol);
    }
}
