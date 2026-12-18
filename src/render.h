/*
 * ApolloPDF - the MuPDF side: documents, display-list cache, rasteriser.
 * Copyright (C) 2026 ApolloTeam. Licensed under the GNU AGPL v3 or later.
 *
 * Kept apart from the AmigaOS/MUI code so that no Amiga header meets a
 * MuPDF header in the same file.
 */
#ifndef APOLLOPDF_RENDER_H
#define APOLLOPDF_RENDER_H

typedef struct apdf_doc apdf_doc;

/* One MuPDF context for the program. store_mb caps MuPDF's resource store
 * (decoded images, fonts, glyph cache); cache_pages caps the display lists. */
int  apdf_init(unsigned int store_mb, int cache_pages);
void apdf_exit(void);

/* Open a document (PDF, XPS, EPUB, CBZ, ...). NULL on failure; *err then
 * points at MuPDF's message (valid until the next call). */
apdf_doc *apdf_open(const char *path, const char **err);
void apdf_close(apdf_doc *d);

int  apdf_page_count(apdf_doc *d);
/* Title from the metadata into buf, or "" when there is none. */
void apdf_title(apdf_doc *d, char *buf, int size);

/* Page size in points (1/72 inch), 0-based page number. 0 on failure. */
int  apdf_page_size(apdf_doc *d, int page, float *w, float *h);

/* Rasterise the part (x, y, w, h) of page at zoom (1.0 = 72 dpi, so one
 * point is one pixel) into rgb: 3 bytes per pixel, mod bytes per row,
 * white background. Builds and caches the page's display list first.
 * 0 on failure. */
int  apdf_render(apdf_doc *d, int page, float zoom,
                 int x, int y, int w, int h, unsigned char *rgb, int mod);

/* Build the display list of page into the cache, so a later render of it
 * does not parse the file. Cheap when it is already cached. */
void apdf_prefetch(apdf_doc *d, int page);

#endif
