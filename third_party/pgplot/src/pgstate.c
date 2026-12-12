/* pgstate.c -- definitions of the global PGPLOT state
 * (COMMON /GRCM00/, /GRCM01/, /PGPLT1/, /PGPLT2/). */
#include "pgstate.h"

/* Explicit zero initializers: a bare tentative definition is dropped
 * (emitted as an undefined reference) by recent MSVC C compilers. */
pg_gr_state pg_gr = { 0 };
pg_pg_state pg_pg = { 0 };
