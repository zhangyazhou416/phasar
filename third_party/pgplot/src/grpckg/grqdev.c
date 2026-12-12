/* grqdev.c / grqdt.c -- inquire device name and device/type spec
 * (ports of src/grqdev.f and src/grqdt.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <string.h>

void grqdev_(char *device, int *l, int device_len)
{
    if (GRCIDE < 1) {
        pgstr_assign(device, device_len, "?", 1);
        *l = 1;
    } else {
        int len = GRFNLN(GRCIDE);
        if (len > GRFNMX)
            len = GRFNMX;
        pgstr_assign(device, device_len, GRFILE(GRCIDE),
                     len > 0 ? len : 0);
        *l = len;
    }
}

void grqdt_(char *device, int device_len)
{
    char type[14];
    int junk, l;
    char filepart[GRFNMX + 1];

    if (GRCIDE < 1) {
        grwarn_("GRQDT - no graphics device is active.", 38);
        pgstr_assign(device, device_len, "/NULL", 5);
        return;
    }
    grqtyp_(type, &junk, (int)sizeof(type));
    l = GRFNLN(GRCIDE);
    if (l <= 0) {
        /* DEVICE = '/'//TYPE (TYPE blank-padded at 14; grtrim later) */
        pgstr_assign(device, device_len, type, (int)sizeof(type));
        /* prepend '/' manually */
        {
            char tmp[GRFNMX + 1];
            int tl = grtrim_(type, (int)sizeof(type));
            pgstr_assign(tmp, (int)sizeof(tmp), "/", 1);
            pgstr_assign(tmp + 1, (int)sizeof(tmp) - 1, type, tl);
            pgstr_assign(device, device_len, tmp, tl + 1);
        }
    } else {
        pgstr_assign(filepart, (int)sizeof(filepart), GRFILE(GRCIDE), l);
        if (memchr(filepart, '/', (size_t)l) == NULL) {
            int fl = grtrim_(filepart, (int)sizeof(filepart));
            int tl = grtrim_(type, (int)sizeof(type));
            char tmp[2 * GRFNMX + 2];
            int k = 0;
            memcpy(tmp + k, filepart, (size_t)fl); k += fl;
            tmp[k++] = '/';
            memcpy(tmp + k, type, (size_t)tl); k += tl;
            pgstr_assign(device, device_len, tmp, k);
        } else {
            int fl = grtrim_(filepart, (int)sizeof(filepart));
            int tl = grtrim_(type, (int)sizeof(type));
            char tmp[2 * GRFNMX + 3];
            int k = 0;
            tmp[k++] = '"';
            memcpy(tmp + k, filepart, (size_t)fl); k += fl;
            tmp[k++] = '"';
            tmp[k++] = '/';
            memcpy(tmp + k, type, (size_t)tl); k += tl;
            pgstr_assign(device, device_len, tmp, k);
        }
    }
}
