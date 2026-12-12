/* pgqinf.c -- inquire general information (port of src/pgqinf.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <string.h>

void pgqinf_(const char *item, char *value, int *length,
             int item_len, int value_len)
{
    int ier = 0, l1;
    int inter;
    char test[8];
    char dev1[64];

    pginit_();
    grtoup_(test, item, (int)sizeof(test), item_len);

    if (pgstr_eq(test, (int)sizeof(test), "USER", 4)) {
        gruser_(value, length, value_len);
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "NOW", 3)) {
        grdate_(value, length, value_len);
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "VERSION", 7)) {
        pgstr_assign(value, value_len, "v5.2.2", 6);
        *length = 6;
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "STATE", 5)) {
        if (PGID < 1 || PGID > PGMAXD || PGDEVS(PGID) == 0) {
            pgstr_assign(value, value_len, "CLOSED", 6);
            *length = 6;
        } else {
            pgstr_assign(value, value_len, "OPEN", 4);
            *length = 4;
        }
        ier = 1;
    } else if (PGID < 1 || PGID > PGMAXD) {
        ier = 0;
    } else if (PGDEVS(PGID) == 0) {
        ier = 0;
    } else if (pgstr_eq(test, (int)sizeof(test), "DEV/TYPE", 8)) {
        grqdt_(value, value_len);
        *length = grtrim_(value, value_len);
        ier = (*length > 0) ? 1 : 0;
    } else if (pgstr_eq(test, (int)sizeof(test), "DEVICE", 6) ||
               pgstr_eq(test, (int)sizeof(test), "FILE", 4)) {
        grqdev_(value, length, value_len);
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "TERMINAL", 8)) {
        int same;
        grqdev_(dev1, &l1, (int)sizeof(dev1));
        if (l1 >= 1)
            grtter_(dev1, &same, l1);
        else
            same = 0;
        if (same) {
            pgstr_assign(value, value_len, "YES", 3);
            *length = 3;
        } else {
            pgstr_assign(value, value_len, "NO", 2);
            *length = 2;
        }
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "TYPE", 4)) {
        grqtyp_(value, &inter, value_len);
        *length = grtrim_(value, value_len);
        ier = (*length > 0) ? 1 : 0;
    } else if (pgstr_eq(test, (int)sizeof(test), "HARDCOPY", 8)) {
        grqtyp_(value, &inter, value_len);
        if (inter) {
            pgstr_assign(value, value_len, "NO", 2);
            *length = 2;
        } else {
            pgstr_assign(value, value_len, "YES", 3);
            *length = 3;
        }
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "CURSOR", 6)) {
        grqcap_(dev1, (int)sizeof(dev1));
        if (dev1[1] == 'N') {
            pgstr_assign(value, value_len, "NO", 2);
            *length = 2;
        } else {
            pgstr_assign(value, value_len, "YES", 3);
            *length = 3;
        }
        ier = 1;
    } else if (pgstr_eq(test, (int)sizeof(test), "SCROLL", 6)) {
        grqcap_(dev1, (int)sizeof(dev1));
        if (dev1[10] != 'S') {
            pgstr_assign(value, value_len, "NO", 2);
            *length = 2;
        } else {
            pgstr_assign(value, value_len, "YES", 3);
            *length = 3;
        }
        ier = 1;
    } else {
        ier = 0;
    }

    if (ier != 1) {
        pgstr_assign(value, value_len, "?", 1);
        *length = 1;
    } else if (*length < 1) {
        *length = 1;
        pgstr_assign(value, value_len, " ", 1);
    }
}
