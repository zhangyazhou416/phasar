/* grgcom.c -- read a line from standard input with a prompt
 * (port of sys/grgcom.f).
 * Fortran: WRITE(*,'(1X,A,$)') PROMPT  -> " <prompt>" with no newline;
 *          READ(*,'(A)') STRING        -> one line, blank padded;
 *          trailing-blank trim gives L. */
#include "pgprot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int grgcom_(char *string, const char *prompt, int *l,
            int string_len, int prompt_len)
{
    char *line;

    printf(" %.*s", prompt_len, prompt);
    fflush(stdout);

    line = (char *)malloc((size_t)string_len + 2);
    if (line == NULL) {
        *l = 0;
        return 0;
    }
    if (fgets(line, string_len + 2, stdin) == NULL) {
        free(line);
        *l = 0;
        return 0;   /* IER .NE. 0: read failed (EOF) */
    }
    /* Strip the newline, truncate/pad to string_len like Fortran. */
    {
        size_t n = strlen(line);
        if (n > 0 && line[n - 1] == '\n')
            line[n - 1] = '\0';
        memset(string, ' ', (size_t)string_len);
        n = strlen(line);
        if (n > (size_t)string_len)
            n = (size_t)string_len;
        memcpy(string, line, n);
    }
    free(line);

    *l = string_len;
    while (*l > 0 && string[*l - 1] == ' ')
        (*l)--;
    return 1;
}
