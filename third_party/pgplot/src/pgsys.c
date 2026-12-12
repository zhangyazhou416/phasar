/* pgsys.c -- system interface layer.
 * Ports: sys/grgenv.f, src/grwarn.f, sys/grgmsg.f, src/grgfil.f.in */
#include "pgsys.h"
#include "pgstr.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <io.h>
#ifndef F_OK
#define F_OK 0
#endif
#define GR_ACCESS _access
#else
#include <unistd.h>
#define GR_ACCESS access
#endif

#include "pgplot/pgplot_config.h"

/* C*GRGENV -- get value of PGPLOT environment parameter (grgenv.f).
 * Original: TEST = 'PGPLOT_'//NAME truncated at 32 chars at the first
 * blank; L is the trailing-blank-trimmed length of the padded VALUE. */
void grgenv_(const char *name, char *value, int *l,
             int name_len, int value_len)
{
    char test[33];
    int lin = 0, i, n;
    const char *v;

    memcpy(test, "PGPLOT_", 7);
    lin = 7;
    for (i = 0; i < name_len && lin < 32; i++) {
        if (name[i] == ' ')
            break;
        test[lin++] = name[i];
    }
    test[lin] = '\0';

    v = getenv(test);
    if (v == NULL)
        v = "";
    n = (int)strlen(v);
    if (n > value_len)
        n = value_len;
    memset(value, ' ', value_len);
    memcpy(value, v, (size_t)n);

    *l = grtrim_(value, value_len);
}

/* C*GRWARN -- issue warning message to user (grwarn.f).
 * WRITE(*,'(1X,2A)') -> one leading space on standard output. */
void grwarn_(const char *text, int text_len)
{
    int l = grtrim_(text, text_len);
    if (l > 0)
        printf(" %%PGPLOT, %.*s\n", l, text);
}

/* C*GRGMSG -- print system message number (grgmsg.f).
 * Original formats '(I10)' (right-justified in 10 columns). */
void grgmsg_(const int *status)
{
    char buffer[16];
    char msg[64];
    snprintf(buffer, sizeof(buffer), "%10d", *status);
    snprintf(msg, sizeof(msg), "system message number: %s", buffer);
    grwarn_(msg, (int)strlen(msg));
}

/* C*GRGFIL -- find data file (grgfil.f.in). DEFDIR comes from the
 * build configuration (PGPLOT_DEFAULT_DATA_DIR, with trailing '/'). */
void grgfil_(const char *type, char *name, int type_len, int name_len)
{
    static const char defdir[] = PGPLOT_DEFAULT_DATA_DIR;
    const char *deflt;
    int deflt_len;
    char ff[256];
    char vbuf[256];
    int l, i, debug;

    grgenv_("DEBUG", vbuf, &debug, 5, (int)sizeof(vbuf));
    debug = debug > 0;

    if (pgstr_eq(type, type_len, "FONT", 4)) {
        deflt = "grfont.dat";
    } else if (pgstr_eq(type, type_len, "RGB", 3)) {
        deflt = "rgb.txt";
    } else {
        grwarn_("Internal error in routine GRGFIL",
                (int)strlen("Internal error in routine GRGFIL"));
        pgstr_assign(name, name_len, " ", 1);
        return;
    }
    deflt_len = (int)strlen(deflt);

    /* Try each possibility in turn. */
    for (i = 1; i <= 4; i++) {
        l = 0;
        if (i == 1) {
            grgenv_(type, ff, &l, type_len, (int)sizeof(ff));
        } else if (i == 2 || i == 3) {
            int ld;
            grgenv_("DIR", vbuf, &ld, 3, (int)sizeof(vbuf));
            if (ld > 0) {
                memcpy(ff, vbuf, (size_t)ld);
                if (i == 3)
                    ff[ld++] = '/';
                memcpy(ff + ld, deflt, (size_t)deflt_len);
                l = ld + deflt_len;
            }
        } else {
            int ld = (int)strlen(defdir);
            memcpy(ff, defdir, (size_t)ld);
            memcpy(ff + ld, deflt, (size_t)deflt_len);
            l = ld + deflt_len;
        }
        if (l > 0) {
            if (debug) {
                char msg[300];
                int ml;
                ml = snprintf(msg, sizeof(msg), "Looking for %.*s", l, ff);
                grwarn_(msg, ml);
            }
            ff[l] = '\0';
            if (GR_ACCESS(ff, F_OK) == 0) {
                pgstr_assign(name, name_len, ff, l);
                return;
            } else if (debug) {
                grwarn_("WARNING: file not found", 23);
            }
        }
    }
    /* Failed to find the file. */
    pgstr_assign(name, name_len, deflt, deflt_len);
}
