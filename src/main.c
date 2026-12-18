/*
 * ApolloPDF - a fast PDF, XPS, EPUB and CBZ viewer for ApolloOS R10.
 * Copyright (C) 2026 ApolloTeam.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at
 * your option) any later version. See COPYING.
 *
 * Source: https://github.com/ApolloTeam-dev/ApolloPDF
 *
 * Layout: ApolloOS R10 MUI style guide (artwork/styleguide/MUI in
 * ApolloOS-R10-Dev): the look comes from the user's MUI prefs; groups use
 * spacing 4. Deliberate deviations, because this is a document viewer:
 * no header text (the page needs the room), a toolbar row at the top
 * instead of a button row at the bottom, and no underlined button keys
 * (single keys drive the viewer; the menu carries the Amiga shortcuts).
 *
 * Usage:  ApolloPDF [FILE] [PAGE=n] [CACHE=mb] [TIMING]
 * Tool tooltypes: CACHE=<MB> (MuPDF resource store, default 32).
 */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <devices/timer.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <libraries/keymap.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <cybergraphx/cybergraphics.h>
#include <libraries/mui.h>

#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/asl.h>
#include <proto/icon.h>
#include <proto/keymap.h>
#include <proto/timer.h>
#include <proto/cybergraphics.h>
#include <proto/muimaster.h>
#include <proto/utility.h>

#include "render.h"

#ifndef IPTR
#define IPTR ULONG
#endif
#ifndef MAKE_ID
#define MAKE_ID(a,b,c,d) ((ULONG)(a)<<24 | (ULONG)(b)<<16 | (ULONG)(c)<<8 | (ULONG)(d))
#endif

#define APDF_VERSION "0.1"
static const char version[] = "$VER: ApolloPDF " APDF_VERSION " (18.12.2026) ApolloOS R10";

#define STACK_SIZE   (512 * 1024)
#define FULL_MAX     (24UL << 20)      /* largest whole-page bitmap kept, in bytes */
#define BAND_ROWS    96                /* rows rendered per idle step */
#define SCROLL_STEP  48

/* Opened by hand, so a missing one gets a clear message; initialised so
 * libnix does not open them (AKB libnix-common-library-base-auto-open). */
struct Device *TimerBase = NULL;
struct Library *MUIMasterBase = NULL;
struct Library *CyberGfxBase = NULL;

enum
{
	ID_OPEN = 1, ID_GOTO, ID_FIRST, ID_PREV, ID_NEXT, ID_LAST,
	ID_ZOOMIN, ID_ZOOMOUT, ID_100, ID_FITPAGE, ID_FITWIDTH,
	ID_FULL, ID_ABOUT, ID_GOTOKEY, ID_QUIT
};

enum { MODE_FITPAGE, MODE_FITWIDTH, MODE_ZOOM };

#define PVA_SCROLLX (TAG_USER | 0x0ADF0001)
#define PVA_SCROLLY (TAG_USER | 0x0ADF0002)

static const int zoom_steps[] = { 25, 50, 75, 100, 125, 150, 200, 300, 400 };
#define NSTEPS ((int)(sizeof zoom_steps / sizeof zoom_steps[0]))

/* --- program state (one window) --------------------------------------- */

static struct
{
	/* objects */
	Object *app, *win, *pv, *vbar, *hbar, *toolbar, *statusgrp;
	Object *str_page, *txt_pages, *txt_zoom, *txt_status;

	/* document */
	apdf_doc *doc;
	char path[512];
	char title[256];
	int page, npages;
	float pw, ph;               /* page size in points */

	/* view */
	int mode;
	float zoom;
	int vw, vh;                 /* view size in pixels */
	int PW, PH;                 /* page size in pixels at zoom */
	int sx, sy;                 /* scroll offset */
	BOOL fullscreen;
	BOOL props_dirty, ui_dirty;

	/* whole page bitmap at the current zoom, filled in bands while idle */
	UBYTE *cache;
	ULONG cache_alloc;
	int cache_page, cache_W, cache_H, cache_rows;
	float cache_zoom;

	/* bitmap of the visible part, when the whole page is not cached */
	UBYTE *viewbuf;
	ULONG viewbuf_alloc;

	/* measurements */
	ULONG last_ms;
	BOOL timing;

	/* start-up */
	int start_page;
	ULONG cache_mb;
	char pending[512];          /* file to open, from a drop */
	char lastdir[256];
} G;

static int g_argc;
static char **g_argv;

/* --- small helpers ----------------------------------------------------- */

static ULONG xget(Object *obj, ULONG attr)
{
	IPTR v = 0;
	GetAttr(attr, obj, &v);
	return v;
}

static ULONG eclock_freq;

static void now(struct EClockVal *ev)
{
	if (TimerBase)
		eclock_freq = ReadEClock(ev);
	else
		ev->ev_hi = ev->ev_lo = 0;
}

static ULONG ms_since(struct EClockVal *t0)
{
	struct EClockVal t1;
	unsigned long long a, b;
	if (!TimerBase || !eclock_freq)
		return 0;
	ReadEClock(&t1);
	a = ((unsigned long long)t0->ev_hi << 32) | t0->ev_lo;
	b = ((unsigned long long)t1.ev_hi << 32) | t1.ev_lo;
	return (ULONG)((b - a) * 1000ULL / eclock_freq);
}

static void *buf_need(UBYTE **buf, ULONG *alloc, ULONG size)
{
	if (*alloc < size)
	{
		if (*buf)
			FreeVec(*buf);
		*alloc = 0;
		*buf = AllocVec(size, MEMF_ANY);
		if (*buf)
			*alloc = size;
	}
	return *buf;
}

/* --- layout ----------------------------------------------------------- */

static void layout(void)
{
	int maxx, maxy;
	if (!G.doc || G.vw <= 0 || G.vh <= 0)
		return;
	if (G.mode == MODE_FITPAGE)
	{
		float zx = G.vw / G.pw, zy = G.vh / G.ph;
		G.zoom = zx < zy ? zx : zy;
	}
	else if (G.mode == MODE_FITWIDTH)
		G.zoom = G.vw / G.pw;
	if (G.zoom < 0.05f)
		G.zoom = 0.05f;
	if (G.zoom > 8.0f)
		G.zoom = 8.0f;
	G.PW = (int)(G.pw * G.zoom + 0.5f);
	G.PH = (int)(G.ph * G.zoom + 0.5f);
	if (G.PW < 1)
		G.PW = 1;
	if (G.PH < 1)
		G.PH = 1;
	maxx = G.PW > G.vw ? G.PW - G.vw : 0;
	maxy = G.PH > G.vh ? G.PH - G.vh : 0;
	if (G.sx > maxx)
		G.sx = maxx;
	if (G.sy > maxy)
		G.sy = maxy;
	if (G.sx < 0)
		G.sx = 0;
	if (G.sy < 0)
		G.sy = 0;
	G.props_dirty = TRUE;
	G.ui_dirty = TRUE;
}

static BOOL cache_valid(void)
{
	return G.cache && G.cache_page == G.page && G.cache_zoom == G.zoom &&
	       G.cache_W == G.PW && G.cache_H == G.PH;
}

static BOOL cacheable(void)
{
	return (ULONG)G.PW * (ULONG)G.PH * 3UL <= FULL_MAX;
}

/* Make the whole-page cache belong to the current page and zoom. */
static BOOL cache_claim(void)
{
	if (cache_valid())
		return TRUE;
	if (!cacheable())
		return FALSE;
	if (!buf_need(&G.cache, &G.cache_alloc, (ULONG)G.PW * G.PH * 3))
		return FALSE;
	G.cache_page = G.page;
	G.cache_zoom = G.zoom;
	G.cache_W = G.PW;
	G.cache_H = G.PH;
	G.cache_rows = 0;
	return TRUE;
}

/* --- the page view: a MUI Area subclass ------------------------------- */

struct PVData
{
	struct MUI_EventHandlerNode ehn;
	BOOL dragging;
	WORD lastx, lasty;
};

static struct MUI_CustomClass *pv_class;

static void pv_draw(Object *obj)
{
	struct RastPort *rp = _rp(obj);
	int L = _mleft(obj), T = _mtop(obj), W = _mwidth(obj), H = _mheight(obj);
	int dx, dy, vw, vh, x0, y0;
	struct EClockVal t0;

	if (W != G.vw || H != G.vh)
	{
		G.vw = W;
		G.vh = H;
		layout();
	}
	if (!G.doc)
	{
		DoMethod(obj, MUIM_DrawBackground, L, T, W, H, L, T, 0);
		return;
	}

	/* Where the page lands: centred when smaller than the view. */
	vw = G.PW < W ? G.PW : W;
	vh = G.PH < H ? G.PH : H;
	dx = G.PW < W ? (W - G.PW) / 2 : 0;
	dy = G.PH < H ? (H - G.PH) / 2 : 0;
	x0 = G.sx;
	y0 = G.sy;

	if (cache_valid() && G.cache_rows >= y0 + vh)
	{
		WritePixelArray(G.cache, x0, y0, G.PW * 3, rp, L + dx, T + dy, vw, vh, RECTFMT_RGB);
	}
	else if (vw == G.PW && vh == G.PH && cache_claim())
	{
		/* The whole page is visible: render it straight into the cache. */
		now(&t0);
		apdf_render(G.doc, G.page, G.zoom, 0, 0, G.PW, G.PH, G.cache, G.PW * 3);
		G.cache_rows = G.PH;
		G.last_ms = ms_since(&t0);
		WritePixelArray(G.cache, 0, 0, G.PW * 3, rp, L + dx, T + dy, vw, vh, RECTFMT_RGB);
		G.ui_dirty = TRUE;
		if (G.timing)
			Printf((STRPTR)"render page %ld zoom %ld%% %ldx%ld: %ld ms\n", (LONG)G.page + 1,
			       (LONG)(G.zoom * 100.0f + 0.5f), (LONG)vw, (LONG)vh, (LONG)G.last_ms);
	}
	else if (buf_need(&G.viewbuf, &G.viewbuf_alloc, (ULONG)vw * vh * 3))
	{
		/* Only the visible part now; the idle loop fills the whole page. */
		now(&t0);
		apdf_render(G.doc, G.page, G.zoom, x0, y0, vw, vh, G.viewbuf, vw * 3);
		G.last_ms = ms_since(&t0);
		WritePixelArray(G.viewbuf, 0, 0, vw * 3, rp, L + dx, T + dy, vw, vh, RECTFMT_RGB);
		G.ui_dirty = TRUE;
		if (G.timing)
			Printf((STRPTR)"render page %ld zoom %ld%% %ldx%ld: %ld ms\n", (LONG)G.page + 1,
			       (LONG)(G.zoom * 100.0f + 0.5f), (LONG)vw, (LONG)vh, (LONG)G.last_ms);
	}

	/* The rest of the view gets the background. */
	if (dy > 0)
	{
		DoMethod(obj, MUIM_DrawBackground, L, T, W, dy, L, T, 0);
		DoMethod(obj, MUIM_DrawBackground, L, T + dy + vh, W, H - dy - vh, L, T + dy + vh, 0);
	}
	if (dx > 0)
	{
		DoMethod(obj, MUIM_DrawBackground, L, T + dy, dx, vh, L, T + dy, 0);
		DoMethod(obj, MUIM_DrawBackground, L + dx + vw, T + dy, W - dx - vw, vh, L + dx + vw, T + dy, 0);
	}
}

static void redraw(void)
{
	if (G.pv)
		MUI_Redraw(G.pv, MADF_DRAWUPDATE);
}

static void scroll_to(int x, int y)
{
	int maxx = G.PW > G.vw ? G.PW - G.vw : 0;
	int maxy = G.PH > G.vh ? G.PH - G.vh : 0;
	if (x > maxx) x = maxx;
	if (y > maxy) y = maxy;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x == G.sx && y == G.sy)
		return;
	G.sx = x;
	G.sy = y;
	G.props_dirty = TRUE;
	redraw();
}

static void go_page(int page, BOOL at_bottom)
{
	float w, h;
	if (!G.doc)
		return;
	if (page < 0)
		page = 0;
	if (page >= G.npages)
		page = G.npages - 1;
	if (page == G.page)
		return;
	if (!apdf_page_size(G.doc, page, &w, &h))
		return;
	G.page = page;
	G.pw = w;
	G.ph = h;
	layout();
	G.sy = at_bottom ? (G.PH > G.vh ? G.PH - G.vh : 0) : 0;
	G.props_dirty = TRUE;
	G.ui_dirty = TRUE;
	redraw();
}

static void set_zoom_mode(int mode, float zoom)
{
	float cx, cy;
	int oldW = G.PW, oldH = G.PH;
	if (!G.doc)
		return;
	/* Keep the point in the middle of the view where it is. */
	cx = oldW ? (G.sx + (G.vw < oldW ? G.vw : oldW) / 2.0f) / oldW : 0.5f;
	cy = oldH ? (G.sy + (G.vh < oldH ? G.vh : oldH) / 2.0f) / oldH : 0.5f;
	G.mode = mode;
	if (mode == MODE_ZOOM)
		G.zoom = zoom;
	layout();
	G.sx = (int)(cx * G.PW - G.vw / 2.0f);
	G.sy = (int)(cy * G.PH - G.vh / 2.0f);
	layout();
	redraw();
}

static void zoom_step(int dir)
{
	int i, cur = (int)(G.zoom * 100.0f + 0.5f);
	if (dir > 0)
	{
		for (i = 0; i < NSTEPS; i++)
			if (zoom_steps[i] > cur)
			{
				set_zoom_mode(MODE_ZOOM, zoom_steps[i] / 100.0f);
				return;
			}
	}
	else
	{
		for (i = NSTEPS - 1; i >= 0; i--)
			if (zoom_steps[i] < cur)
			{
				set_zoom_mode(MODE_ZOOM, zoom_steps[i] / 100.0f);
				return;
			}
	}
}

/* Scroll by dy; past the top or bottom edge turn the page. */
static void scroll_or_turn(int dy)
{
	int maxy = G.PH > G.vh ? G.PH - G.vh : 0;
	if (dy > 0 && G.sy >= maxy)
		go_page(G.page + 1, FALSE);
	else if (dy < 0 && G.sy <= 0)
		go_page(G.page - 1, TRUE);
	else
		scroll_to(G.sx, G.sy + dy);
}

static void toggle_fullscreen(void)
{
	G.fullscreen = !G.fullscreen;
	set(G.toolbar, MUIA_ShowMe, !G.fullscreen);
	set(G.statusgrp, MUIA_ShowMe, !G.fullscreen);
	if (G.fullscreen)
		set_zoom_mode(MODE_FITPAGE, 0);
}

static ULONG pv_handle_event(struct IClass *cl, Object *obj, struct MUIP_HandleEvent *msg)
{
	struct PVData *data = INST_DATA(cl, obj);
	struct IntuiMessage *im = msg->imsg;
	(void)cl;

	if (!im)
		return 0;

	if (im->Class == IDCMP_MOUSEBUTTONS)
	{
		BOOL inside = im->MouseX >= _mleft(obj) && im->MouseX <= _mright(obj) &&
		              im->MouseY >= _mtop(obj) && im->MouseY <= _mbottom(obj);
		if (im->Code == SELECTDOWN && inside)
		{
			data->dragging = TRUE;
			data->lastx = im->MouseX;
			data->lasty = im->MouseY;
			DoMethod(_win(obj), MUIM_Window_RemEventHandler, &data->ehn);
			data->ehn.ehn_Events |= IDCMP_MOUSEMOVE;
			DoMethod(_win(obj), MUIM_Window_AddEventHandler, &data->ehn);
			return MUI_EventHandlerRC_Eat;
		}
		if (im->Code == SELECTUP && data->dragging)
		{
			data->dragging = FALSE;
			DoMethod(_win(obj), MUIM_Window_RemEventHandler, &data->ehn);
			data->ehn.ehn_Events &= ~IDCMP_MOUSEMOVE;
			DoMethod(_win(obj), MUIM_Window_AddEventHandler, &data->ehn);
			return MUI_EventHandlerRC_Eat;
		}
		return 0;
	}

	if (im->Class == IDCMP_MOUSEMOVE && data->dragging)
	{
		scroll_to(G.sx - (im->MouseX - data->lastx), G.sy - (im->MouseY - data->lasty));
		data->lastx = im->MouseX;
		data->lasty = im->MouseY;
		return MUI_EventHandlerRC_Eat;
	}

	if (im->Class == IDCMP_RAWKEY)
	{
		UWORD code = im->Code;
		UWORD qual = im->Qualifier;
		BOOL shift = (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
		BOOL ctrl = (qual & IEQUALIFIER_CONTROL) != 0;
		UBYTE ch = 0;

		if (code & IECODE_UP_PREFIX)
			return 0;
		/* Keys belong to the page box while it is active. */
		if ((Object *)xget(_win(obj), MUIA_Window_ActiveObject) == G.str_page)
			return 0;
		if (qual & (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND))
			return 0;   /* menu shortcuts */
		if (!G.doc && code != 0x45)
			return 0;

		switch (code)
		{
		case RAWKEY_WHEEL_UP:
			if (ctrl) zoom_step(1); else scroll_or_turn(-SCROLL_STEP);
			return MUI_EventHandlerRC_Eat;
		case RAWKEY_WHEEL_DOWN:
			if (ctrl) zoom_step(-1); else scroll_or_turn(SCROLL_STEP);
			return MUI_EventHandlerRC_Eat;
		case 0x4C: /* cursor up */
			if (shift) scroll_to(G.sx, G.sy - G.vh); else scroll_or_turn(-SCROLL_STEP);
			return MUI_EventHandlerRC_Eat;
		case 0x4D: /* cursor down */
			if (shift) scroll_to(G.sx, G.sy + G.vh); else scroll_or_turn(SCROLL_STEP);
			return MUI_EventHandlerRC_Eat;
		case 0x4F: /* cursor left */
			if (G.PW > G.vw && G.sx > 0 && shift) scroll_to(G.sx - SCROLL_STEP, G.sy);
			else go_page(G.page - 1, FALSE);
			return MUI_EventHandlerRC_Eat;
		case 0x4E: /* cursor right */
			if (G.PW > G.vw && shift) scroll_to(G.sx + SCROLL_STEP, G.sy);
			else go_page(G.page + 1, FALSE);
			return MUI_EventHandlerRC_Eat;
		case 0x48: /* page up */
		case 0x41: /* backspace */
			go_page(G.page - 1, FALSE);
			return MUI_EventHandlerRC_Eat;
		case 0x49: /* page down */
		case 0x40: /* space */
			go_page(G.page + 1, FALSE);
			return MUI_EventHandlerRC_Eat;
		case 0x70: /* home */
			go_page(0, FALSE);
			return MUI_EventHandlerRC_Eat;
		case 0x71: /* end */
			go_page(G.npages - 1, FALSE);
			return MUI_EventHandlerRC_Eat;
		case 0x45: /* esc */
			DoMethod(G.app, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
			return MUI_EventHandlerRC_Eat;
		}

		/* The printable keys, through the user's keymap. */
		{
			struct InputEvent ie;
			memset(&ie, 0, sizeof ie);
			ie.ie_Class = IECLASS_RAWKEY;
			ie.ie_Code = code;
			ie.ie_Qualifier = qual;
			ie.ie_EventAddress = im->IAddress ? *(APTR *)im->IAddress : NULL;
			if (MapRawKey(&ie, (STRPTR)&ch, 1, NULL) != 1)
				return 0;
		}
		switch (ch)
		{
		case '+': case '=':
			zoom_step(1);
			return MUI_EventHandlerRC_Eat;
		case '-':
			zoom_step(-1);
			return MUI_EventHandlerRC_Eat;
		case '1':
			set_zoom_mode(MODE_ZOOM, 1.0f);
			return MUI_EventHandlerRC_Eat;
		case 'p': case 'P':
			set_zoom_mode(MODE_FITPAGE, 0);
			return MUI_EventHandlerRC_Eat;
		case 'w': case 'W':
			set_zoom_mode(MODE_FITWIDTH, 0);
			return MUI_EventHandlerRC_Eat;
		case 'f': case 'F':
			toggle_fullscreen();
			return MUI_EventHandlerRC_Eat;
		}
	}
	return 0;
}

static ULONG pv_dispatcher(struct IClass *cl __asm("a0"), Object *obj __asm("a2"), Msg msg __asm("a1"))
{
	struct PVData *data;

	switch (msg->MethodID)
	{
	case MUIM_AskMinMax:
	{
		struct MUI_MinMax *mm;
		DoSuperMethodA(cl, obj, msg);
		mm = ((struct MUIP_AskMinMax *)msg)->MinMaxInfo;
		mm->MinWidth += 64;
		mm->MinHeight += 64;
		mm->DefWidth += 640;
		mm->DefHeight += 480;
		mm->MaxWidth += MUI_MAXMAX;
		mm->MaxHeight += MUI_MAXMAX;
		return 0;
	}
	case MUIM_Setup:
		if (!DoSuperMethodA(cl, obj, msg))
			return FALSE;
		data = INST_DATA(cl, obj);
		data->ehn.ehn_Priority = 0;
		data->ehn.ehn_Flags = 0;
		data->ehn.ehn_Object = obj;
		data->ehn.ehn_Class = cl;
		data->ehn.ehn_Events = IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS;
		data->dragging = FALSE;
		DoMethod(_win(obj), MUIM_Window_AddEventHandler, &data->ehn);
		return TRUE;
	case MUIM_Cleanup:
		data = INST_DATA(cl, obj);
		DoMethod(_win(obj), MUIM_Window_RemEventHandler, &data->ehn);
		data->ehn.ehn_Events = IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS;
		return DoSuperMethodA(cl, obj, msg);
	case MUIM_Draw:
		DoSuperMethodA(cl, obj, msg);
		if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE))
			pv_draw(obj);
		return 0;
	case MUIM_HandleEvent:
		return pv_handle_event(cl, obj, (struct MUIP_HandleEvent *)msg);
	case OM_SET:
	{
		struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *tag;
		while ((tag = NextTagItem(&tags)))
		{
			if (tag->ti_Tag == PVA_SCROLLY)
			{
				if ((int)tag->ti_Data != G.sy)
				{
					G.sy = tag->ti_Data;
					MUI_Redraw(obj, MADF_DRAWUPDATE);
				}
			}
			else if (tag->ti_Tag == PVA_SCROLLX)
			{
				if ((int)tag->ti_Data != G.sx)
				{
					G.sx = tag->ti_Data;
					MUI_Redraw(obj, MADF_DRAWUPDATE);
				}
			}
		}
		return DoSuperMethodA(cl, obj, msg);
	}
	}
	return DoSuperMethodA(cl, obj, msg);
}

/* --- documents --------------------------------------------------------- */

static void show_error(const char *what, const char *detail)
{
	MUI_Request(G.app, G.win, 0, (STRPTR)"ApolloPDF", (STRPTR)"_OK",
	            (STRPTR)"\33c%s\n\n%s", (IPTR)what, (IPTR)detail);
}

static void update_title(void)
{
	static char wtitle[320];
	if (G.doc)
	{
		const char *t = G.title[0] ? G.title : (const char *)FilePart((STRPTR)G.path);
		snprintf(wtitle, sizeof wtitle, "ApolloPDF: %s (%d %s)", t, G.npages,
		         G.npages == 1 ? "page" : "pages");
	}
	else
		strcpy(wtitle, "ApolloPDF");
	set(G.win, MUIA_Window_Title, (IPTR)wtitle);
}

static BOOL open_doc(const char *path, int page)
{
	const char *err;
	apdf_doc *d;
	float w, h;

	set(G.app, MUIA_Application_Sleep, TRUE);
	d = apdf_open(path, &err);
	set(G.app, MUIA_Application_Sleep, FALSE);
	if (!d)
	{
		show_error(path, err);
		return FALSE;
	}
	if (page < 0)
		page = 0;
	if (page >= apdf_page_count(d))
		page = apdf_page_count(d) - 1;
	if (!apdf_page_size(d, page, &w, &h))
	{
		apdf_close(d);
		show_error(path, "Cannot read the page");
		return FALSE;
	}
	if (G.doc)
		apdf_close(G.doc);
	G.doc = d;
	G.npages = apdf_page_count(d);
	G.page = page;
	G.pw = w;
	G.ph = h;
	G.sx = G.sy = 0;
	G.cache_page = -1;
	strncpy(G.path, path, sizeof G.path - 1);
	G.path[sizeof G.path - 1] = 0;
	apdf_title(d, G.title, sizeof G.title);
	if (G.mode == MODE_ZOOM)
		G.mode = MODE_FITPAGE;
	layout();
	update_title();
	G.ui_dirty = TRUE;
	redraw();
	return TRUE;
}

static void request_file(void)
{
	struct FileRequester *fr;
	char path[512];

	fr = (struct FileRequester *)AllocAslRequestTags(ASL_FileRequest,
		ASLFR_TitleText, (IPTR)"Open",
		ASLFR_DoPatterns, TRUE,
		ASLFR_InitialPattern, (IPTR)"#?.(pdf|xps|oxps|epub|cbz|fb2|mobi|svg)",
		ASLFR_InitialDrawer, (IPTR)G.lastdir,
		TAG_DONE);
	if (!fr)
		return;
	set(G.app, MUIA_Application_Sleep, TRUE);
	if (AslRequestTags(fr, ASLFR_Window, xget(G.win, MUIA_Window_Window), TAG_DONE))
	{
		strncpy(G.lastdir, (char *)fr->fr_Drawer, sizeof G.lastdir - 1);
		strncpy(path, (char *)fr->fr_Drawer, sizeof path - 1);
		path[sizeof path - 1] = 0;
		AddPart((STRPTR)path, fr->fr_File, sizeof path);
		set(G.app, MUIA_Application_Sleep, FALSE);
		open_doc(path, 0);
	}
	else
		set(G.app, MUIA_Application_Sleep, FALSE);
	FreeAslRequest(fr);
}

/* A file dropped on the window: remember it, the main loop opens it. */
static ULONG drop_func(struct Hook *h __asm("a0"), Object *obj __asm("a2"), APTR param __asm("a1"))
{
	struct AppMessage *am = *(struct AppMessage **)param;
	(void)h; (void)obj;
	if (am && am->am_NumArgs > 0)
	{
		struct WBArg *wa = am->am_ArgList;
		if (wa->wa_Lock && NameFromLock(wa->wa_Lock, (STRPTR)G.pending, sizeof G.pending))
			AddPart((STRPTR)G.pending, wa->wa_Name, sizeof G.pending);
		else
			G.pending[0] = 0;
	}
	return 0;
}
static struct Hook drop_hook = { { NULL, NULL }, (ULONG (*)())drop_func, NULL, NULL };

/* --- the window ----------------------------------------------------------- */

static void update_ui(void)
{
	static char pages[32], zoomtxt[16], status[96];

	if (G.props_dirty && G.vbar)
	{
		G.props_dirty = FALSE;
		SetAttrs(G.vbar, MUIA_NoNotify, TRUE,
		         MUIA_Prop_Entries, G.doc ? G.PH : 1,
		         MUIA_Prop_Visible, G.doc ? (G.vh < G.PH ? G.vh : G.PH) : 1,
		         MUIA_Prop_First, G.sy, TAG_DONE);
		SetAttrs(G.hbar, MUIA_NoNotify, TRUE,
		         MUIA_Prop_Entries, G.doc ? G.PW : 1,
		         MUIA_Prop_Visible, G.doc ? (G.vw < G.PW ? G.vw : G.PW) : 1,
		         MUIA_Prop_First, G.sx, TAG_DONE);
	}
	if (!G.ui_dirty)
		return;
	G.ui_dirty = FALSE;
	if (!G.doc)
		return;
	snprintf(pages, sizeof pages, "/ %d", G.npages);
	snprintf(zoomtxt, sizeof zoomtxt, "%d%%", (int)(G.zoom * 100.0f + 0.5f));
	snprintf(status, sizeof status, "%s   %d%%   %lu.%02lu s",
	         G.mode == MODE_FITPAGE ? "Fit page" : G.mode == MODE_FITWIDTH ? "Fit width" : "Zoom",
	         (int)(G.zoom * 100.0f + 0.5f),
	         (unsigned long)(G.last_ms / 1000), (unsigned long)(G.last_ms % 1000) / 10);
	nnset(G.str_page, MUIA_String_Integer, G.page + 1);
	set(G.txt_pages, MUIA_Text_Contents, (IPTR)pages);
	set(G.txt_zoom, MUIA_Text_Contents, (IPTR)zoomtxt);
	set(G.txt_status, MUIA_Text_Contents, (IPTR)status);
}

/* One piece of background work, done only while no input waits:
 * fill the whole-page cache band by band, then build the next and the
 * previous pages' display lists. FALSE when there is nothing left. */
static int prefetched_for = -1;

static BOOL idle_step(void)
{
	if (!G.doc)
		return FALSE;
	if ((G.PW > G.vw || G.PH > G.vh) && cache_claim() && G.cache_rows < G.PH)
	{
		int rows = G.PH - G.cache_rows;
		if (rows > BAND_ROWS)
			rows = BAND_ROWS;
		apdf_render(G.doc, G.page, G.zoom, 0, G.cache_rows, G.PW, rows,
		            G.cache + (ULONG)G.cache_rows * G.PW * 3, G.PW * 3);
		G.cache_rows += rows;
		return TRUE;
	}
	if (prefetched_for != G.page)
	{
		prefetched_for = G.page;
		apdf_prefetch(G.doc, G.page + 1);
		return TRUE;
	}
	return FALSE;
}

static struct NewMenu menu[] =
{
	{ NM_TITLE, (STRPTR)"Project",        NULL, 0, 0, NULL },
	{ NM_ITEM,  (STRPTR)"Open...",        (STRPTR)"O", 0, 0, (APTR)ID_OPEN },
	{ NM_ITEM,  (STRPTR)"Go to page...",  (STRPTR)"G", 0, 0, (APTR)ID_GOTOKEY },
	{ NM_ITEM,  NM_BARLABEL,              NULL, 0, 0, NULL },
	{ NM_ITEM,  (STRPTR)"About...",       (STRPTR)"?", 0, 0, (APTR)ID_ABOUT },
	{ NM_ITEM,  NM_BARLABEL,              NULL, 0, 0, NULL },
	{ NM_ITEM,  (STRPTR)"Quit",           (STRPTR)"Q", 0, 0, (APTR)ID_QUIT },
	{ NM_TITLE, (STRPTR)"View",           NULL, 0, 0, NULL },
	{ NM_ITEM,  (STRPTR)"Zoom in",        NULL, 0, 0, (APTR)ID_ZOOMIN },
	{ NM_ITEM,  (STRPTR)"Zoom out",       NULL, 0, 0, (APTR)ID_ZOOMOUT },
	{ NM_ITEM,  (STRPTR)"100%",           NULL, 0, 0, (APTR)ID_100 },
	{ NM_ITEM,  (STRPTR)"Fit page",       NULL, 0, 0, (APTR)ID_FITPAGE },
	{ NM_ITEM,  (STRPTR)"Fit width",      NULL, 0, 0, (APTR)ID_FITWIDTH },
	{ NM_ITEM,  (STRPTR)"Full screen",    NULL, 0, 0, (APTR)ID_FULL },
	{ NM_END,   NULL,                     NULL, 0, 0, NULL }
};

static BOOL build_window(void)
{
	Object *b_open, *b_first, *b_prev, *b_next, *b_last, *b_out, *b_in, *b_100, *b_fp, *b_fw;

	pv_class = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(struct PVData),
	                                 (APTR)pv_dispatcher);
	if (!pv_class)
		return FALSE;

	G.app = ApplicationObject,
		MUIA_Application_Title, (IPTR)"ApolloPDF",
		MUIA_Application_Version, (IPTR)version,
		MUIA_Application_Description, (IPTR)"PDF, XPS, EPUB and CBZ viewer",
		MUIA_Application_Copyright, (IPTR)"AGPLv3, ApolloTeam",
		MUIA_Application_Author, (IPTR)"ApolloTeam",
		MUIA_Application_Base, (IPTR)"APOLLOPDF",
		MUIA_Application_Menustrip, (IPTR)MUI_MakeObject(MUIO_MenustripNM, (IPTR)menu, 0),

		SubWindow, (IPTR)(G.win = WindowObject,
			MUIA_Window_ID, MAKE_ID('A','P','D','F'),
			MUIA_Window_Title, (IPTR)"ApolloPDF",
			MUIA_Window_Width, MUIV_Window_Width_Screen(80),
			MUIA_Window_Height, MUIV_Window_Height_Screen(90),
			MUIA_Window_SizeGadget, TRUE,
			MUIA_Window_AppWindow, TRUE,

			WindowContents, (IPTR)(VGroup,
				MUIA_Group_HorizSpacing, 4,
				MUIA_Group_VertSpacing, 4,

				/* toolbar */
				Child, (IPTR)(G.toolbar = HGroup,
					MUIA_Frame, MUIV_Frame_Group,
					MUIA_Group_HorizSpacing, 4,
					MUIA_Group_VertSpacing, 4,
					Child, (IPTR)(b_open = SimpleButton((STRPTR)"Open")),
					Child, (IPTR)HSpace(4),
					Child, (IPTR)(b_first = SimpleButton((STRPTR)"|<")),
					Child, (IPTR)(b_prev = SimpleButton((STRPTR)"<")),
					Child, (IPTR)(G.str_page = StringObject,
						StringFrame,
						MUIA_String_Accept, (IPTR)"0123456789",
						MUIA_String_MaxLen, 7,
						MUIA_String_Format, MUIV_String_Format_Right,
						MUIA_FixWidthTxt, (IPTR)"00000",
					End),
					Child, (IPTR)(G.txt_pages = TextObject,
						MUIA_Text_Contents, (IPTR)"/ 0",
						MUIA_FixWidthTxt, (IPTR)"/ 00000",
					End),
					Child, (IPTR)(b_next = SimpleButton((STRPTR)">")),
					Child, (IPTR)(b_last = SimpleButton((STRPTR)">|")),
					Child, (IPTR)HSpace(4),
					Child, (IPTR)(b_out = SimpleButton((STRPTR)"-")),
					Child, (IPTR)(G.txt_zoom = TextObject,
						TextFrame,
						MUIA_Background, MUII_TextBack,
						MUIA_Text_PreParse, (IPTR)"\33c",
						MUIA_Text_Contents, (IPTR)"",
						MUIA_FixWidthTxt, (IPTR)"0000%",
					End),
					Child, (IPTR)(b_in = SimpleButton((STRPTR)"+")),
					Child, (IPTR)(b_100 = SimpleButton((STRPTR)"100%")),
					Child, (IPTR)(b_fp = SimpleButton((STRPTR)"Page")),
					Child, (IPTR)(b_fw = SimpleButton((STRPTR)"Width")),
					Child, (IPTR)HSpace(0),
				End),

				/* page area with scroll bars */
				Child, (IPTR)(HGroup,
					MUIA_Group_HorizSpacing, 0,
					MUIA_Group_VertSpacing, 0,
					Child, (IPTR)(VGroup,
						MUIA_Group_HorizSpacing, 0,
						MUIA_Group_VertSpacing, 0,
						Child, (IPTR)(G.pv = NewObject(pv_class->mcc_Class, NULL,
							MUIA_Background, MUII_BACKGROUND,
							MUIA_FillArea, FALSE,
							TAG_DONE)),
						Child, (IPTR)(G.hbar = ScrollbarObject,
							MUIA_Group_Horiz, TRUE,
						End),
					End),
					Child, (IPTR)(G.vbar = ScrollbarObject, End),
				End),

				/* status */
				Child, (IPTR)(G.statusgrp = HGroup,
					MUIA_Frame, MUIV_Frame_Group,
					MUIA_Group_HorizSpacing, 4,
					MUIA_Group_VertSpacing, 4,
					Child, (IPTR)(G.txt_status = TextObject,
						TextFrame,
						MUIA_Background, MUII_TextBack,
						MUIA_FixHeightTxt, (IPTR)"A",
						MUIA_Text_Contents, (IPTR)"",
					End),
				End),
			End),
		End),
	End;

	if (!G.app)
		return FALSE;

	DoMethod(b_open, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_OPEN);
	DoMethod(b_first, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_FIRST);
	DoMethod(b_prev, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_PREV);
	DoMethod(b_next, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_NEXT);
	DoMethod(b_last, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_LAST);
	DoMethod(b_out, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_ZOOMOUT);
	DoMethod(b_in, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_ZOOMIN);
	DoMethod(b_100, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_100);
	DoMethod(b_fp, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_FITPAGE);
	DoMethod(b_fw, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)G.app, 2, MUIM_Application_ReturnID, ID_FITWIDTH);
	DoMethod(G.str_page, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, (IPTR)G.app, 2,
	         MUIM_Application_ReturnID, ID_GOTO);
	DoMethod(G.vbar, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (IPTR)G.pv, 3,
	         MUIM_Set, PVA_SCROLLY, MUIV_TriggerValue);
	DoMethod(G.hbar, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (IPTR)G.pv, 3,
	         MUIM_Set, PVA_SCROLLX, MUIV_TriggerValue);
	DoMethod(G.win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)G.app, 2,
	         MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
	DoMethod(G.pv, MUIM_Notify, MUIA_AppMessage, MUIV_EveryTime, (IPTR)G.pv, 3,
	         MUIM_CallHook, (IPTR)&drop_hook, MUIV_TriggerValue);
	return TRUE;
}

static void about(void)
{
	MUI_Request(G.app, G.win, 0, (STRPTR)"About ApolloPDF", (STRPTR)"_OK",
		(STRPTR)"\33c\33bApolloPDF " APDF_VERSION "\33n\n\n"
		"PDF, XPS, EPUB and CBZ viewer for ApolloOS R10\n"
		"Rendering by MuPDF 1.28.2, Artifex Software, Inc.\n\n"
		"Licensed under the GNU Affero General Public License v3.\n"
		"Source: github.com/ApolloTeam-dev/ApolloPDF");
}

/* --- start-up -------------------------------------------------------------- */

static void read_tooltypes(struct WBStartup *wbs)
{
	struct DiskObject *dobj;
	BPTR old;
	STRPTR v;
	if (!wbs || wbs->sm_NumArgs < 1)
		return;
	old = CurrentDir(wbs->sm_ArgList[0].wa_Lock);
	dobj = GetDiskObject(wbs->sm_ArgList[0].wa_Name);
	if (dobj)
	{
		if ((v = FindToolType((CONST_STRPTR *)dobj->do_ToolTypes, (STRPTR)"CACHE")))
			G.cache_mb = strtoul((char *)v, NULL, 10);
		if (FindToolType((CONST_STRPTR *)dobj->do_ToolTypes, (STRPTR)"TIMING"))
			G.timing = TRUE;
		FreeDiskObject(dobj);
	}
	CurrentDir(old);
}

static int real_main(void)
{
	struct timerequest tr;
	BOOL timer_open = FALSE;
	struct RDArgs *rda = NULL;
	IPTR args[4] = { 0, 0, 0, 0 };
	ULONG sigs = 0;
	BOOL run = TRUE;
	int rc = RETURN_OK;

	G.cache_mb = 32;
	G.start_page = 0;
	G.mode = MODE_FITPAGE;
	G.zoom = 1.0f;
	G.cache_page = -1;

	if (g_argc == 0)
	{
		struct WBStartup *wbs = (struct WBStartup *)g_argv;
		read_tooltypes(wbs);
		if (wbs->sm_NumArgs > 1)
		{
			struct WBArg *wa = &wbs->sm_ArgList[1];
			if (NameFromLock(wa->wa_Lock, (STRPTR)G.pending, sizeof G.pending))
				AddPart((STRPTR)G.pending, wa->wa_Name, sizeof G.pending);
		}
	}
	else
	{
		rda = ReadArgs((STRPTR)"FILE,PAGE/K/N,CACHE/K/N,TIMING/S", (LONG *)args, NULL);
		if (!rda)
		{
			PrintFault(IoErr(), (STRPTR)"ApolloPDF");
			return RETURN_FAIL;
		}
		if (args[0])
		{
			/* Full path, so a later requester starts in its drawer. */
			BPTR lock = Lock((STRPTR)args[0], ACCESS_READ);
			if (!lock || !NameFromLock(lock, (STRPTR)G.pending, sizeof G.pending))
				strncpy(G.pending, (char *)args[0], sizeof G.pending - 1);
			if (lock)
				UnLock(lock);
		}
		if (args[1])
			G.start_page = *(LONG *)args[1] - 1;
		if (args[2])
			G.cache_mb = *(ULONG *)args[2];
		if (args[3])
			G.timing = TRUE;
		FreeArgs(rda);
	}
	if (G.pending[0])
	{
		strncpy(G.lastdir, G.pending, sizeof G.lastdir - 1);
		*PathPart((STRPTR)G.lastdir) = 0;
	}

	if (!OpenDevice((STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0))
	{
		TimerBase = tr.tr_node.io_Device;
		timer_open = TRUE;
	}

	MUIMasterBase = OpenLibrary((STRPTR)"muimaster.library", 19);
	CyberGfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 41);
	if (!MUIMasterBase || !CyberGfxBase)
	{
		PutStr((STRPTR)"ApolloPDF: needs muimaster.library 19 and cybergraphics.library 41\n");
		rc = RETURN_FAIL;
		goto out;
	}

	if (!apdf_init(G.cache_mb, 24))
	{
		PutStr((STRPTR)"ApolloPDF: cannot start MuPDF (out of memory?)\n");
		rc = RETURN_FAIL;
		goto out;
	}

	if (!build_window())
	{
		PutStr((STRPTR)"ApolloPDF: cannot create the window (muimaster.library?)\n");
		rc = RETURN_FAIL;
		goto out;
	}

	set(G.win, MUIA_Window_Open, TRUE);
	if (!xget(G.win, MUIA_Window_Open))
	{
		rc = RETURN_FAIL;
		goto out;
	}
	set(G.win, MUIA_Window_DefaultObject, (IPTR)G.pv);

	if (G.pending[0])
	{
		char p[512];
		strcpy(p, G.pending);
		G.pending[0] = 0;
		open_doc(p, G.start_page);
	}
	update_ui();

	while (run)
	{
		ULONG id = DoMethod(G.app, MUIM_Application_NewInput, (IPTR)&sigs);
		switch (id)
		{
		case MUIV_Application_ReturnID_Quit:
		case ID_QUIT:
			run = FALSE;
			break;
		case ID_OPEN:    request_file(); break;
		case ID_FIRST:   go_page(0, FALSE); break;
		case ID_PREV:    go_page(G.page - 1, FALSE); break;
		case ID_NEXT:    go_page(G.page + 1, FALSE); break;
		case ID_LAST:    go_page(G.npages - 1, FALSE); break;
		case ID_ZOOMIN:  zoom_step(1); break;
		case ID_ZOOMOUT: zoom_step(-1); break;
		case ID_100:     set_zoom_mode(MODE_ZOOM, 1.0f); break;
		case ID_FITPAGE: set_zoom_mode(MODE_FITPAGE, 0); break;
		case ID_FITWIDTH: set_zoom_mode(MODE_FITWIDTH, 0); break;
		case ID_FULL:    toggle_fullscreen(); break;
		case ID_ABOUT:   about(); break;
		case ID_GOTOKEY:
			set(G.win, MUIA_Window_ActiveObject, (IPTR)G.str_page);
			break;
		case ID_GOTO:
			go_page((int)xget(G.str_page, MUIA_String_Integer) - 1, FALSE);
			G.ui_dirty = TRUE;
			set(G.win, MUIA_Window_ActiveObject, (IPTR)G.pv);
			break;
		}
		if (G.pending[0])
		{
			char p[512];
			strcpy(p, G.pending);
			G.pending[0] = 0;
			open_doc(p, 0);
		}
		update_ui();

		if (run && sigs)
		{
			/* Background work only while no input is waiting. */
			if (!(SetSignal(0, 0) & sigs) && idle_step())
				continue;
			sigs = Wait(sigs | SIGBREAKF_CTRL_C);
			if (sigs & SIGBREAKF_CTRL_C)
				run = FALSE;
		}
	}

out:
	if (G.app)
	{
		set(G.win, MUIA_Window_Open, FALSE);
		MUI_DisposeObject(G.app);
	}
	if (pv_class)
		MUI_DeleteCustomClass(pv_class);
	if (G.doc)
		apdf_close(G.doc);
	apdf_exit();
	if (G.cache)
		FreeVec(G.cache);
	if (G.viewbuf)
		FreeVec(G.viewbuf);
	if (timer_open)
		CloseDevice((struct IORequest *)&tr);
	if (CyberGfxBase)
		CloseLibrary(CyberGfxBase);
	if (MUIMasterBase)
		CloseLibrary(MUIMasterBase);
	TimerBase = NULL;
	return rc;
}

int apdf_call_with_stack(int (*func)(void), APTR lower, ULONG size);

int main(int argc, char **argv)
{
	struct Task *me = FindTask(NULL);
	ULONG have = (ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower;
	APTR stack;
	int rc;

	g_argc = argc;
	g_argv = argv;
	if (have >= STACK_SIZE)
		return real_main();
	stack = AllocVec(STACK_SIZE, MEMF_ANY);
	if (!stack)
		return RETURN_FAIL;
	rc = apdf_call_with_stack(real_main, stack, STACK_SIZE);
	FreeVec(stack);
	return rc;
}
