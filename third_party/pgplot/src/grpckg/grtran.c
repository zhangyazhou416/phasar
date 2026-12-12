/* grtran.c -- set transform after selecting (port of src/grtran.f). */
#include "pgprot.h"

void grtran_(const int *ident, const float *xorg, const float *yorg,
             const float *xscale, const float *yscale)
{
    grslct_(ident);
    grtrn0_(xorg, yorg, xscale, yscale);
}
