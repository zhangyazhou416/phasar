/* grsymk.c -- marker code to Hershey symbol number
 * (port of src/grsymk.f; the DATA table lives in grsymk_data.c). */
#include "pgprot.h"

extern const int grsymk_hersh[304][4];

void grsymk_(const int *code, const int *font, int *symbol)
{
    int i;

    if (*code < 0 || *code > 303)
        i = 1;
    else
        i = *code;
    *symbol = grsymk_hersh[i][*font - 1];
}
