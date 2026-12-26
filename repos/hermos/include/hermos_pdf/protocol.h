/*
 * \brief  What Notes and the PDF Cell say to each other
 * \author HermOS
 * \date   2026-12-26
 *
 * Notes owns the window and the files. A Cell without network, files, and screen reads the PDF and
 * answers with pictures, letters, and (for saving) the bytes of the new file. It gets two ROMs, the
 * document and the request, and writes one report, the answer. Notes treats every number in an answer
 * as untrusted, because a hostile PDF may have taken over the Cell.
 */
#ifndef _HERMOS_PDF__PROTOCOL_H_
#define _HERMOS_PDF__PROTOCOL_H_

namespace Hermos_pdf {

	using u8 = unsigned char; using u16 = unsigned short; using u32 = unsigned;

	enum : u32 {
		REQUEST_MAGIC = 0x51525048, ANSWER_MAGIC = 0x4e415048,
		MAX_PIXELS    = 5*1024*1024,          /* of one page picture: A4 at 230 dpi */
		MAX_SIDE      = 6000,
		MAX_CHARS     = 60000,
		MAX_LINKS     = 1000,
		MAX_HITS      = 1000,
		MAX_PAGES     = 100000,
		MAX_MARKS     = 2000,
		POOL_BYTES    = 512*1024,             /* text and pen strokes of the marks */
		MAX_DOCUMENT  = 24*1024*1024,
		ANSWER_BYTES  = 28*1024*1024,
		REQUEST_BYTES = 640*1024,
	};

	enum Op     : u32 { OP_PAGE = 1, OP_FIND = 2, OP_SAVE = 3 };
	enum Status : u32 { ST_OK = 0, ST_PASSWORD = 1, ST_NOT_PDF = 2, ST_PAGE = 3, ST_TOO_BIG = 4, ST_NOT_SAVED = 5 };
	enum Kind   : u32 { HIGHLIGHT = 1, TEXT = 2, INK = 3, STRIKE = 4 };

	/* all positions are in points, from the top left corner of the page as it is shown */
	struct Mark
	{
		u32 kind, page, rgb;
		float x0, y0, x1, y1, size;           /* TEXT: box and letter size, INK: size is the pen width */
		u32 off, len;                         /* in the pool: UTF-8, or pairs of float */
	};

	struct Request
	{
		u32   magic, id, op, page;
		float scale;                          /* pixels per point */
		u32   num_marks, pool_used;
		char  query[128];
		char  password[128];
		Mark  marks[MAX_MARKS];
		/* the pool follows */
		char       *pool()       { return (char *)(this + 1); }
		char const *pool() const { return (char const *)(this + 1); }
	};
	static_assert(sizeof(Request) + POOL_BYTES <= REQUEST_BYTES);

	struct Char { float x0, y0, x1, y1; u32 cp; u32 line; };
	struct Link { float x0, y0, x1, y1; u32 page; };        /* page: ~0 for a web address */
	struct Hit  { float x0, y0, x1, y1; u32 page; };

	struct Answer
	{
		u32   magic, id, status, op;
		u32   pages, page;
		float page_w, page_h;                 /* points */
		u32   w, h;                           /* pixels, 0x00rrggbb */
		u32   num_chars, num_links, num_hits, num_bytes;
		/* then, in this order: pixels, chars, links, hits, bytes */
		u8       *data()       { return (u8 *)(this + 1); }
		u8 const *data() const { return (u8 const *)(this + 1); }
	};
}

#endif /* _HERMOS_PDF__PROTOCOL_H_ */
