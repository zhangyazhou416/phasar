/* pgqtxt.c -- inquire text bounding box in world coords
 * (port of src/pgqtxt.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <math.h>
#include <string.h>

void pgqtxt_(const float *x, const float *y, const float *angle,
             const float *fjust, const char *text,
             float xbox[], float ybox[], int text_len)
{
    int i, l;
    float d = 0.0f, xoffs, yoffs, xp, yp;
    float xpbox[4], ypbox[4];

    if (pgnoto_("PGQTXT", 6))
        return;
    l = grtrim_(text, text_len);
    if (l <= 0) {
        for (i = 1; i <= 4; i++) {
            xbox[i - 1] = *x;
            ybox[i - 1] = *y;
        }
    } else {
        if (*fjust != 0.0f)
            grlen_(text, &d, l);
        xoffs = PGXORG(PGID) - d * *fjust * cosf(*angle / 57.29578f);
        yoffs = PGYORG(PGID) - d * *fjust * sinf(*angle / 57.29578f);
        xp = *x * PGXSCL(PGID) + xoffs;
        yp = *y * PGYSCL(PGID) + yoffs;
        grqtxt_(angle, &xp, &yp, text, xpbox, ypbox, l);
        for (i = 1; i <= 4; i++) {
            xbox[i - 1] = (xpbox[i - 1] - PGXORG(PGID)) / PGXSCL(PGID);
            ybox[i - 1] = (ypbox[i - 1] - PGYORG(PGID)) / PGYSCL(PGID);
        }
    }
}
