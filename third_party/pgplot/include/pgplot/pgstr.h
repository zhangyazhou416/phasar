/*
 * pgstr.h -- Fortran CHARACTER semantics helpers (internal).
 *
 * These helpers reproduce Fortran 77 fixed-length character semantics
 * used pervasively by the original PGPLOT source: assignment pads with
 * blanks, comparisons pad the shorter operand, and trailing blanks are
 * insignificant (cf. grtrim.f).
 */
#ifndef PGPLOT_PGSTR_H
#define PGPLOT_PGSTR_H

#ifdef __cplusplus
extern "C" {
#endif

/* dst = src (Fortran assignment): copy min(len) chars; if dst is
 * longer, pad the remainder with blanks. */
void pgstr_assign(char *dst, int dst_len, const char *src, int src_len);

/* Fortran a == b: compare over max(a_len, b_len), treating characters
 * beyond an operand's length as blanks. Returns 1 if equal. */
int pgstr_eq(const char *a, int a_len, const char *b, int b_len);

/* GRTRIM (grtrim.f): length excluding trailing blanks, 0..len. */
int grtrim_(const char *s, int s_len);

/* GRTOP (grtoup.f): uppercase copy with blank padding. */
void grtoup_(char *dst, const char *src, int dst_len, int src_len);

/* GRITOC (gritoc.f): integer to decimal string; returns length written. */
int gritoc_(const int *ival, char *str, int str_len);

/* GRCTOI (grctoi.f): read an integer from a 1-based-indexed Fortran
 * string; *ipos is the in/out scan position. */
int grctoi_(const char *s, int *ipos, int s_len);

#ifdef __cplusplus
}
#endif

#endif /* PGPLOT_PGSTR_H */
