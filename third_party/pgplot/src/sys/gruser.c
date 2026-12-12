/* gruser.c -- get user name (port of sys/gruser.c, PG_PPU naming). */
#include "pgprot.h"

#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

void gruser_(char *string, int *length, int maxlen)
{
#ifdef _WIN32
    char buf[256];
    DWORD sz = (DWORD)sizeof(buf);
    /* getlogin() equivalent: the OS account name (system32/kernel32). */
    const char *user = GetUserNameA(buf, &sz) ? buf : "";
#else
    const char *user = getlogin();
#endif
    int i;

    if (!user)
        user = "";
    for (i = 0; i < maxlen && user[i]; i++)
        string[i] = user[i];
    /* Return the un-padded length. */
    *length = i;
    for (; i < maxlen; i++)
        string[i] = ' ';
}
