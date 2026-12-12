/* grskpb.c -- skip blanks and tabs (port of src/grskpb.f). */
#include "pgprot.h"

void grskpb_(const char *s, int *i, int s_len)
{
    for (;;) {
        if (*i > s_len)
            return;
        if (s[*i - 1] != ' ' && s[*i - 1] != '\t')
            return;
        (*i)++;
    }
}
