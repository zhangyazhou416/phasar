/* pgmsg.c -- GRMSG: plain message to standard output
 * (port of src/grmsg.f; no "%PGPLOT," prefix, one leading space). */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>

void grmsg_(const char *text, int text_len)
{
    int l = grtrim_(text, text_len);
    if (l > 0)
        printf(" %.*s\n", l, text);
}
