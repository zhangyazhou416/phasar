/* grxrgb.c -- HLS to RGB conversion (port of src/grxrgb.f). */
#include <math.h>

#include "pgprot.h"

void grxrgb_(const float *h, const float *l, const float *s,
             float *r, float *g, float *b)
{
    float ma, mi, hm;

    hm = fmodf(*h, 360.0f);
    if (hm < 0.0f)
        hm += 360.0f;
    if (*l <= 0.5f)
        ma = *l * (1.0f + *s);
    else
        ma = *l + *s - *l * *s;
    mi = 2.0f * *l - ma;
    if (hm < 60.0f)
        *r = mi + (ma - mi) * hm / 60.0f;
    else if (hm < 180.0f)
        *r = ma;
    else if (hm < 240.0f)
        *r = mi + (ma - mi) * (240.0f - hm) / 60.0f;
    else
        *r = mi;
    if (hm < 120.0f)
        *g = mi;
    else if (hm < 180.0f)
        *g = mi + (ma - mi) * (hm - 120.0f) / 60.0f;
    else if (hm < 300.0f)
        *g = ma;
    else
        *g = mi + (ma - mi) * (360.0f - hm) / 60.0f;
    if (hm < 60.0f || hm >= 300.0f)
        *b = ma;
    else if (hm < 120.0f)
        *b = mi + (ma - mi) * (120.0f - hm) / 60.0f;
    else if (hm < 240.0f)
        *b = mi;
    else
        *b = mi + (ma - mi) * (hm - 240.0f) / 60.0f;
    if (*r > 1.0f) *r = 1.0f;
    if (*r < 0.0f) *r = 0.0f;
    if (*g > 1.0f) *g = 1.0f;
    if (*g < 0.0f) *g = 0.0f;
    if (*b > 1.0f) *b = 1.0f;
    if (*b < 0.0f) *b = 0.0f;
}
