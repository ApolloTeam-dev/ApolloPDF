/* ApolloPDF: functions MuPDF needs that libnix lacks.
 * Copyright (C) 2026 ApolloTeam. Licensed under the GNU AGPL v3 or later. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <sys/types.h>
#include <proto/exec.h>
#include <proto/dos.h>

int fseeko(FILE *f, off_t off, int whence)
{
	return fseek(f, (long)off, whence);
}

off_t ftello(FILE *f)
{
	return (off_t)ftell(f);
}

size_t strnlen(const char *s, size_t n)
{
	const char *p = memchr(s, 0, n);
	return p ? (size_t)(p - s) : n;
}

/* Days from 1970-01-01 to y-m-d (proleptic Gregorian), no time zone. */
static long days_from_civil(long y, long m, long d)
{
	long era, yoe, doy, doe;
	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

time_t timegm(struct tm *tm)
{
	long days = days_from_civil(tm->tm_year + 1900L, tm->tm_mon + 1L, tm->tm_mday);
	return (time_t)(days * 86400L + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec);
}

/* Full AmigaOS path of an existing object, via its lock. */
char *realpath(const char *path, char *resolved)
{
	BPTR lock;
	char *out = resolved ? resolved : malloc(1024);
	if (!out)
		return NULL;
	lock = Lock((CONST_STRPTR)path, ACCESS_READ);
	if (!lock)
	{
		if (!resolved)
			free(out);
		return NULL;
	}
	if (!NameFromLock(lock, (STRPTR)out, 1024))
	{
		UnLock(lock);
		if (!resolved)
			free(out);
		return NULL;
	}
	UnLock(lock);
	return out;
}
