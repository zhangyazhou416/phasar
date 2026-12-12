/* grdtyp.c -- decode device type string (port of src/grdtyp.f).
 * NOTE (original behavior): on match this sets GRGTYP as well --
 * GROPEN relies on that side effect. */
#include "pgprot.h"

#include <string.h>

int grdtyp_(const char *text, int text_len)
{
    int code, i, l, match;
    float rbuf[6];
    int nbuf, lchr;
    char chr[32];

    int result = 0;
    l = grtrim_(text, text_len);
    if (l < 1)
        return result;
    match = 0;
    code = 0;
    grexec_((const int[]){0}, (const int[]){0}, rbuf, &nbuf, chr, &lchr,
            (int)sizeof(chr));
    int ndev = (int)(rbuf[0] + 0.5f);
    for (i = 1; i <= ndev; i++) {
        grexec_(&i, (const int[]){1}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        if (lchr > 0) {
            /* TEXT(1:L) == CHR(1:L) with exact-match check at CHR(L+1). */
            int j;
            int same = 1;
            for (j = 0; j < l; j++) {
                if (text[j] != chr[j]) {
                    same = 0;
                    break;
                }
            }
            if (same) {
                char nxt = (l < (int)sizeof(chr)) ? chr[l] : ' ';
                if (nxt == ' ') {
                    /* exact match */
                    result = i;
                    GRGTYP = result;
                    return result;
                } else {
                    match++;
                    code = i;
                }
            }
        }
    }
    if (match == 0) {
        result = 0;
    } else if (match == 1) {
        result = code;
        GRGTYP = result;
    } else {
        result = -1;
    }
    return result;
}
