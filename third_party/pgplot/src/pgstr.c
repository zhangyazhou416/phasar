/* pgstr.c -- Fortran CHARACTER semantics helpers.
 * Ports: src/grtrim.f, src/grtoup.f, src/gritoc.f, src/grctoi.f */
#include "pgstr.h"

#include <math.h>

/* Fortran NINT: round to nearest, ties away from zero. */
int nintf_(float v)
{
    return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

/* Fortran INDEX over a char within a fixed-length string. */
int pgstr_index_c(const char *s, int n, char c)
{
    int i;
    for (i = 0; i < n; i++)
        if (s[i] == c)
            return i + 1;
    return 0;
}

/* Fortran SIGN(x, y): |x| with the sign of y (y >= 0 => +). */
float fsign2(float x, float y)
{
    return y >= 0.0f ? fabsf(x) : -fabsf(x);
}

void pgstr_assign(char *dst, int dst_len, const char *src, int src_len)
{
    int i, n = src_len < dst_len ? src_len : dst_len;
    for (i = 0; i < n; i++)
        dst[i] = src[i];
    if (dst_len > src_len) {
        for (i = src_len; i < dst_len; i++)
            dst[i] = ' ';
    }
}

int pgstr_eq(const char *a, int a_len, const char *b, int b_len)
{
    int i, n = a_len > b_len ? a_len : b_len;
    for (i = 0; i < n; i++) {
        char ca = i < a_len ? a[i] : ' ';
        char cb = i < b_len ? b[i] : ' ';
        if (ca != cb)
            return 0;
    }
    return 1;
}

/* C*GRTRIM -- length of string excluding trailing blanks (grtrim.f).
 * The IF (S.EQ.' ') early exit of the original is subsumed by the
 * scan below: it returns 0 when no non-blank exists. */
int grtrim_(const char *s, int s_len)
{
    int i;
    for (i = s_len; i >= 1; i--) {
        if (s[i - 1] != ' ')
            return i;
    }
    return 0;
}

/* C*GRTOUP -- convert string to upper case (grtoup.f). Only ASCII
 * a..z are folded, exactly as the original ICHAR range test. */
void grtoup_(char *dst, const char *src, int dst_len, int src_len)
{
    int i, n, nch = src_len < dst_len ? src_len : dst_len;
    for (i = 0; i < nch; i++) {
        n = (unsigned char)src[i];
        dst[i] = (char)((n >= 97 && n <= 122) ? n - 32 : n);
    }
    if (dst_len > src_len) {
        for (i = src_len; i < dst_len; i++)
            dst[i] = ' ';
    }
}

/* C*GRITOC -- convert integer to character string (gritoc.f).
 * Digits are generated in reverse order, a minus sign appended, then
 * the result reversed in place. Only the leading L characters are
 * written; the rest of STR is left untouched (original behavior). */
int gritoc_(const int *ival, char *str, int str_len)
{
    static const char digits[] = "0123456789";
    int d, i = 0, j, l, ii;
    int intval = *ival < 0 ? -*ival : *ival;
    char k;

    /* Generate digits in reverse order. */
    for (;;) {
        i++;
        d = 1 + intval % 10;
        str[i - 1] = digits[d - 1];
        intval /= 10;
        if (!(i < str_len && intval != 0))
            break;
    }
    /* Add minus sign if necessary. */
    if (*ival < 0 && i < str_len) {
        i++;
        str[i - 1] = '-';
    }
    /* Reverse string in place. */
    ii = i;
    l = i / 2;
    for (j = 1; j <= l; j++) {
        k = str[ii - 1];
        str[ii - 1] = str[j - 1];
        str[j - 1] = k;
        ii--;
    }
    return i;
}

/* C*GRCTOI -- read an integer from a character string (grctoi.f).
 * S is a 1-based-indexed Fortran string; *ipos advances past the
 * parsed characters. No overflow detection (original behavior). */
int grctoi_(const char *s, int *ipos, int s_len)
{
    int i = *ipos;
    int sign = 1;
    int x = 0;

    if (i <= s_len) {
        if (s[i - 1] == '+') {
            i++;
        } else if (s[i - 1] == '-') {
            i++;
            sign = -1;
        }
        for (;;) {
            if (i > s_len)
                break;
            if (s[i - 1] >= '0' && s[i - 1] <= '9') {
                x = x * 10 + (s[i - 1] - '0');
                i++;
            } else {
                break;
            }
        }
    }
    *ipos = i;
    return x * sign;
}
