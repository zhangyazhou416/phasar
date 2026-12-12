/* pgeras.c -- erase viewport (port of src/pgeras.f). */
#include "pgprot.h"

void pgeras_(void)
{
    int ci, fs;
    float xv1, xv2, yv1, yv2, xw1, xw2, yw1, yw2;

    pgbbuf_();
    pgqci_(&ci);
    pgqfs_(&fs);
    pgsci_((const int[]){0});
    pgsfs_((const int[]){1});
    pgqwin_(&xw1, &xw2, &yw1, &yw2);
    pgqvp_((const int[]){0}, &xv1, &xv2, &yv1, &yv2);
    pgsvp_((const float[]){0.0f}, (const float[]){1.0f},
           (const float[]){0.0f}, (const float[]){1.0f});
    pgrect_(&xw1, &xw2, &yw1, &yw2);
    pgsvp_(&xv1, &xv2, &yv1, &yv2);
    pgsci_(&ci);
    pgsfs_(&fs);
    pgebuf_();
}
