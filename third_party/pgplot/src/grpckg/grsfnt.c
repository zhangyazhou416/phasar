/* grsfnt.c -- set character font (port of src/grsfnt.f).
 * NOTE: the original has a latent quirk -- an invalid font warns and
 * uses I=1 but then compares IF (not I) against GRCFNT and stores I. */
#include "pgprot.h"

void grsfnt_(const int *if_)
{
    int i;

    if (GRCIDE < 1) {
        grwarn_("GRSFNT - no graphics device is active.", 38);
        return;
    }
    if (*if_ < 1 || *if_ > 4) {
        grwarn_("Illegal font selected: font 1 used.", 33);
        i = 1;
    } else {
        i = *if_;
    }
    if (*if_ == GRCFNT(GRCIDE))
        return;
    GRCFNT(GRCIDE) = i;
}
