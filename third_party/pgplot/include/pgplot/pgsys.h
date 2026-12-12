/*
 * pgsys.h -- system interface layer (internal).
 * Ports of sys/grgenv.f, src/grwarn.f, sys/grgmsg.f, src/grgfil.f.in.
 */
#ifndef PGPLOT_PGSYS_H
#define PGPLOT_PGSYS_H

#ifdef __cplusplus
extern "C" {
#endif

/* GRGENV (grgenv.f): value of PGPLOT_<NAME> environment parameter.
 * VALUE (capacity value_len) receives the value blank-padded; *l
 * receives its length excluding trailing blanks (0 if unset/blank). */
void grgenv_(const char *name, char *value, int *l,
             int name_len, int value_len);

/* GRWARN (grwarn.f): "%PGPLOT, <text>" on standard output. */
void grwarn_(const char *text, int text_len);

/* GRGMSG (grgmsg.f): report a system message number via GRWARN. */
void grgmsg_(const int *status);

/* GRGFIL (grgfil.f.in): locate run-time data file.
 * type: "FONT" (grfont.dat) or "RGB" (rgb.txt).
 * Lookup order: $PGPLOT_<type> -> $PGPLOT_DIR/<name> ->
 * $PGPLOT_DIR//<name> -> PGPLOT_DEFAULT_DATA_DIR/<name>.
 * On total failure NAME receives the bare default file name. */
void grgfil_(const char *type, char *name, int type_len, int name_len);

#ifdef __cplusplus
}
#endif

#endif /* PGPLOT_PGSYS_H */
