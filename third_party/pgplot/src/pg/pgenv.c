/* pgenv.c -- environment setup (port of src/pgenv.f). */
#include <stdio.h>
#include "pgprot.h"
#include "pgstr.h"
#include "pgsys.h"

#include <string.h>

void pgenv_(const float *xmin, const float *xmax,
            const float *ymin, const float *ymax,
            const int *just, const int *axis)
{
    char xopts[10 + 1], yopts[10 + 1], envopt[10 + 1], temp[10 + 1];
    int l;

    if (pgnoto_("PGENV", 5))
        return;
    pgpage_();
    pgvstd_();
    if (*xmin == *xmax) {
        grwarn_("invalid x limits in PGENV: XMIN = XMAX.", 36);
        return;
    } else if (*ymin == *ymax) {
        grwarn_("invalid y limits in PGENV: YMIN = YMAX.", 36);
        return;
    }
    if (*just == 1) {
        pgwnad_(xmin, xmax, ymin, ymax);
    } else {
        pgswin_(xmin, xmax, ymin, ymax);
    }
    strcpy(yopts, "*");
    if (*axis == -2) {
        strcpy(xopts, " ");
    } else if (*axis == -1) {
        strcpy(xopts, "BC");
    } else if (*axis == 0) {
        strcpy(xopts, "BCNST");
    } else if (*axis == 1) {
        strcpy(xopts, "ABCNST");
    } else if (*axis == 2) {
        strcpy(xopts, "ABCGNST");
    } else if (*axis == 10) {
        strcpy(xopts, "BCNSTL");
        strcpy(yopts, "BCNST");
    } else if (*axis == 20) {
        strcpy(xopts, "BCNST");
        strcpy(yopts, "BCNSTL");
    } else if (*axis == 30) {
        strcpy(xopts, "BCNSTL");
        strcpy(yopts, "BCNSTL");
    } else {
        grwarn_("PGENV: illegal AXIS argument.", 28);
        strcpy(xopts, "BCNST");
    }
    if (strcmp(yopts, "*") == 0)
        strcpy(yopts, xopts);
    grgenv_("ENVOPT", envopt, &l, 6, (int)sizeof(envopt));
    if (l > 0 && *axis >= 0) {
        int ml;
        ml = snprintf(temp, sizeof(temp), "%.*s", l, envopt);
        memmove(xopts + l, xopts, strlen(xopts) + 1);
        memcpy(xopts, envopt, (size_t)l);
        if (strlen(xopts) > 10) xopts[10] = '\0';
        ml = snprintf(temp, sizeof(temp), "%.*s", l, envopt);
        memmove(yopts + l, yopts, strlen(yopts) + 1);
        memcpy(yopts, envopt, (size_t)l);
        if (strlen(yopts) > 10) yopts[10] = '\0';
        (void)ml;
    }
    pgbox_(xopts, (const float[]){0.0f}, (const int[]){0},
           yopts, (const float[]){0.0f}, (const int[]){0},
           (int)strlen(xopts), (int)strlen(yopts));
}

void pgwnad_(const float *x1, const float *x2,
             const float *y1, const float *y2)
{
    float scale, oxlen, oylen;

    if (pgnoto_("PGWNAD", 6))
        return;
    if (*x1 == *x2) {
        grwarn_("invalid x limits in PGWNAD: X1 = X2.", 36);
    } else if (*y1 == *y2) {
        grwarn_("invalid y limits in PGWNAD: Y1 = Y2.", 36);
    } else {
        float ax = *x2 - *x1 < 0 ? *x1 - *x2 : *x2 - *x1;
        float ay = *y2 - *y1 < 0 ? *y1 - *y2 : *y2 - *y1;
        float sx = PGXLEN(PGID) / ax / PGXPIN(PGID);
        float sy = PGYLEN(PGID) / ay / PGYPIN(PGID);
        scale = sx < sy ? sx : sy;
        PGXSCL(PGID) = scale * PGXPIN(PGID);
        PGYSCL(PGID) = scale * PGYPIN(PGID);
        oxlen = PGXLEN(PGID);
        oylen = PGYLEN(PGID);
        PGXLEN(PGID) = PGXSCL(PGID) * ax;
        PGYLEN(PGID) = PGYSCL(PGID) * ay;
        PGXVP(PGID) += 0.5f * (oxlen - PGXLEN(PGID));
        PGYVP(PGID) += 0.5f * (oylen - PGYLEN(PGID));
        PGXOFF(PGID) = PGXVP(PGID) + (float)(PGNXC(PGID) - 1) * PGXSZ(PGID);
        PGYOFF(PGID) = PGYVP(PGID) +
                       (float)(PGNY(PGID) - PGNYC(PGID)) * PGYSZ(PGID);
        pgswin_(x1, x2, y1, y2);
    }
}
