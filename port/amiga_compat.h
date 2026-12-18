/* ApolloPDF: libnix compatibility declarations, force-included into every
 * MuPDF source file (-include). Copyright (C) 2026 ApolloTeam, AGPLv3. */
#ifndef APOLLOPDF_AMIGA_COMPAT_H
#define APOLLOPDF_AMIGA_COMPAT_H
#include <time.h>
#include <stdio.h>
#include <stddef.h>
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
time_t timegm(struct tm *tm);
/* Not in libnix; implemented in amiga_compat.c. */
int fseeko(FILE *f, off_t off, int whence);
off_t ftello(FILE *f);
size_t strnlen(const char *s, size_t n);
char *realpath(const char *path, char *resolved);
#ifdef __cplusplus
}
#endif
#endif
