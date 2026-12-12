/* pgtext1.c -- PGTEXT, PGLAB, PGMTXT, PGPTXT
 * (ports of the same-named src/pg*.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <math.h>
#include <string.h>

void pgtext_(const float *x, const float *y, const char *text,
             int text_len)
{
    pgptxt_(x, y, (const float[]){0.0f}, (const float[]){0.0f},
            text, text_len);
}

void pglab_(const char *xlbl, const char *ylbl, const char *toplbl,
            int xlbl_len, int ylbl_len, int toplbl_len)
{
    pgbbuf_();
    pgmtxt_("T", (const float[]){2.0f}, (const float[]){0.5f},
            (const float[]){0.5f}, toplbl, 1, toplbl_len);
    pgmtxt_("B", (const float[]){3.2f}, (const float[]){0.5f},
            (const float[]){0.5f}, xlbl, 1, xlbl_len);
    pgmtxt_("L", (const float[]){2.2f}, (const float[]){0.5f},
            (const float[]){0.5f}, ylbl, 1, ylbl_len);
    pgebuf_();
}

/* Fortran INDEX(STR, SUB): 1-based position of SUB in STR (padded),
 * 0 if absent. */
static int pgstr_index(const char *str, int str_len,
                       const char *sub, int sub_len)
{
    int i, k;
    for (i = 0; i + sub_len <= str_len; i++) {
        int same = 1;
        for (k = 0; k < sub_len; k++) {
            char cs = (i + k) < str_len ? str[i + k] : ' ';
            if (cs != sub[k]) {
                same = 0;
                break;
            }
        }
        if (same)
            return i + 1;
    }
    return 0;
}

void pgmtxt_(const char *side, const float *disp, const float *coord,
             const float *fjust, const char *text,
             int side_len, int text_len)
{
    float angle, d = 0.0f, x, y, ratio;
    float xbox[4], ybox[4];
    int ci, i, l;
    char test[20];

    if (pgnoto_("PGMTXT", 6))
        return;
    l = grtrim_(text, text_len);
    if (l < 1)
        return;
    if (*fjust != 0.0f)
        grlen_(text, &d, l);
    d = d * *fjust;
    ratio = PGYPIN(PGID) / PGXPIN(PGID);
    grtoup_(test, side, (int)sizeof(test), side_len);
    /* INDEX(TEST,'B') etc.: Fortran INDEX over the blank-padded TEST */
    if (memchr(test, 'B', sizeof(test)) != NULL) {
        angle = 0.0f;
        x = PGXOFF(PGID) + *coord * PGXLEN(PGID) - d;
        y = PGYOFF(PGID) - PGYSP(PGID) * *disp;
    } else if (pgstr_index(test, (int)sizeof(test), "LV", 2) != 0) {
        angle = 0.0f;
        x = PGXOFF(PGID) - PGYSP(PGID) * *disp - d;
        y = PGYOFF(PGID) + *coord * PGYLEN(PGID) - 0.3f * PGYSP(PGID);
    } else if (memchr(test, 'L', sizeof(test)) != NULL) {
        angle = 90.0f;
        x = PGXOFF(PGID) - PGYSP(PGID) * *disp;
        y = PGYOFF(PGID) + *coord * PGYLEN(PGID) - d * ratio;
    } else if (memchr(test, 'T', sizeof(test)) != NULL) {
        angle = 0.0f;
        x = PGXOFF(PGID) + *coord * PGXLEN(PGID) - d;
        y = PGYOFF(PGID) + PGYLEN(PGID) + PGYSP(PGID) * *disp;
    } else if (pgstr_index(test, (int)sizeof(test), "RV", 2) != 0) {
        angle = 0.0f;
        x = PGXOFF(PGID) + PGXLEN(PGID) + PGYSP(PGID) * *disp - d;
        y = PGYOFF(PGID) + *coord * PGYLEN(PGID) - 0.3f * PGYSP(PGID);
    } else if (memchr(test, 'R', sizeof(test)) != NULL) {
        angle = 90.0f;
        x = PGXOFF(PGID) + PGXLEN(PGID) + PGYSP(PGID) * *disp;
        y = PGYOFF(PGID) + *coord * PGYLEN(PGID) - d * ratio;
    } else {
        grwarn_("Invalid \"SIDE\" argument in PGMTXT.", 33);
        return;
    }
    pgbbuf_();
    if (PGTBCI(PGID) >= 0) {
        grqtxt_(&angle, &x, &y, text, xbox, ybox, l);
        for (i = 1; i <= 4; i++) {
            xbox[i - 1] = (xbox[i - 1] - PGXORG(PGID)) / PGXSCL(PGID);
            ybox[i - 1] = (ybox[i - 1] - PGYORG(PGID)) / PGYSCL(PGID);
        }
        pgqci_(&ci);
        pgsci_(&PGTBCI(PGID));
        grfa_((const int[]){4}, xbox, ybox);
        pgsci_(&ci);
    }
    grtext_((const int[]){0}, &angle, (const int[]){1}, &x, &y,
            text, l);
    pgebuf_();
}

void pgptxt_(const float *x, const float *y, const float *angle,
             const float *fjust, const char *text, int text_len)
{
    int ci, i, l;
    float d = 0.0f, xp, yp;
    float xbox[4], ybox[4];

    if (pgnoto_("PGPTXT", 6))
        return;
    pgbbuf_();
    l = grtrim_(text, text_len);
    if (*fjust != 0.0f)
        grlen_(text, &d, l);
    xp = PGXORG(PGID) + *x * PGXSCL(PGID)
         - d * *fjust * cosf(*angle / 57.29578f);
    yp = PGYORG(PGID) + *y * PGYSCL(PGID)
         - d * *fjust * sinf(*angle / 57.29578f);
    if (PGTBCI(PGID) >= 0) {
        grqtxt_(angle, &xp, &yp, text, xbox, ybox, l);
        for (i = 1; i <= 4; i++) {
            xbox[i - 1] = (xbox[i - 1] - PGXORG(PGID)) / PGXSCL(PGID);
            ybox[i - 1] = (ybox[i - 1] - PGYORG(PGID)) / PGYSCL(PGID);
        }
        pgqci_(&ci);
        pgsci_(&PGTBCI(PGID));
        grfa_((const int[]){4}, xbox, ybox);
        pgsci_(&ci);
    }
    grtext_((const int[]){1}, angle, (const int[]){1}, &xp, &yp,
            text, l);
    pgebuf_();
}
