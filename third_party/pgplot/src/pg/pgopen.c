/* pgopen.c -- open a graphics device (port of src/pgopen.f). */
#include "pgprot.h"
#include "pgstr.h"

#include <stdio.h>
#include <string.h>

int pgopen_(const char *device, int device_len)
{
    int deftyp, l, lpromp, ier, ldefde, istat, ic1;
    float dummy, dummy2, xcsz, xsz, ysz;
    char defdev[128], prompt[128], defstr[20];
    char req[256];
    int j, lr;

    /* Initialize PGPLOT if necessary. */
    pginit_();

    /* Get the default device/type (environment variable PGPLOT_DEV). */
    grgenv_("DEV", defdev, &ldefde, 3, (int)sizeof(defdev));
    if (ldefde == 0) {
        pgstr_assign(defdev, (int)sizeof(defdev), "/NULL", 5);
        ldefde = 5;
    }

    /* Default type from environment variable PGPLOT_TYPE. */
    grgenv_("TYPE", defstr, &l, 4, (int)sizeof(defstr));
    if (l == 0) {
        deftyp = 0;
    } else {
        grtoup_(defstr, defstr, (int)sizeof(defstr), (int)sizeof(defstr));
        deftyp = grdtyp_(defstr, (int)sizeof(defstr));
    }

    if (pgstr_eq(device, device_len, " ", 1)) {
        /* Blank device string: use default device and type. */
        istat = gropen_(&deftyp, (const int[]){0}, defdev, &PGID, ldefde);
    } else if (device[0] == '?') {
        if (pgstr_eq(device, device_len, "?", 1)) {
            /* Single question mark: prompt for device/type. */
            l = snprintf(prompt, sizeof(prompt),
                         "Graphics device/type (? to see list, default "
                         "%.*s): ", ldefde, defdev);
            lpromp = l;
        } else {
            /* Use the supplied prompt (without leading '?'). */
            pgstr_assign(prompt, (int)sizeof(prompt), device + 1,
                         device_len - 1);
            lpromp = device_len - 1;
        }
        for (;;) {
            ier = grgcom_(req, prompt, &lr, (int)sizeof(req), lpromp);
            if (ier != 1) {
                grwarn_("Error reading device specification", 36);
                return -1;
            }
            if (lr < 1 || pgstr_eq(req, (int)sizeof(req), " ", 1)) {
                pgstr_assign(req, (int)sizeof(req), defdev, ldefde);
                lr = ldefde;
            } else if (req[0] == '?') {
                /* CALL PGLDEV -- list available device types. */
                {
                    float rbuf[6];
                    int nbuf, lchr;
                    char chr[64];
                    int ndev, i;
                    grexec_((const int[]){0}, (const int[]){0}, rbuf,
                            &nbuf, chr, &lchr, (int)sizeof(chr));
                    ndev = (int)(rbuf[0] + 0.5f);
                    printf(" Available types:");
                    for (i = 1; i <= ndev; i++) {
                        grexec_(&i, (const int[]){1}, rbuf, &nbuf, chr,
                                &lchr, (int)sizeof(chr));
                        if (lchr > 0) {
                            int k = 0;
                            while (k < lchr && chr[k] != ' ')
                                k++;
                            printf(" /%.*s", k, chr);
                        }
                    }
                    printf("\n");
                    fflush(stdout);
                }
                continue;
            }
            istat = gropen_(&deftyp, (const int[]){0}, req, &PGID, lr);
            if (istat != 1)
                continue;
            break;
        }
    } else {
        istat = gropen_(&deftyp, (const int[]){0}, device, &PGID,
                        device_len);
    }

    /* Failed to open plot file? */
    if (istat != 1)
        return -1;

    /* Success: determine device characteristics. */
    if (PGID < 1 || PGID > PGMAXD)
        grwarn_("Something terribly wrong in PGOPEN", 33);
    PGDEVS(PGID) = 1;
    PGADVS(PGID) = 0;
    PGPFIX(PGID) = 0;
    grsize_(&PGID, &xsz, &ysz, &dummy, &dummy2,
            &PGXPIN(PGID), &PGYPIN(PGID));
    grchsz_(&PGID, &xcsz, &dummy, &PGXSP(PGID), &PGYSP(PGID));
    PGROWS(PGID) = 1;
    PGNX(PGID) = 1;
    PGNY(PGID) = 1;
    PGXSZ(PGID) = xsz;
    PGYSZ(PGID) = ysz;
    PGNXC(PGID) = 1;
    PGNYC(PGID) = 1;

    /* CALL GRQTYP(DEFSTR, JUNK). */
    {
        int junk;
        grqtyp_(defstr, &junk, (int)sizeof(defstr));
    }

    /* Set the prompt state to ON. */
    {
        const int true_ = 1;
        pgask_(&true_);
    }

    /* If PGPLOT_BUFFER is defined (any value), start buffering. */
    PGBLEV(PGID) = 0;
    grgenv_("BUFFER", defstr, &l, 4, (int)sizeof(defstr));
    if (l > 0)
        pgbbuf_();

    /* Set background and foreground colors if requested. */
    {
        int ier2;
        grgenv_("BACKGROUND", defstr, &l, 10, (int)sizeof(defstr));
        if (l > 0)
            pgscrn_((const int[]){0}, defstr, &ier2, l);
        grgenv_("FOREGROUND", defstr, &l, 10, (int)sizeof(defstr));
        if (l > 0)
            pgscrn_((const int[]){1}, defstr, &ier2, l);
    }

    /* Set default attributes. */
    pgsci_((const int[]){1});
    pgsls_((const int[]){1});
    pgslw_((const int[]){1});
    pgsch_((const float[]){1.0f});
    pgscf_((const int[]){1});
    pgsfs_((const int[]){1});
    pgsah_((const int[]){1}, (const float[]){45.0f}, (const float[]){0.3f});
    pgstbg_((const int[]){-1});
    pgshs_((const float[]){45.0f}, (const float[]){1.0f}, (const float[]){0.0f});
    pgsclp_((const int[]){1});

    /* Default range of color indices for images; linear ITF. */
    grqcol_(&ic1, &PGMXCI(PGID));
    PGMNCI(PGID) = 16;
    if (PGMXCI(PGID) < 16)
        PGMXCI(PGID) = 0;
    PGITF(PGID) = 0;

    /* Set the default window (unit square). */
    PGXBLC(PGID) = 0.0f;
    PGXTRC(PGID) = 1.0f;
    PGYBLC(PGID) = 0.0f;
    PGYTRC(PGID) = 1.0f;

    /* Set the default viewport. */
    pgvstd_();

    (void)j;
    return PGID;
}
