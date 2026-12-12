/* pgqdt.c / pgqndt.c -- list available device types
 * (ports of src/pgqdt.f and src/pgqndt.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <string.h>

void pgqndt_(int *ndev)
{
    float rbuf[6];
    int nbuf = 0, lchr = 0;
    char chr[64];
    const int zero = 0;

    pginit_();
    grexec_(&zero, &zero, rbuf, &nbuf, chr, &lchr, (int)sizeof(chr));
    *ndev = (int)(rbuf[0] + 0.5f);
}

void pgqdt_(const int *n, char *type, int *tlen, char *descr, int *dlen,
            int *inter, int type_len, int descr_len)
{
    int ndev, nbuf, lchr, l1, l2;
    float rbuf[6];
    char chr[80];

    pginit_();
    pgstr_assign(type, type_len, "error", 5);
    *tlen = 0;
    pgstr_assign(descr, descr_len, " ", 1);
    *dlen = 0;
    *inter = 1;
    pgqndt_(&ndev);
    if (*n >= 1 && *n <= ndev) {
        nbuf = 0;
        grexec_(n, (const int[]){1}, rbuf, &nbuf, chr, &lchr,
                (int)sizeof(chr));
        if (lchr > 0) {
            /* L1 = INDEX(CHR(1:LCHR), ' ') (1-based, 0 if none). */
            l1 = 0;
            while (l1 < lchr && chr[l1] != ' ')
                l1++;
            l1++;
            if (l1 > 1) {
                char t[64];
                int tl;
                t[0] = '/';
                tl = 1;
                memcpy(t + 1, chr, (size_t)(l1 - 1));
                tl += l1 - 1;
                pgstr_assign(type, type_len, t, tl);
                *tlen = l1 < type_len ? l1 : type_len;
            }
            /* L2 = INDEX(CHR(1:LCHR), '('). */
            l2 = 0;
            while (l2 < lchr && chr[l2] != '(')
                l2++;
            l2++;
            if (l2 > 0) {
                pgstr_assign(descr, descr_len, chr + l2 - 1,
                             lchr - l2 + 1);
                *dlen = (lchr - l2 + 1) < descr_len
                        ? (lchr - l2 + 1) : descr_len;
            }
            grexec_(n, (const int[]){4}, rbuf, &nbuf, chr, &lchr,
                    (int)sizeof(chr));
            if (chr[0] == 'H')
                *inter = 0;
        }
    }
}
