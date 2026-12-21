/*
 * \brief  libnsfb surface for Genode: NetSurf draws straight into a Gui session's framebuffer
 *
 * Registered under the name "genode" (type NSFB_SURFACE_LINUX, which has no other user on
 * Genode). The Genode side (gui_glue.cc) owns the Gui session, framebuffer and input.
 */

#include <stdbool.h>
#include <stdint.h>

#include "libnsfb.h"
#include "libnsfb_plot.h"
#include "libnsfb_plot_util.h"
#include "libnsfb_event.h"
#include "nsfb.h"
#include "surface.h"
#include "plot.h"
#include "cursor.h"

/* gui_glue.cc */
int  hermos_fb_open(int *w, int *h, void **ptr, int *stride_bytes);
int  hermos_fb_resize(int w, int h, void **ptr, int *stride_bytes);
void hermos_fb_refresh(int x, int y, int w, int h);
bool hermos_fb_event(nsfb_event_t *event, int timeout_ms);
void hermos_fb_close(void);

static int genode_defaults(nsfb_t *nsfb)
{
	nsfb->width  = 1024;
	nsfb->height = 768;
	nsfb->format = NSFB_FMT_XRGB8888;   /* Genode's Pixel_rgb888: 0x00RRGGBB */
	select_plotters(nsfb);
	return 0;
}

static int genode_initialise(nsfb_t *nsfb)
{
	int w = nsfb->width, h = nsfb->height, stride = 0;
	void *ptr = 0;
	if (hermos_fb_open(&w, &h, &ptr, &stride))
		return -1;
	nsfb->width   = w;
	nsfb->height  = h;
	nsfb->ptr     = ptr;
	nsfb->linelen = stride;
	return 0;
}

static int genode_geometry(nsfb_t *nsfb, int width, int height, enum nsfb_format_e format)
{
	if (format != NSFB_FMT_ANY && format != NSFB_FMT_XRGB8888)
		return -1;
	if (width  > 0) nsfb->width  = width;
	if (height > 0) nsfb->height = height;
	nsfb->format = NSFB_FMT_XRGB8888;
	select_plotters(nsfb);

	if (nsfb->ptr) {   /* already open: a new mode */
		void *ptr = 0; int stride = 0;
		if (hermos_fb_resize(nsfb->width, nsfb->height, &ptr, &stride))
			return -1;
		nsfb->ptr = ptr; nsfb->linelen = stride;
	} else
		nsfb->linelen = nsfb->width * 4;
	return 0;
}

static int genode_finalise(nsfb_t *nsfb)
{
	(void)nsfb;
	hermos_fb_close();
	return 0;
}

static bool genode_input(nsfb_t *nsfb, nsfb_event_t *event, int timeout)
{
	bool const got = hermos_fb_event(event, timeout);
	if (got && event->type == NSFB_EVENT_RESIZE) {
		/* the Cell was resized: adopt the new framebuffer size */
		genode_geometry(nsfb, event->value.resize.w, event->value.resize.h, NSFB_FMT_ANY);
	}
	return got;
}

static int genode_claim(nsfb_t *nsfb, nsfb_bbox_t *box)
{
	struct nsfb_cursor_s *cursor = nsfb->cursor;
	if (cursor && cursor->plotted && nsfb_plot_bbox_intersect(box, &cursor->loc))
		nsfb_cursor_clear(nsfb, cursor);
	return 0;
}

static int genode_update(nsfb_t *nsfb, nsfb_bbox_t *box)
{
	struct nsfb_cursor_s *cursor = nsfb->cursor;
	if (cursor && !cursor->plotted)
		nsfb_cursor_plot(nsfb, cursor);
	hermos_fb_refresh(box->x0, box->y0, box->x1 - box->x0, box->y1 - box->y0);
	return 0;
}

static int genode_cursor(nsfb_t *nsfb, struct nsfb_cursor_s *cursor)
{
	/* the Gui session shows HermOS's own pointer: NetSurf's software cursor stays off */
	(void)nsfb; (void)cursor;
	return true;
}

const nsfb_surface_rtns_t genode_rtns = {
	.defaults   = genode_defaults,
	.initialise = genode_initialise,
	.finalise   = genode_finalise,
	.input      = genode_input,
	.claim      = genode_claim,
	.update     = genode_update,
	.cursor     = genode_cursor,
	.geometry   = genode_geometry,
};

NSFB_SURFACE_DEF(genode, NSFB_SURFACE_LINUX, &genode_rtns)
