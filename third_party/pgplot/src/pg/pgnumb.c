/* pgnumb.c -- format a number using PGPLOT escape sequences
 * (port of src/pgnumb.f). WORK/WEXP are CHARACTER*20 in the original;
 * string semantics via the pgstr helpers. */
#include "pgprot.h"
#include "pgstr.h"

#include <string.h>

void pgnumb_(const int *mm, const int *pp, const int *form,
             char *string, int *nc, int string_len)
{
    char work[20 + 1], wexp[20 + 1], temp[20 + 1];
    int m, p, nd, i, j, k, nbp;
    int minus;
    const char times[2] = { '\\', 'x' };
    const char up[2] = { '\\', 'u' };
    const char down[2] = { '\\', 'd' };

    memset(work, ' ', sizeof(work));
    memset(wexp, ' ', sizeof(wexp));
    memset(temp, ' ', sizeof(temp));

    if (*mm == 0) {
        pgstr_assign(string, string_len, "0", 1);
        *nc = 1;
        return;
    }
    minus = *mm < 0;
    m = *mm < 0 ? -*mm : *mm;
    p = *pp;
    j = 10;
    while (m != 0) {                 /* DO 10 / GOTO 10 */
        k = m % 10;
        m = m / 10;
        work[j - 1] = (char)('0' + k);
        j--;
    }
    /* TEMP = WORK(J+1:); WORK = TEMP; ND = 10-J */
    pgstr_assign(temp, (int)sizeof(temp), work + j, 10 - j);
    pgstr_assign(work, (int)sizeof(work), temp, (int)sizeof(temp));
    nd = 10 - j;
    while (work[nd - 1] == '0') {    /* DO 20 */
        nd--;
        p++;
    }
    nbp = nd + (p < 0 ? p : 0);
    if (p >= 0 && ((*form == 0 && p + nd <= 4) ||
                   (*form == 1 && p + nd <= 10))) {
        for (i = 1; i <= p; i++) {
            nd++;
            work[nd - 1] = '0';
        }
        p = 0;
    } else if (*form != 2 && nbp >= 1 && nbp <= 4 && nbp < nd) {
        /* TEMP = WORK(NBP+1:ND); WORK(NBP+2:ND+1) = TEMP;
         * WORK(NBP+1) = '.'; ND = ND+1 */
        pgstr_assign(temp, (int)sizeof(temp), work + nbp, nd - nbp);
        memmove(work + nbp + 1, temp, (size_t)(nd - nbp));
        work[nbp] = '.';
        nd++;
        p = 0;
    } else {
        p = p + nd - 1;
        if (*form != 2 && p == -1) {
            pgstr_assign(temp, (int)sizeof(temp), work, (int)sizeof(work));
            pgstr_assign(work, (int)sizeof(work), "0", 1);
            pgstr_assign(work + 1, (int)sizeof(work) - 1, temp,
                         (int)sizeof(temp));
            nd++;
            p = 0;
        } else if (*form != 2 && p == -2) {
            pgstr_assign(temp, (int)sizeof(temp), work, (int)sizeof(work));
            pgstr_assign(work, (int)sizeof(work), "00", 2);
            pgstr_assign(work + 2, (int)sizeof(work) - 2, temp,
                         (int)sizeof(temp));
            nd += 2;
            p = 0;
        }
        if (nd > 1) {
            /* TEMP = WORK(2:ND); WORK(3:ND+1) = TEMP; WORK(2)='.'; ND++ */
            pgstr_assign(temp, (int)sizeof(temp), work + 1, nd - 1);
            memmove(work + 2, temp, (size_t)(nd - 1));
            work[1] = '.';
            nd++;
        }
    }
    if (p != 0) {
        /* WORK(ND+1:ND+6) = TIMES//10//UP */
        memcpy(work + nd, times, 2);
        memcpy(work + nd + 2, "10", 2);
        memcpy(work + nd + 4, up, 2);
        nd += 6;
        if (p < 0) {
            p = -p;
            nd++;
            work[nd - 1] = '-';
        }
        j = 10;
        while (p != 0) {             /* DO 40 */
            k = p % 10;
            p = p / 10;
            wexp[j - 1] = (char)('0' + k);
            j--;
        }
        /* WORK(ND+1:) = WEXP(J+1:10); ND = ND+10-J */
        pgstr_assign(work + nd, (int)sizeof(work) - nd, wexp + j, 10 - j);
        nd += 10 - j;
        /* IF (WORK(1:3).EQ.'1'//TIMES) */
        if (work[0] == '1' && work[1] == times[0] && work[2] == times[1]) {
            pgstr_assign(temp, (int)sizeof(temp), work + 3,
                         (int)sizeof(work) - 3);
            pgstr_assign(work, (int)sizeof(work), temp, (int)sizeof(temp));
            nd -= 3;
        }
        memcpy(work + nd, down, 2);
        nd += 2;
    }
    if (minus) {
        /* STRING = '-'//WORK(1:ND) */
        pgstr_assign(string, string_len, "-", 1);
        pgstr_assign(string + 1, string_len - 1, work, nd);
        *nc = nd + 1;
    } else {
        pgstr_assign(string, string_len, work, nd);
        *nc = nd;
    }
    if (*nc > string_len) {
        pgstr_assign(string, string_len, "*", 1);
        *nc = 1;
    }
}
