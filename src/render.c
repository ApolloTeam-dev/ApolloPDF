/*
 * ApolloPDF - the MuPDF side: documents, display-list cache, rasteriser.
 * Copyright (C) 2026 ApolloTeam. Licensed under the GNU AGPL v3 or later.
 *
 * Speed: every page is parsed once into a display list. Zoom, fit and
 * scroll then only run the list through the draw device for the part of
 * the page that is shown. Single task: MuPDF threads stay off.
 */
#include <stdlib.h>
#include <string.h>
#include <mupdf/fitz.h>
#include "render.h"

#define MAX_CACHE 64

struct cached_list
{
	int page;               /* -1 = free slot */
	unsigned long used;     /* LRU stamp */
	fz_display_list *list;
	fz_rect bounds;
};

struct apdf_doc
{
	fz_document *doc;
	int pages;
	struct cached_list cache[MAX_CACHE];
	unsigned long clock;
};

static fz_context *ctx;
static int cache_pages = 24;
static char errbuf[256];

int apdf_init(unsigned int store_mb, int pages)
{
	if (store_mb < 4)
		store_mb = 4;
	if (pages < 2)
		pages = 2;
	if (pages > MAX_CACHE)
		pages = MAX_CACHE;
	cache_pages = pages;
	ctx = fz_new_context(NULL, NULL, (size_t)store_mb << 20);
	if (!ctx)
		return 0;
	fz_try(ctx)
		fz_register_document_handlers(ctx);
	fz_catch(ctx)
	{
		fz_drop_context(ctx);
		ctx = NULL;
		return 0;
	}
	/* Warnings of damaged files would go to stderr: keep them quiet. */
	fz_set_warning_callback(ctx, NULL, NULL);
	return 1;
}

void apdf_exit(void)
{
	fz_drop_context(ctx);
	ctx = NULL;
}

apdf_doc *apdf_open(const char *path, const char **err)
{
	apdf_doc *d;
	int i;

	*err = "";
	d = calloc(1, sizeof(*d));
	if (!d)
	{
		*err = "Out of memory";
		return NULL;
	}
	for (i = 0; i < MAX_CACHE; i++)
		d->cache[i].page = -1;

	fz_try(ctx)
	{
		d->doc = fz_open_document(ctx, path);
		if (fz_needs_password(ctx, d->doc) && !fz_authenticate_password(ctx, d->doc, ""))
			fz_throw(ctx, FZ_ERROR_GENERIC, "Password protected");
		d->pages = fz_count_pages(ctx, d->doc);
		if (d->pages < 1)
			fz_throw(ctx, FZ_ERROR_GENERIC, "No pages");
	}
	fz_catch(ctx)
	{
		fz_strlcpy(errbuf, fz_caught_message(ctx), sizeof errbuf);
		*err = errbuf;
		fz_drop_document(ctx, d->doc);
		free(d);
		return NULL;
	}
	return d;
}

void apdf_close(apdf_doc *d)
{
	int i;
	if (!d)
		return;
	for (i = 0; i < MAX_CACHE; i++)
		fz_drop_display_list(ctx, d->cache[i].list);
	fz_drop_document(ctx, d->doc);
	free(d);
}

int apdf_page_count(apdf_doc *d)
{
	return d->pages;
}

void apdf_title(apdf_doc *d, char *buf, int size)
{
	buf[0] = 0;
	fz_try(ctx)
	{
		if (fz_lookup_metadata(ctx, d->doc, FZ_META_INFO_TITLE, buf, size) < 0)
			buf[0] = 0;
	}
	fz_catch(ctx)
		buf[0] = 0;
}

/* The cached display list of page, built when missing; NULL on failure. */
static struct cached_list *get_list(apdf_doc *d, int page)
{
	struct cached_list *c, *victim = NULL;
	fz_page *pg = NULL;
	int i, n = 0;

	for (i = 0; i < MAX_CACHE; i++)
	{
		c = &d->cache[i];
		if (c->page == page)
		{
			c->used = ++d->clock;
			return c;
		}
		if (c->page >= 0)
			n++;
	}
	/* A free slot while under the cap, else the least recently used. */
	for (i = 0; i < MAX_CACHE; i++)
	{
		c = &d->cache[i];
		if (n < cache_pages)
		{
			if (c->page < 0)
			{
				victim = c;
				break;
			}
		}
		else if (c->page >= 0 && (!victim || c->used < victim->used))
			victim = c;
	}
	if (!victim)
		return NULL;
	if (victim->list)
	{
		fz_drop_display_list(ctx, victim->list);
		victim->list = NULL;
		victim->page = -1;
	}

	fz_var(pg);
	fz_try(ctx)
	{
		pg = fz_load_page(ctx, d->doc, page);
		victim->bounds = fz_bound_page(ctx, pg);
		victim->list = fz_new_display_list_from_page(ctx, pg);
		victim->page = page;
		victim->used = ++d->clock;
	}
	fz_always(ctx)
		fz_drop_page(ctx, pg);
	fz_catch(ctx)
	{
		victim->list = NULL;
		victim->page = -1;
		return NULL;
	}
	return victim;
}

int apdf_page_size(apdf_doc *d, int page, float *w, float *h)
{
	struct cached_list *c;
	if (page < 0 || page >= d->pages)
		return 0;
	c = get_list(d, page);
	if (!c)
		return 0;
	*w = c->bounds.x1 - c->bounds.x0;
	*h = c->bounds.y1 - c->bounds.y0;
	return 1;
}

void apdf_prefetch(apdf_doc *d, int page)
{
	if (page >= 0 && page < d->pages)
		get_list(d, page);
}

int apdf_render(apdf_doc *d, int page, float zoom,
                int x, int y, int w, int h, unsigned char *rgb, int mod)
{
	struct cached_list *c;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	fz_matrix ctm;
	fz_irect box;
	int ok = 1, row;

	if (w <= 0 || h <= 0)
		return 1;
	c = get_list(d, page);
	if (!c)
		return 0;

	/* Device space: the page's top left corner at (0,0), zoom pixels per point. */
	ctm = fz_pre_translate(fz_scale(zoom, zoom), -c->bounds.x0, -c->bounds.y0);
	box.x0 = x;
	box.y0 = y;
	box.x1 = x + w;
	box.y1 = y + h;

	fz_var(pix);
	fz_var(dev);
	fz_try(ctx)
	{
		if (mod == w * 3)
			pix = fz_new_pixmap_with_bbox_and_data(ctx, fz_device_rgb(ctx), box, NULL, 0, rgb);
		else
			pix = fz_new_pixmap_with_bbox(ctx, fz_device_rgb(ctx), box, NULL, 0);
		fz_clear_pixmap_with_value(ctx, pix, 255);
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_display_list(ctx, c->list, dev, ctm, fz_rect_from_irect(box), NULL);
		fz_close_device(ctx, dev);
		if (mod != w * 3)
		{
			/* One stream per loop: copy row by row. */
			const unsigned char *s = pix->samples;
			for (row = 0; row < h; row++)
			{
				memcpy(rgb, s, (size_t)w * 3);
				rgb += mod;
				s += pix->stride;
			}
		}
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
	}
	fz_catch(ctx)
		ok = 0;
	return ok;
}
