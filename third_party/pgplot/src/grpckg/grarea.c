/* grarea.c -- define plot sub-area (port of src/grarea.f). */
#include "pgprot.h"

void grarea_(const int *ident, const float *x0, const float *y0,
             const float *xsize, const float *ysize)
{
    grslct_(ident);
    if (*xsize <= 0.0f || *ysize <= 0.0f) {
        GRXMIN(*ident) = 0.0f;
        GRXMAX(*ident) = (float)GRXMXA(*ident);
        GRYMIN(*ident) = 0.0f;
        GRYMAX(*ident) = (float)GRYMXA(*ident);
    } else {
        GRXMIN(*ident) = *x0 > 0.0f ? *x0 : 0.0f;
        GRYMIN(*ident) = *y0 > 0.0f ? *y0 : 0.0f;
        {
            float xm = (float)GRXMXA(*ident);
            float ym = (float)GRYMXA(*ident);
            GRXMAX(*ident) = (*xsize + *x0) < xm ? (*xsize + *x0) : xm;
            GRYMAX(*ident) = (*ysize + *y0) < ym ? (*ysize + *y0) : ym;
        }
    }
}
