/* grfao.c -- Fortran-format output via '#' substitution
 * (port of src/grfao.f). */
#include "pgprot.h"

void grfao_(const char *format, int *l, char *str,
            const int *v1, const int *v2, const int *v3, const int *v4,
            int format_len, int str_len)
{
    int i, q = 0, val;
    int ll = 0;

    for (i = 0; i < format_len; i++) {
        if (ll >= str_len) {
            *l = ll;
            return;
        }
        if (format[i] != '#') {
            str[ll] = format[i];
            ll++;
        } else {
            q++;
            val = 0;
            if (q == 1) val = *v1;
            if (q == 2) val = *v2;
            if (q == 3) val = *v3;
            if (q == 4) val = *v4;
            ll += gritoc_(&val, str + ll, str_len - ll);
        }
    }
    *l = ll;
}
