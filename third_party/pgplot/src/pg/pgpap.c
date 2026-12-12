/* pgpap.c -- change size of plot surface (port of src/pgpap.f). */
#include "pgprot.h"

void pgpap_(const float *width, const float *aspect)
{
    float hdef, hmax, hreq, wdef, wmax, wreq;
    float xsmax, ysmax, xsz, ysz;

    if (pgnoto_("PGPAP", 5))
        return;
    if (*width < 0.0f || *aspect <= 0.0f) {
        grwarn_("PGPAP ignored: invalid arguments", 31);
        return;
    }
    PGPFIX(PGID) = 1;
    grsize_(&PGID, &xsz, &ysz, &xsmax, &ysmax,
            &PGXPIN(PGID), &PGYPIN(PGID));
    wdef = xsz / PGXPIN(PGID);
    hdef = ysz / PGYPIN(PGID);
    wmax = xsmax / PGXPIN(PGID);
    hmax = ysmax / PGYPIN(PGID);
    if (*width != 0.0f) {
        wreq = *width;
        hreq = *width * *aspect;
    } else {
        wreq = wdef;
        hreq = wdef * *aspect;
        if (hreq > hdef) {
            wreq = hdef / *aspect;
            hreq = hdef;
        }
    }
    if (wmax > 0.0f && wreq > wmax) {
        wreq = wmax;
        hreq = wmax * *aspect;
    }
    if (hmax > 0.0f && hreq > hmax) {
        wreq = hmax / *aspect;
        hreq = hmax;
    }
    xsz = wreq * PGXPIN(PGID);
    ysz = hreq * PGYPIN(PGID);
    grsets_(&PGID, &xsz, &ysz);
    PGXSZ(PGID) = xsz / (float)PGNX(PGID);
    PGYSZ(PGID) = ysz / (float)PGNY(PGID);
    PGNXC(PGID) = PGNX(PGID);
    PGNYC(PGID) = PGNY(PGID);
    pgsch_((const float[]){1.0f});
    pgvstd_();
}
