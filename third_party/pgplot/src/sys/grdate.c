/* grdate.c -- get date and time as character string
 * (port of sys/grdate.c, byte-for-byte). */
#include "pgprot.h"

#include <time.h>
#include <string.h>

void grdate_(char *string, int *slen, int maxlen)
{
    char vtime[18];     /* output string compilation buffer */
    char *utime;        /* returned string from ctime() */
    time_t x;
    size_t i;

    time(&x);
    utime = ctime(&x);

    vtime[0] = utime[8];
    vtime[1] = utime[9];
    vtime[2] = '-';
    vtime[3] = utime[4];
    vtime[4] = utime[5];
    vtime[5] = utime[6];
    vtime[6] = '-';
    vtime[7] = utime[20];
    vtime[8] = utime[21];
    vtime[9] = utime[22];
    vtime[10] = utime[23];
    vtime[11] = ' ';
    strncpy(vtime + 12, utime + 11, 5);
    vtime[17] = '\0';

    strncpy(string, vtime, (size_t)maxlen);
    for (i = 17; i < (size_t)maxlen; i++)
        string[i] = ' ';
}
