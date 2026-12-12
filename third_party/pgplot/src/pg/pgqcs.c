/* pgqcs.c -- inquire character height (port of src/pgqcs.f). */
#include "pgprot.h"

void pgqcs_(const int *units, float *xch, float *ych)
{
    float ratio;
    const float intomm = 25.4f;

    if (pgnoto_("PGQCS", 5))
        return;
    ratio = PGYPIN(PGID) / PGXPIN(PGID);
    if (*units == 1) {
        *xch = PGYSP(PGID) / PGXPIN(PGID);
        *ych = *xch;
    } else if (*units == 2) {
        *xch = PGYSP(PGID) / PGXPIN(PGID) * intomm;
        *ych = *xch;
    } else if (*units == 3) {
        *xch = PGYSP(PGID);
        *ych = PGYSP(PGID) * ratio;
    } else if (*units == 4) {
        *xch = PGYSP(PGID) / PGXSCL(PGID);
        *ych = PGYSP(PGID) * ratio / PGYSCL(PGID);
    } else {
        *xch = PGYSP(PGID) / PGXSZ(PGID);
        *ych = PGYSP(PGID) * ratio / PGYSZ(PGID);
        if (*units != 0)
            grwarn_("Invalid \"UNITS\" argument in PGQCS.", 34);
    }
}
