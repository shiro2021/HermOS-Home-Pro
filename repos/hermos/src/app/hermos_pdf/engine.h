/*
 * \brief  Reads, searches, and marks a PDF with MuPDF; plain C++, tested on the host (src/test/pdf_host)
 * \author HermOS
 * \date   2026-12-26
 */
#ifndef _HERMOS_PDF__ENGINE_H_
#define _HERMOS_PDF__ENGINE_H_

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}
#include <string.h>
#include <hermos_pdf/protocol.h>

namespace Hermos_pdf { struct Engine; }

struct Hermos_pdf::Engine
{
	fz_context  *_ctx  = nullptr;
	fz_stream   *_file = nullptr;
	fz_document *_doc  = nullptr;
	u8 const    *_data;
	size_t const _size;
	bool         _tried = false;

	Engine(u8 const *data, size_t size) : _data(data), _size(size)
	{
		_ctx = fz_new_context(nullptr, nullptr, 48u << 20);
		if (_ctx) { fz_set_warning_callback(_ctx, [] (void *, char const *) { }, nullptr); fz_set_error_callback(_ctx, [] (void *, char const *) { }, nullptr); }
	}

	~Engine() { if (_ctx) { fz_drop_document(_ctx, _doc); fz_drop_stream(_ctx, _file); fz_drop_context(_ctx); } }

	/* the document stays open between requests */
	u32 _open(char const *password)
	{
		if (!_ctx) return ST_TOO_BIG;
		if (!_doc && !_tried) {
			_tried = true;
			fz_try(_ctx) {
				_file = fz_open_memory(_ctx, _data, _size);
				_doc  = (fz_document *)pdf_open_document_with_stream(_ctx, _file);
			}
			fz_catch(_ctx) { fz_report_error(_ctx); _doc = nullptr; }
		}
		if (!_doc) return ST_NOT_PDF;
		u32 st = ST_OK;
		fz_try(_ctx) {
			if (fz_needs_password(_ctx, _doc) && !_open_ok) {
				if (!fz_authenticate_password(_ctx, _doc, password)) st = ST_PASSWORD; else _open_ok = true;
			}
		}
		fz_catch(_ctx) { fz_report_error(_ctx); st = ST_NOT_PDF; }
		return st;
	}
	bool _open_ok = false;

	static bool _fits(size_t used, size_t more, size_t cap) { return more <= cap && used <= cap - more; }

	void _page(Request const &q, Answer &a, size_t cap)
	{
		fz_page *page = nullptr; fz_pixmap *pix = nullptr; fz_device *dev = nullptr; fz_stext_page *text = nullptr; fz_link *links = nullptr;
		fz_var(page); fz_var(pix); fz_var(dev); fz_var(text); fz_var(links);
		fz_try(_ctx) {
			page = fz_load_page(_ctx, _doc, int(q.page));
			fz_rect const box = fz_bound_page(_ctx, page);
			float const pw = box.x1 - box.x0, ph = box.y1 - box.y0;
			if (!(pw > 0.5f && ph > 0.5f && pw < 1e5f && ph < 1e5f)) fz_throw(_ctx, FZ_ERROR_FORMAT, "page size");
			a.page_w = pw; a.page_h = ph;

			/* never more pixels than Notes can take */
			float s = q.scale; if (!(s > 0.05f)) s = 0.05f; if (s > 8) s = 8;
			if (pw*s > float(MAX_SIDE)) s = float(MAX_SIDE)/pw;
			if (ph*s > float(MAX_SIDE)) s = float(MAX_SIDE)/ph;
			while (double(pw*s + 1)*double(ph*s + 1) > double(MAX_PIXELS)) s *= 0.97f;
			int const w = int(pw*s) < 1 ? 1 : int(pw*s), h = int(ph*s) < 1 ? 1 : int(ph*s);
			if (!_fits(sizeof(Answer), size_t(w)*size_t(h)*4, cap)) fz_throw(_ctx, FZ_ERROR_LIMIT, "picture");

			/* the picture is drawn into the answer itself */
			fz_irect const area = { 0, 0, w, h };
			pix = fz_new_pixmap_with_bbox_and_data(_ctx, fz_device_bgr(_ctx), area, nullptr, 1, a.data());
			fz_clear_pixmap_with_value(_ctx, pix, 255);
			fz_matrix const m = fz_concat(fz_translate(-box.x0, -box.y0), fz_scale(float(w)/pw, float(h)/ph));
			dev = fz_new_draw_device(_ctx, m, pix);
			fz_run_page(_ctx, page, dev, fz_identity, nullptr);
			fz_close_device(_ctx, dev);
			a.w = u32(w); a.h = u32(h);
		}
		fz_always(_ctx) { fz_drop_device(_ctx, dev); fz_drop_pixmap(_ctx, pix); }
		fz_catch(_ctx) { fz_report_error(_ctx); fz_drop_page(_ctx, page); a.status = ST_PAGE; a.w = a.h = 0; return; }

		size_t used = sizeof(Answer) + size_t(a.w)*size_t(a.h)*4;

		/* letters for selecting and copying; a page without them can still be read */
		fz_try(_ctx) {
			fz_rect const box = fz_bound_page(_ctx, page);
			fz_stext_options opt { };
			text = fz_new_stext_page_from_page(_ctx, page, &opt);
			Char *out = (Char *)((u8 *)&a + used); u32 n = 0, line = 0;
			for (fz_stext_block *b = text->first_block; b; b = b->next) {
				if (b->type != FZ_STEXT_BLOCK_TEXT) continue;
				for (fz_stext_line *l = b->u.t.first_line; l; l = l->next, line++)
					for (fz_stext_char *c = l->first_char; c; c = c->next) {
						if (n >= MAX_CHARS || !_fits(used, (n + 1)*sizeof(Char), cap)) break;
						fz_rect const r = fz_rect_from_quad(c->quad);
						out[n++] = { r.x0 - box.x0, r.y0 - box.y0, r.x1 - box.x0, r.y1 - box.y0, u32(c->c), line };
					}
			}
			a.num_chars = n; used += n*sizeof(Char);

			links = fz_load_links(_ctx, page);
			Link *lo = (Link *)((u8 *)&a + used); u32 k = 0;
			for (fz_link *l = links; l && k < MAX_LINKS && _fits(used, (k + 1)*sizeof(Link), cap); l = l->next) {
				u32 target = ~0u;
				if (l->uri && !fz_is_external_link(_ctx, l->uri)) {
					float x, y; fz_location const at = fz_resolve_link(_ctx, _doc, l->uri, &x, &y);
					int const p = fz_page_number_from_location(_ctx, _doc, at); if (p < 0) continue; target = u32(p);
				}
				lo[k++] = { l->rect.x0 - box.x0, l->rect.y0 - box.y0, l->rect.x1 - box.x0, l->rect.y1 - box.y0, target };
			}
			a.num_links = k;
		}
		fz_always(_ctx) { fz_drop_link(_ctx, links); fz_drop_stext_page(_ctx, text); fz_drop_page(_ctx, page); }
		fz_catch(_ctx) { fz_report_error(_ctx); }
	}

	void _find(Request const &q, Answer &a, size_t cap)
	{
		char needle[sizeof(q.query)]; memcpy(needle, q.query, sizeof needle); needle[sizeof needle - 1] = 0;
		if (!needle[0]) return;
		Hit *out = (Hit *)a.data(); u32 n = 0;
		for (u32 p = 0; p < a.pages && n < MAX_HITS; p++) {
			fz_page *page = nullptr; fz_var(page); fz_var(n);
			fz_try(_ctx) {
				page = fz_load_page(_ctx, _doc, int(p));
				fz_rect const box = fz_bound_page(_ctx, page);
				fz_quad quads[64]; int marks[64];
				int const k = fz_search_page(_ctx, page, needle, marks, quads, 64);
				for (int i = 0; i < k && n < MAX_HITS && _fits(sizeof(Answer), (n + 1)*sizeof(Hit), cap); i++) {
					fz_rect const r = fz_rect_from_quad(quads[i]);
					out[n++] = { r.x0 - box.x0, r.y0 - box.y0, r.x1 - box.x0, r.y1 - box.y0, p };
				}
			}
			fz_always(_ctx) { fz_drop_page(_ctx, page); }
			fz_catch(_ctx) { fz_report_error(_ctx); }
		}
		a.num_hits = n;
	}

	/* put the marks into a fresh copy of the document, the open one stays as it is */
	void _save(Request const &q, Answer &a, size_t cap)
	{
		fz_stream *file = nullptr; pdf_document *doc = nullptr; fz_buffer *buf = nullptr; fz_output *out = nullptr; pdf_page *page = nullptr;
		fz_var(file); fz_var(doc); fz_var(buf); fz_var(out); fz_var(page);
		fz_try(_ctx) {
			file = fz_open_memory(_ctx, _data, _size);
			doc  = pdf_open_document_with_stream(_ctx, file);
			if (pdf_needs_password(_ctx, doc) && !pdf_authenticate_password(_ctx, doc, q.password)) fz_throw(_ctx, FZ_ERROR_ARGUMENT, "password");

			u32 const marks = q.num_marks < u32(MAX_MARKS) ? q.num_marks : u32(MAX_MARKS);
			for (u32 p = 0; p < a.pages; p++) {
				bool any = false; for (u32 i = 0; i < marks; i++) any |= q.marks[i].page == p;
				if (!any) continue;
				page = pdf_load_page(_ctx, doc, int(p));
				fz_rect const box = pdf_bound_page(_ctx, page, FZ_CROP_BOX);
				for (u32 i = 0; i < marks; i++) if (q.marks[i].page == p) _mark(q, q.marks[i], page, box);
				pdf_update_page(_ctx, page);
				pdf_drop_page(_ctx, page); page = nullptr;
			}

			pdf_write_options opt = pdf_default_write_options;
			opt.do_incremental = pdf_can_be_saved_incrementally(_ctx, doc);   /* the original bytes stay in the file */
			if (!opt.do_incremental) { opt.do_garbage = 1; opt.do_compress = 1; }
			buf = fz_new_buffer(_ctx, _size + 65536);
			out = fz_new_output_with_buffer(_ctx, buf);
			pdf_write_document(_ctx, doc, out, &opt);
			fz_close_output(_ctx, out);

			u8 *bytes; size_t const n = fz_buffer_storage(_ctx, buf, &bytes);
			if (!_fits(sizeof(Answer), n, cap)) fz_throw(_ctx, FZ_ERROR_LIMIT, "file");
			memcpy(a.data(), bytes, n);
			a.num_bytes = u32(n);
		}
		fz_always(_ctx) { fz_drop_output(_ctx, out); fz_drop_buffer(_ctx, buf); pdf_drop_page(_ctx, page); pdf_drop_document(_ctx, doc); fz_drop_stream(_ctx, file); }
		fz_catch(_ctx) { fz_report_error(_ctx); a.num_bytes = 0; a.status = ST_NOT_SAVED; }
	}

	char _text[8192];

	void _mark(Request const &q, Mark const &m, pdf_page *page, fz_rect box)
	{
		if (m.off > u32(POOL_BYTES) || m.len > u32(POOL_BYTES) - m.off) return;
		float const rgb[3] = { float(m.rgb >> 16 & 255)/255, float(m.rgb >> 8 & 255)/255, float(m.rgb & 255)/255 };
		fz_rect const r = { m.x0 + box.x0, m.y0 + box.y0, m.x1 + box.x0, m.y1 + box.y0 };
		pdf_annot *an = nullptr; fz_var(an);
		fz_try(_ctx) {
			switch (m.kind) {
			case HIGHLIGHT: case STRIKE: {
				an = pdf_create_annot(_ctx, page, m.kind == STRIKE ? PDF_ANNOT_STRIKE_OUT : PDF_ANNOT_HIGHLIGHT);
				pdf_set_annot_color(_ctx, an, 3, rgb);
				pdf_add_annot_quad_point(_ctx, an, fz_quad_from_rect(r));
				break; }
			case TEXT: {
				size_t const n = m.len < sizeof(_text) ? m.len : sizeof(_text) - 1;
				memcpy(_text, q.pool() + m.off, n); _text[n] = 0;
				an = pdf_create_annot(_ctx, page, PDF_ANNOT_FREE_TEXT);
				pdf_set_annot_rect(_ctx, an, r);
				pdf_set_annot_default_appearance(_ctx, an, "Helv", m.size, 3, rgb);
				pdf_set_annot_border_width(_ctx, an, 0);
				pdf_set_annot_contents(_ctx, an, _text);
				break; }
			case INK: {
				u32 const n = m.len/8; if (n < 2 || m.off % 4) break;
				float const *xy = (float const *)(q.pool() + m.off);
				an = pdf_create_annot(_ctx, page, PDF_ANNOT_INK);
				pdf_set_annot_color(_ctx, an, 3, rgb);
				pdf_set_annot_border_width(_ctx, an, m.size);
				pdf_add_annot_ink_list_stroke(_ctx, an);
				for (u32 i = 0; i < n; i++) pdf_add_annot_ink_list_stroke_vertex(_ctx, an, fz_make_point(xy[2*i] + box.x0, xy[2*i + 1] + box.y0));
				break; }
			default: break;
			}
			if (an) pdf_update_annot(_ctx, an);
		}
		fz_always(_ctx) { pdf_drop_annot(_ctx, an); }
		fz_catch(_ctx) { fz_rethrow(_ctx); }
	}

	/* answer one request; 'cap' is the space behind 'a'. Returns the number of bytes used. */
	size_t handle(Request const &q, Answer &a, size_t cap)
	{
		memset(&a, 0, sizeof a);
		a.magic = ANSWER_MAGIC; a.id = q.id; a.op = q.op; a.page = q.page;
		char password[sizeof(q.password)]; memcpy(password, q.password, sizeof password); password[sizeof password - 1] = 0;
		a.status = _open(password);
		if (a.status == ST_OK) {
			int n = 0;
			fz_try(_ctx) n = fz_count_pages(_ctx, _doc);
			fz_catch(_ctx) { fz_report_error(_ctx); n = 0; }
			if (n <= 0) a.status = ST_NOT_PDF;
			else {
				a.pages = u32(n) < u32(MAX_PAGES) ? u32(n) : u32(MAX_PAGES);
				switch (q.op) {
				case OP_PAGE: if (q.page < a.pages) _page(q, a, cap); else a.status = ST_PAGE; break;
				case OP_FIND: _find(q, a, cap); break;
				case OP_SAVE: _save(q, a, cap); break;
				}
			}
		}
		return sizeof(Answer) + size_t(a.w)*size_t(a.h)*4 + a.num_chars*sizeof(Char) + a.num_links*sizeof(Link) + a.num_hits*sizeof(Hit) + a.num_bytes;
	}
};

#endif /* _HERMOS_PDF__ENGINE_H_ */
