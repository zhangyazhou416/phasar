/* pgsvp.c -- set viewport (normalized device coordinates)
 * (port of src/pgsvp.f). */
#include "pgprot.h"

void pgsvp_(const float *xleft, const float *xright,
            const float *ybot, const float *ytop)
{
    float xs, ys;
    if (pgnoto_("PGSVP", 5))
        return;
    if (*xleft >= *xright || *ybot >= *ytop) {
        grwarn_("PGSVP ignored: invalid arguments", 31);
        return;
    }
    xs = PGXSZ(PGID) / PGXPIN(PGID);
    ys = PGYSZ(PGID) / PGYPIN(PGID);
    pgvsiz_(&(float){*xleft * xs}, &(float){*xright * xs},
            &(float){*ybot * ys}, &(float){*ytop * ys});
}
