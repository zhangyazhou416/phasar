/*
 * pgpack.c -- pack the unpacked (ASCII) Hershey font into the binary
 * form used by PGPLOT. C port of fonts/pgpack.f.
 *
 * Changes vs the original, deliberate:
 *  - input/output are command-line arguments (not stdin/'grfont.dat');
 *  - additionally emits a generated C source with the same data for
 *    embedding into libpgplot;
 *  - grfont.dat uses a self-describing little-endian format ("PGFT")
 *    instead of a Fortran unformatted record.
 *
 * Input format (FORMAT 7(2X,2I4)): every line carries up to 14
 * right-adjusted I4 numbers, each preceded by 2 blank columns. A
 * character record is: NC, LENGTH, XYGRID(1..5) (7 numbers = one
 * line), then LENGTH-5 more values (continuation lines, 14 numbers
 * each; a READ discards the rest of the line once its list is full).
 *
 * Hershey numbers 1000-1999 ("indexical") and 3000-3999 ("triplex"
 * and "gothic") are skipped, as in the original.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define MAXCHR 3000
#define MAXBUF 27000

static int32_t findex[MAXCHR];
static int16_t fbuffer[MAXBUF];

/* XYGRID persists across records, exactly as the Fortran array: a
 * record with an even LENGTH packs its final pair from stale values
 * (the original has the same behavior). */
static int xygrid[400];

/* Line token stream: up to 14 numbers per line via the [2X,I4] fields;
 * leftover tokens are discarded when a READ statement completes. */
static FILE *in;
static int cur_tok[14];
static int cur_ntok = 0;
static int cur_pos  = 0;
static int at_eof   = 0;

/* Fixed-width fields, FORMAT 7(2X,2I4): group k occupies columns
 * 6k..6k+9 -- two blanks, then TWO adjacent 4-column I4 fields at
 * offsets 6k+2 and 6k+6. A field is read only if its start lies
 * within the line; fields past the line end pull from the next line. */
static void parse_line(const char *line)
{
    int len = (int)strlen(line);

    /* strip newline */
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        len--;
    cur_ntok = 0;
    cur_pos = 0;
    for (int k = 0; k < 7 && cur_ntok < 14; k++) {
        for (int f = 0; f < 2; f++) {
            int start = 10 * k + 2 + 4 * f;
            char fld[5];
            char t[5];
            int n = 0, m = 0, i;
            if (start >= len)
                return; /* line exhausted; more list items pull
                           from the next line (Fortran records) */
            for (i = 0; i < 4 && start + i < len; i++)
                fld[n++] = line[start + i];
            fld[n] = '\0';
            for (i = 0; i < n; i++) {
                if (fld[i] != ' ')
                    t[m++] = fld[i];
            }
            t[m] = '\0';
            cur_tok[cur_ntok++] = m > 0 ? (int)strtol(t, NULL, 10) : 0;
        }
    }
}

static int getval(int *val)
{
    char line[256];
    while (cur_pos >= cur_ntok) {
        if (at_eof)
            return 0;
        if (fgets(line, sizeof(line), in) == NULL) {
            at_eof = 1;
            return 0;
        }
        parse_line(line);
    }
    *val = cur_tok[cur_pos++];
    return 1;
}

static int put_le32(FILE *f, int32_t v)
{
    unsigned char b[4];
    uint32_t u = (uint32_t)v;
    b[0] = (unsigned char)(u & 0xffu);
    b[1] = (unsigned char)((u >> 8) & 0xffu);
    b[2] = (unsigned char)((u >> 16) & 0xffu);
    b[3] = (unsigned char)((u >> 24) & 0xffu);
    return fwrite(b, 1, 4, f) == 4;
}

static int put_le16(FILE *f, int16_t v)
{
    unsigned char b[2];
    uint16_t u = (uint16_t)v;
    b[0] = (unsigned char)(u & 0xffu);
    b[1] = (unsigned char)((u >> 8) & 0xffu);
    return fwrite(b, 1, 2, f) == 2;
}

int main(int argc, char **argv)
{
    const char *inpath, *outdat, *outc;
    FILE *dat, *csrc;
    int i, nc, length, loc = 0, nchar = 0;
    int overflow = 0;

    if (argc != 4) {
        fprintf(stderr, "usage: pgpack <grfont.txt> <grfont.dat> "
                        "<grfont_data.c>\n");
        return 2;
    }
    inpath = argv[1];
    outdat = argv[2];
    outc   = argv[3];

    in = fopen(inpath, "r");
    if (in == NULL) {
        fprintf(stderr, "pgpack: cannot open %s\n", inpath);
        return 2;
    }

    for (i = 0; i < MAXCHR; i++)
        findex[i] = 0;

    for (;;) {
        if (!getval(&nc))
            break;
        if (!getval(&length))
            break;
        for (i = 1; i <= 5; i++) {
            if (!getval(&xygrid[i]))
                goto read_done;
        }
        for (i = 6; i <= length; i++) {
            if (!getval(&xygrid[i]))
                goto read_done;
        }
        /* Skip if Hershey number is outside required range. */
        if (nc < 1 || (nc > 999 && nc < 2000) || nc > 2999)
            continue;
        nchar++;
        loc++;
        if (loc > MAXBUF) {
            overflow = 1;
            break;
        }
        findex[nc - 1] = loc;
        fbuffer[loc - 1] = (int16_t)xygrid[1];
        for (i = 2; i <= length; i += 2) {
            loc++;
            if (loc > MAXBUF) {
                overflow = 1;
                break;
            }
            fbuffer[loc - 1] =
                (int16_t)(128 * (xygrid[i] + 64) + xygrid[i + 1] + 64);
        }
        if (overflow)
            break;
    }
read_done:
    fclose(in);

    if (overflow) {
        fprintf(stderr, " ++ERROR++ Buffer is too small: %7d\n", MAXBUF);
        return 1;
    }

    /* Binary font file (self-describing little-endian format). */
    dat = fopen(outdat, "wb");
    if (dat == NULL) {
        fprintf(stderr, "pgpack: cannot create %s\n", outdat);
        return 2;
    }
    fwrite("PGFT", 1, 4, dat);
    put_le32(dat, 1);          /* format version */
    put_le32(dat, 1);          /* NC1 */
    put_le32(dat, MAXCHR);     /* NC2 */
    put_le32(dat, loc);        /* buffer words used */
    for (i = 0; i < MAXCHR; i++)
        put_le32(dat, findex[i]);
    for (i = 0; i < MAXBUF; i++)
        put_le16(dat, fbuffer[i]);
    fclose(dat);

    /* Generated C source with the same data for embedding. */
    csrc = fopen(outc, "w");
    if (csrc == NULL) {
        fprintf(stderr, "pgpack: cannot create %s\n", outc);
        return 2;
    }
    fprintf(csrc, "/* Auto-generated by pgpack from grfont.txt -- "
                  "do not edit. */\n");
    fprintf(csrc, "#include <stdint.h>\n\n");
    fprintf(csrc, "const int pg_font_nc1 = 1;\n");
    fprintf(csrc, "const int pg_font_nc2 = %d;\n\n", MAXCHR);
    fprintf(csrc, "const int pg_font_buffer_used = %d;\n\n", loc);
    fprintf(csrc, "const int32_t pg_font_index_data[%d] = {\n", MAXCHR);
    for (i = 0; i < MAXCHR; i++) {
        fprintf(csrc, "%d,", findex[i]);
        if (i % 10 == 9)
            fprintf(csrc, "\n");
    }
    fprintf(csrc, "};\n\n");
    fprintf(csrc, "const int16_t pg_font_buffer_data[%d] = {\n", MAXBUF);
    for (i = 0; i < MAXBUF; i++) {
        fprintf(csrc, "%d,", fbuffer[i]);
        if (i % 16 == 15)
            fprintf(csrc, "\n");
    }
    fprintf(csrc, "};\n");
    fclose(csrc);

    /* Summary (matches pgpack.f). */
    printf(" Characters defined: %5d\n", nchar);
    printf(" Array cells used:   %5d\n", loc);
    return 0;
}
