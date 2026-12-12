/* grtter.c -- is the device a terminal? (port of sys/grtter.f +
 * sys/grtrml.f: the terminal name is "/dev/tty"). */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

void grtter_(const char *string, int *same, int string_len)
{
    /* GRTRML: STRING = '/dev/tty'; L = 8 */
    const char t[] = "/dev/tty";
    /* SAME = (STRING .EQ. T(:L)) -- blank-padded comparison */
    *same = pgstr_eq(string, string_len, t, 8) ? 1 : 0;
    (void)isatty;
}
