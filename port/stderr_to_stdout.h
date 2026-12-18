/* ApolloPDF: force-included into MuPDF's mudraw.c only (port/amiga.mk).
 * Its timings and warnings go to stdout, which a script can redirect. */
#include <stdio.h>
#undef stderr
#define stderr stdout
