/*
 * \brief  Base of the small HermOS apps: drawing, buttons, text fields, and what an app may use
 *
 * An app is plain code without any Genode header. It draws into a canvas and gets keys, clicks,
 * the time, and its files from the 'Host'. main.cc connects it to a Cell, the host test (src/test/
 * app_host) to a picture file. Each app runs as a component of its own.
 */

#ifndef _HERMOS_APP__KIT_H_
#define _HERMOS_APP__KIT_H_

#include "scene_gfx.h"
#include <hermos_pdf/protocol.h>
#include <hermos_media/protocol.h>

namespace App { struct At { void *p; }; }
inline void *operator new(__SIZE_TYPE__, App::At at) noexcept { return at.p; }   /* construct in given memory */

namespace App {

using Scene::Rgba;
using Scene::Canvas;

/* ---- text helpers (no libc) ---- */

static inline size_t len(char const *s) { size_t n = 0; while (s[n]) n++; return n; }

static inline bool same(char const *a, char const *b)
{ while (*a && *a == *b) { a++; b++; } return *a == *b; }

template <size_t N> struct Str
{
	char s[N] { };
	size_t n = 0;

	Str() { }
	Str(char const *t) { add(t); }
	Str &add(char const *t) { while (*t && n + 1 < N) s[n++] = *t++; s[n] = 0; return *this; }
	Str &add(char const *t, size_t l) { for (size_t i = 0; i < l && n + 1 < N; i++) s[n++] = t[i]; s[n] = 0; return *this; }
	Str &chr(char c) { if (n + 1 < N) { s[n++] = c; s[n] = 0; } return *this; }
	Str &num(long v, int digits = 1)
	{
		if (v < 0) { chr('-'); v = -v; }
		char d[24]; int k = 0;
		do { d[k++] = char('0' + v % 10); v /= 10; } while (v || k < digits);
		while (k) chr(d[--k]);
		return *this;
	}
	void clear() { n = 0; s[0] = 0; }
	bool empty() const { return n == 0; }
};

static inline unsigned utf8_put(unsigned cp, char *o)
{
	if (cp < 0x80)    { o[0] = char(cp); return 1; }
	if (cp < 0x800)   { o[0] = char(0xc0 | cp >> 6);  o[1] = char(0x80 | (cp & 63)); return 2; }
	if (cp < 0x10000) { o[0] = char(0xe0 | cp >> 12); o[1] = char(0x80 | (cp >> 6 & 63)); o[2] = char(0x80 | (cp & 63)); return 3; }
	o[0] = char(0xf0 | cp >> 18); o[1] = char(0x80 | (cp >> 12 & 63)); o[2] = char(0x80 | (cp >> 6 & 63)); o[3] = char(0x80 | (cp & 63)); return 4;
}
static inline bool utf8_cont(char c) { return (c & 0xc0) == 0x80; }

/* ---- what an app gets from the system ---- */

struct Time { int year = 2026, month = 1, day = 1, hour = 0, minute = 0, second = 0; bool valid = false; };

using Name = Str<96>;

/* what Files sees in a folder; ext2 allows names of 255 bytes */
struct Entry { Str<256> name; bool dir = false; uint64_t size = 0; };

/* the Cell that opens a PDF file: one request at a time, the answer arrives at Program::pdf_answer */
struct Pdf_cell
{
	virtual ~Pdf_cell() { }
	virtual bool open(char const *path) = 0;                 /* a fresh Cell for this file, the old one is destroyed */
	virtual void close() = 0;
	virtual Hermos_pdf::Request *request() = 0;
	virtual void send() = 0;
};

/* the Cell that decodes a film or a piece of music, and the loudspeaker */
struct Media_cell
{
	virtual ~Media_cell() { }
	virtual bool start() = 0;                                  /* starts the Cell if it does not run */
	virtual void stop()  = 0;                                  /* destroys it */
	virtual Hermos_media::Control      *control() = 0;
	virtual Hermos_media::Stream const *stream()  = 0;         /* nullptr while the Cell starts */
	virtual void notify() = 0;                                 /* the control has changed */
	virtual void sound(bool playing, float volume) = 0;
	virtual long long position() = 0;                          /* in ms */
	virtual int  peak() { return 0; }                          /* the loudest sound so far, in percent */
	virtual int  gaps() { return 0; }                          /* the store of sound ran empty, since the start of this file */
	virtual int  late() { return 0; }                          /* the sender of the sound was too late, since the program began */
	virtual bool loudspeaker() = 0;                            /* is there a sound output? */
};

struct Host
{
	virtual ~Host() { }
	virtual Time     now() = 0;
	virtual uint64_t ms()  = 0;

	/* files below the app's own directories; 'write' replaces a file only once the new one is complete */
	virtual bool     read(char const *path, char *buf, size_t cap, size_t &got) = 0;
	virtual bool     write(char const *path, char const *buf, size_t size) = 0;
	virtual bool     rename(char const *from, char const *to) = 0;
	virtual unsigned list(char const *dir, Name *names, unsigned max) = 0;
	virtual bool     persistent() = 0;      /* false: files are lost when the computer is switched off */
	virtual void    *alloc(size_t) = 0;
	virtual void     log(char const *) = 0;
	/* for Files only: folders, and large files piece by piece. Paths below "Home" */
	virtual unsigned entries(char const *, Entry *, unsigned) { return 0; }
	virtual bool     exists(char const *) { return false; }
	virtual bool     make_dir(char const *) { return false; }
	virtual bool     remove(char const *) { return false; }                    /* a file, or an empty folder */
	virtual bool     move(char const *, char const *) { return false; }        /* never over something else */
	virtual bool     read_at(char const *, uint64_t, char *, size_t, size_t &) { return false; }
	virtual bool     append(char const *, char const *, size_t) { return false; }
	virtual bool     open_with(char const * /* program */, char const * /* path */) { return false; }
	virtual Pdf_cell *pdf() { return nullptr; }
	virtual Media_cell *media() { return nullptr; }
	virtual bool media_demo() { return false; }        /* is the welcome film there? */
};

enum class Key { CHAR, ENTER, BACKSPACE, DEL, LEFT, RIGHT, UP, DOWN, HOME, END, PGUP, PGDN, ESC, TAB };
struct Key_event { Key key; unsigned cp; bool ctrl, shift; bool repeat = false; /* a held key */ };

struct Fonts { Scene::Font reg, med, semi; void const *reg_data = nullptr, *semi_data = nullptr; };

/* ---- colours ---- */
namespace Col {
	static constexpr Rgba bg     { 13, 15, 19, 1 },  panel  { 24, 26, 31, 1 },   raised { 36, 38, 44, 1 },
	                      line   { 66, 60, 54, 1 },  text   { 242, 238, 232, 1 }, dim   { 160, 164, 172, 1 },
	                      accent { 255, 140, 40, 1 }, light { 255, 201, 138, 1 }, deep  { 168, 74, 14, 1 },
	                      warn   { 255, 190, 110, 1 };
}

struct Rect { float x, y, w, h; bool in(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; } };

/* ---- drawing in units that scale with the Cell ---- */
struct Ui
{
	Canvas &c; Fonts &f; float s;    /* pixels per unit */
	float w, h;                      /* size in units */
	float mx, my;                    /* pointer in units */

	struct Hit { int id; Rect r; };
	enum { MAX_HITS = 400 };
	Hit *hits; int &num_hits;

	void hit(int id, Rect r) { if (num_hits < MAX_HITS) hits[num_hits++] = { id, r }; }

	void fill(Rect r, float rad, Rgba col)              { Scene::fill_rrect(c, r.x*s, r.y*s, r.w*s, r.h*s, rad*s, Scene::Solid { col }); }
	void grad(Rect r, float rad, Rgba a, Rgba b)        { Scene::fill_rrect(c, r.x*s, r.y*s, r.w*s, r.h*s, rad*s, Scene::VGrad { r.y*s, (r.y + r.h)*s, a, b }); }
	void stroke(Rect r, float rad, float t, Rgba col)   { Scene::stroke_rrect(c, r.x*s, r.y*s, r.w*s, r.h*s, rad*s, t*s, Scene::Solid { col }); }
	void line(float x0, float y0, float x1, float y1, float t, Rgba col) { Scene::line(c, x0*s, y0*s, x1*s, y1*s, t*s, col); }
	float width(Scene::Font &fo, float px, char const *t) { return Scene::text_width(fo, px*s, t)/s; }
	void text(Scene::Font &fo, float x, float y, float px, Rgba col, char const *t)   { Scene::draw_text(c, fo, x*s, y*s, px*s, col, t); }
	void textc(Scene::Font &fo, float x, float y, float px, Rgba col, char const *t)  { Scene::draw_text_center(c, fo, x*s, y*s, px*s, col, t); }
	void textr(Scene::Font &fo, float x, float y, float px, Rgba col, char const *t)  { Scene::draw_text_right(c, fo, x*s, y*s, px*s, col, t); }

	/* text cut off with ... at 'max' units */
	void textcut(Scene::Font &fo, float x, float y, float px, Rgba col, char const *t, float max)
	{
		if (width(fo, px, t) <= max) { text(fo, x, y, px, col, t); return; }
		Str<256> o; char const *p = t;
		while (*p) {
			char const *q = p; Scene::utf8_next(q);
			Str<256> n = o; n.add(p, size_t(q - p)); Str<256> e = n; e.add("\xe2\x80\xa6");
			if (width(fo, px, e.s) > max) break;
			o = n; p = q;
		}
		o.add("\xe2\x80\xa6"); text(fo, x, y, px, col, o.s);
	}

	enum Look { PLAIN, QUIET, PRIMARY, SELECTED };
	void button(int id, Rect r, char const *label, Look look = PLAIN, float px = 15)
	{
		bool const over = r.in(mx, my);
		float const rad = 9;
		switch (look) {
		case PRIMARY:  grad(r, rad, over ? Rgba { 255, 170, 84, 1 } : Rgba { 250, 146, 52, 1 }, Rgba { 184, 78, 14, 1 }); stroke(r, rad, 1.1f, Col::light); break;
		case SELECTED: grad(r, rad, Rgba { 74, 42, 20, 1 }, Rgba { 44, 26, 16, 1 }); stroke(r, rad, 1.3f, Col::accent); break;
		case QUIET:    if (over) fill(r, rad, Col::raised); break;
		default:       grad(r, rad, over ? Rgba { 58, 59, 66, 1 } : Rgba { 42, 44, 50, 1 }, over ? Rgba { 44, 45, 51, 1 } : Rgba { 29, 31, 36, 1 }); stroke(r, rad, 1, over ? Rgba { 150, 112, 74, 1 } : Col::line);
		}
		textc(look == PRIMARY || look == SELECTED ? f.semi : f.med, r.x + r.w/2, r.y + r.h/2 - px*0.62f, px, look == PRIMARY ? Rgba { 255, 250, 244, 1 } : Col::text, label);
		hit(id, r);
	}
};

struct Program
{
	Host &host;
	bool ctrl = false, shift = false;                  /* held while the mouse is clicked */
	Program(Host &h) : host(h) { }
	virtual ~Program() { }
	virtual char const *title() const = 0;
	virtual void draw(Ui &) = 0;
	virtual void key(Key_event) { }
	virtual void click(int /* id, -1 = none */, float, float) { }
	virtual void menu(int /* id */, float, float) { }  /* right mouse button */
	virtual void drag(float, float) { }
	virtual void release() { }
	virtual void pdf_answer(Hermos_pdf::Answer const &, size_t) { }
	virtual void wheel(int) { }
	virtual bool tick() { return false; }              /* true: draw again */
	virtual unsigned tick_ms() const { return 0; }     /* 0: no timer */
	virtual void close() { }
	/* a file the user opened in Files, as this program sees it: "Videos/Film.mp4". Checked against its own list */
	virtual void open_file(char const *) { }
};

} /* namespace App */

#endif /* _HERMOS_APP__KIT_H_ */
