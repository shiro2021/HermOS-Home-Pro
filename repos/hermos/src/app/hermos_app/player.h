/*
 * Lyra: films and music. Hermes made the first lyre, says the myth.
 *
 * The file is decoded by a Cell of its own (hermos_media). Lyra shows its pictures, plays its sound,
 * and does not trust its numbers.
 */
#ifndef _HERMOS_APP__PLAYER_H_
#define _HERMOS_APP__PLAYER_H_
#include "kit.h"

namespace App {

struct Player : Program
{
	using u32 = Hermos_media::u32; using s64 = Hermos_media::s64;
	enum { ID_TAB = 10, ID_PLAY = 20, ID_BACK, ID_AHEAD, ID_PREV, ID_NEXT, ID_SEEK, ID_VOL, ID_MUTE, ID_WIDE, ID_STAGE, ID_FILE = 1000, MAX_FILES = 500 };

	struct File { Str<224> path; bool film; };
	File *_file; Name *_names; int _files = 0, _top = 0, _now = -1; int _tab = 0;     /* 0 films, 1 music */
	Media_cell   *_m;
	bool  _open = false, _playing = false, _wide = false, _ended = false, _muted = false, _told = false;
	float _vol = 1.0f; int _drag = 0; float _seek_to = -1;
	Rect  _bar { 0, 0, 1, 1 }, _volume { 0, 0, 1, 1 }, _stage { 0, 0, 1, 1 };
	uint64_t _asked = 0, _moved = 0; float _lx = 0, _ly = 0; bool _controls = true;
	u32   _shown = ~0u; int _vw = 0, _vh = 0, _fitw = 0, _fith = 0; long _second = -1; s64 _length = 0;
	Str<200> _say; bool _warn = false;
	float _s = 1;

	Player(Host &h) : Program(h), _m(h.media())
	{ _file = (File *)h.alloc(sizeof(File)*MAX_FILES); _names = (Name *)h.alloc(sizeof(Name)*MAX_FILES); _scan(); if (!_films() && _files > _films()) _tab = 1; }

	char const *title() const override { return "Lyra"; }

	/* ---- files ---- */
	static int _kind(char const *n)      /* 1 film, 2 music */
	{
		size_t const l = len(n); size_t d = l; while (d && n[d - 1] != '.') d--; if (!d || l - d > 4) return 0;
		char e[8] { }; for (size_t i = d; i < l; i++) e[i - d] = char(n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]);
		for (char const *x : _film_ext) if (same(e, x)) return 1;
		for (char const *x : _music_ext) if (same(e, x)) return 2;
		return 0;
	}
	static constexpr char const *_film_ext[] = { "mp4", "mkv", "webm", "avi", "mov", "m4v", "ts", "mpg", "mpeg" };
	static constexpr char const *_music_ext[] = { "mp3", "flac", "ogg", "opus", "m4a", "aac", "wav", "oga" };

	int _films() const { int n = 0; for (int i = 0; i < _files; i++) n += _file[i].film; return n; }
	void _scan()
	{
		_files = 0; static char const *const dirs[] = { "Videos", "Music", "Downloads" };
		if (host.media_demo()) { _file[0].path = Str<224>("/welcome/Welcome to HermOS.mp4"); _file[0].film = true; _files = 1; }
		int const first = _files;
		for (char const *d : dirs) {
			unsigned const k = host.list(d, _names, unsigned(MAX_FILES - _files));
			for (unsigned i = 0; i < k && _files < MAX_FILES; i++) {
				int const t = _kind(_names[i].s); if (!t) continue;
				Str<224> p("/"); p.add(d).chr('/').add(_names[i].s);
				int j = _files++; while (j > first && _less(p.s, _file[j - 1].path.s)) { _file[j] = _file[j - 1]; j--; }
				_file[j].path = p; _file[j].film = t == 1;
			}
		}
	}
	static bool _less(char const *a, char const *b)
	{ auto lo = [] (char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int((unsigned char)c); }; while (*a && lo(*a) == lo(*b)) { a++; b++; } return lo(*a) < lo(*b); }
	static char const *_base(char const *p) { char const *n = p; for (; *p; p++) if (*p == '/') n = p + 1; return n; }

	/* ---- playing ---- */
	Hermos_media::Stream const *_stream() const
	{
		if (!_m || !_open) return nullptr;
		Hermos_media::Stream const *s = _m->stream(); Hermos_media::Control *c = _m->control();
		return s && c && s->magic == Hermos_media::STREAM_MAGIC && s->serial == c->serial ? s : nullptr;
	}

	/* how large the pictures have to be; the decoder follows from the next picture on, without a break in the sound */
	void _fit()
	{
		Hermos_media::Control *c = _m->control(); _fitw = int(_stage.w*_s); _fith = int(_stage.h*_s); if (_fitw < 64) _fitw = 640; if (_fith < 64) _fith = 360; if (!c) return;
		c->max_w = u32(_fitw < int(Hermos_media::MAX_W) ? _fitw : int(Hermos_media::MAX_W)); c->max_h = u32(_fith < int(Hermos_media::MAX_H) ? _fith : int(Hermos_media::MAX_H)); Hermos_media::publish();
	}

	/* a new run: another file, or another place */
	void _run(s64 at)
	{
		Hermos_media::Control *c = _m->control(); if (!c || _now < 0) return;
		_fit(); c->start_ms = at;
		c->used_pictures = 0; c->used_audio = 0; c->clock_ms = at;
		size_t i = 0; for (; _file[_now].path.s[i]; i++) c->path[i] = _file[_now].path.s[i]; c->path[i] = 0;
		c->magic = Hermos_media::CONTROL_MAGIC; Hermos_media::publish(); c->serial = c->serial + 1; Hermos_media::publish();
		_shown = ~0u; _ended = false; _told = false; _asked = host.ms(); _second = -1; _seek_to = -1; _m->notify();
	}
	void play(int i)
	{
		if (i < 0 || i >= _files) return;
		if (!_m || !_m->start()) { _note("Lyra cannot start its media Cell.", true); return; }
		_now = i; _open = _playing = true; _length = 0; _say.clear(); _run(0); _sound();
	}
	void open_file(char const *p) override
	{
		_scan_keep(); while (*p == '/') p++;      /* Files names it without the slash in front */
		for (int i = 0; i < _files; i++) if (same(_file[i].path.s + 1, p)) { _tab = _file[i].film ? 0 : 1; play(i); return; }
		_note("Lyra cannot find this file, or does not know its kind.", true);
	}
	void _sound() { if (_m) _m->sound(_playing && !_ended && _seek_to < 0, _muted ? 0 : _vol); }
	void _note(char const *t, bool w = false) { _say = Str<200>(t); _warn = w; }
	void _stop() { if (_m) { _m->sound(false, 0); _m->stop(); } _open = _playing = false; _now = -1; }
	void _toggle() { if (!_open) { for (int i = 0; i < _files; i++) if (_file[i].film == (_tab == 0)) { play(i); return; } return; } if (_ended) { _playing = true; _run(0); } else _playing = !_playing; _sound(); _moved = host.ms(); }
	void _jump(s64 to) { if (!_open) return; if (_length > 0 && to > _length - 500) to = _length - 500; if (to < 0) to = 0; _run(to); _sound(); _moved = host.ms(); }
	void _skip(int d) { if (_now < 0) return; for (int i = _now + d; i >= 0 && i < _files; i += d) if (_file[i].film == _file[_now].film) { play(i); return; } }

	/* true: something new to see */
	bool _advance()
	{
		using namespace Hermos_media;
		if (!_open) return false;
		Control *c = _m->control(); Stream const *s = _stream(); uint64_t const t = host.ms();
		if (!s) {
			if (t - _asked < 15000) return false;
			_stop(); _note("This file does not work: its Cell was closed.", true); return true;
		}
		u32 const st = s->status;
		if (st > ENDED) { char const *why = st == NO_FILE ? "This file cannot be read." : st == NO_DECODER ? "Lyra does not know the format of this file yet." : "This is not a film or a piece of music."; _stop(); _note(why, true); return true; }
		s64 const d = s->duration_ms; _length = d > 0 && d < (1ll << 40) ? d : 0;
		bool dirty = false; s64 const at = _m->position();

		/* the newest picture whose time has come; its slot stays ours until the next one */
		u32 const made = s->made_pictures; observe();
		u32 next = _shown == ~0u ? 0 : _shown + 1; u32 show = _shown;
		for (int i = 0; i < int(SLOTS) && next != made && made - next <= SLOTS; i++, next++) { s64 const pts = s->picture[next % SLOTS].pts_ms; if (show != ~0u && pts > at + 8) break; show = next; }
		if (show != _shown) { _shown = show; c->used_pictures = show; publish(); _m->notify(); dirty = true; }
		else if (_playing) _m->notify();
		if (long(at/1000) != _second) { _second = long(at/1000); dirty = true; }
		if (st == ENDED && !_ended && s->has_video == 1 && _shown != ~0u && _shown + 1 == made) { Str<128> l("lyra: played to the end, "); l.num(long(made)).add(" pictures shown, ").num(long(s->dropped)).add(" skipped, ").num(long((t - _asked)/1000)).add(" s for ").num(long(_length/1000)).add(" s, loudest sound ").num(_m->peak()).add(" %"); host.log(l.s); }
		if (st == ENDED && !_ended && s->made_audio == c->used_audio && (_shown == ~0u || _shown + 1 == made) && (s->has_video != 1 || at >= s->picture[_shown % SLOTS].pts_ms)) {
			_ended = true; dirty = true; _sound();
			if (!_file[_now].film) _skip(1);           /* music goes on with the next piece */
		}
		return dirty;
	}

	bool tick() override
	{
		if (_playing && !_ended && _open && !_told && host.ms() - _asked > 12000) { _told = true; Str<96> l("lyra: the first 12 s: the store of sound ran empty "); l.num(_m->gaps()).add(" times, its sender was late ").num(_m->late()).add(" times"); host.log(l.s); }
		bool const d = _advance(); bool const c = !_wide || !_playing || _ended || host.ms() - _moved < 2800;
		if (c != _controls) { _controls = c; return true; }
		if (_open && !_drag && _shown != ~0u && (_absi(int(_stage.w*_s) - _fitw) > 2 || _absi(int(_stage.h*_s) - _fith) > 2) && host.ms() - _asked > 700) { Hermos_media::Stream const *s = _stream(); _fit(); if (s && s->has_video == 1 && (!_playing || _ended)) { _jump(_m->position()); return true; } }
		return d;
	}
	static int _absi(int v) { return v < 0 ? -v : v; }
	unsigned tick_ms() const override { return _open ? 12 : 0; }

	/* ---- input ---- */
	void key(Key_event k) override
	{
		if (k.repeat && k.key != Key::UP && k.key != Key::DOWN) return;      /* held keys only change the volume */
		switch (k.key) {
		case Key::LEFT:  _jump(_m ? _m->position() - 10000 : 0); return;
		case Key::RIGHT: _jump(_m ? _m->position() + 10000 : 0); return;
		case Key::UP:    _set_vol(_vol + 0.05f); return;
		case Key::DOWN:  _set_vol(_vol - 0.05f); return;
		case Key::HOME:  _jump(0); return;
		case Key::PGUP:  _skip(-1); return;
		case Key::PGDN:  _skip(1); return;
		case Key::ESC:   _wide = false; return;
		case Key::ENTER: _toggle(); return;
		case Key::CHAR: switch (k.cp | 32) { case ' ': _toggle(); return; case 'f': _wide = !_wide; _moved = host.ms(); return; case 'm': _muted = !_muted; _sound(); return; } return;
		default: return;
		}
	}
	void _set_vol(float v) { _vol = v < 0 ? 0 : v > 1 ? 1 : v; _muted = false; _sound(); _moved = host.ms(); }
	void click(int id, float x, float y) override
	{
		_moved = host.ms();
		if (id == ID_TAB || id == ID_TAB + 1) { _tab = id - ID_TAB; _top = 0; _scan_keep(); return; }
		if (id >= ID_FILE) { _say.clear(); play(id - ID_FILE); return; }
		switch (id) {
		case ID_PLAY: case ID_STAGE: _toggle(); return;
		case ID_BACK: _jump(_m ? _m->position() - 10000 : 0); return;
		case ID_AHEAD: _jump(_m ? _m->position() + 10000 : 0); return;
		case ID_PREV: _skip(-1); return;
		case ID_NEXT: _skip(1); return;
		case ID_MUTE: _muted = !_muted; _sound(); return;
		case ID_WIDE: _wide = !_wide; return;
		case ID_SEEK: _drag = 1; drag(x, y); return;
		case ID_VOL:  _drag = 2; drag(x, y); return;
		default: return;
		}
	}
	/* look for new files, but keep the one that is playing */
	void _scan_keep() { Str<224> p; if (_now >= 0) p = _file[_now].path; _scan(); if (_now >= 0) { _now = -1; for (int i = 0; i < _files; i++) if (same(_file[i].path.s, p.s)) _now = i; if (_now < 0) _stop(); } }
	void drag(float x, float) override
	{
		_moved = host.ms();
		if (_drag == 1 && _length > 0) { float f = (x - _bar.x)/_bar.w; _seek_to = f < 0 ? 0 : f > 1 ? 1 : f; _sound(); }
		if (_drag == 2) _set_vol((x - _volume.x)/_volume.w);
	}
	void release() override { if (_drag == 1 && _seek_to >= 0) { float const f = _seek_to; _seek_to = -1; _jump(s64(double(f)*double(_length))); } _drag = 0; }
	void wheel(int d) override { if (_wide) _set_vol(_vol + float(d)*0.04f); else _top -= d*2; }

	/* ---- screen ---- */
	static Str<32> _clock(s64 ms) { Str<32> t; long s = long(ms/1000); if (s >= 3600) t.num(s/3600).chr(':').num(s/60 % 60, 2); else t.num(s/60); return t.chr(':').num(s % 60, 2); }

	void _picture(Ui &u, Rect r)
	{
		using namespace Hermos_media;
		Stream const *s = _stream(); if (!s || _shown == ~0u) return;
		u32 const slot = _shown % SLOTS; int const w = int(s->picture[slot].w), h = int(s->picture[slot].h);
		if (w < 1 || h < 1 || w > int(MAX_W) || h > int(MAX_H)) return;
		uint32_t const *px = (uint32_t const *)s->pixels(slot); Scene::Canvas &c = u.c;
		int const X0 = int(r.x*u.s + 0.5f), Y0 = int(r.y*u.s + 0.5f), W = int(r.w*u.s), H = int(r.h*u.s);
		float k = Scene::minf(float(W)/float(w), float(H)/float(h)); if (k > 0.985f && k < 1.03f) k = 1;
		int const dw = int(float(w)*k), dh = int(float(h)*k), dx = X0 + (W - dw)/2, dy = Y0 + (H - dh)/2;
		for (int y = 0; y < dh; y++) {
			int const Y = dy + y; if (Y < 0 || Y >= c.h || Y < Y0 || Y >= Y0 + H) continue;
			int const sy = k == 1 ? y : int((long long)y*h/dh); uint32_t const *row = px + size_t(sy)*size_t(w); uint32_t *to = c.px + size_t(Y)*size_t(c.w);
			if (k == 1 && dx >= 0 && dx + dw <= c.w) { for (int x = 0; x < dw; x++) to[dx + x] = row[x] & 0xffffff; continue; }
			for (int x = 0; x < dw; x++) { int const X = dx + x; if (X >= 0 && X < c.w) to[X] = row[(long long)x*w/dw] & 0xffffff; }
		}
	}

	void _lyre(Ui &u, float cx, float cy, float z, Rgba col)
	{
		float const k = z/100; auto l = [&] (float x0, float y0, float x1, float y1, float t) { u.line(cx + x0*k, cy + y0*k, cx + x1*k, cy + y1*k, t*k, col); };
		for (int m = -1; m <= 1; m += 2) { float const f = float(m), P[7][2] = { { 14, 20 }, { 40, 8 }, { 30, -14 }, { 25, -30 }, { 21, -46 }, { 36, -52 }, { 44, -40 } };
			for (int seg = 0; seg < 6; seg += 3) { float px = P[seg][0], py = P[seg][1]; for (int i = 1; i <= 14; i++) { float const t = float(i)/14, q = 1 - t, a = q*q*q, b = 3*q*q*t, d = 3*q*t*t, e = t*t*t, nx = a*P[seg][0] + b*P[seg + 1][0] + d*P[seg + 2][0] + e*P[seg + 3][0], ny = a*P[seg][1] + b*P[seg + 1][1] + d*P[seg + 2][1] + e*P[seg + 3][1]; l(f*px, py, f*nx, ny, 5.4f); px = nx; py = ny; } } }
		l(-22, -28, 22, -28, 5); for (float x = -9; x <= 9; x += 9) l(x, -25, x, 14, 1.6f);
		float const r = 19*k; u.fill({ cx - r, cy + 30*k - r, 2*r, 2*r }, r, col); float const i = 14*k; u.fill({ cx - i, cy + 30*k - i, 2*i, 2*i }, i, Rgba { 14, 10, 8, 1 }); for (int j = 0; j < 9; j++) { float const z0 = 11.0f*float(j)/9, t = 2.6f*(1 - float(j)/9); l(-z0, 30, z0, 30, t*0.8f); l(0, 30 - z0, 0, 30 + z0, t*0.8f); }
	}

	void draw(Ui &u) override
	{
		_s = u.s; if (u.mx >= 0 && (Scene::fabsf_(u.mx - _lx) > 1 || Scene::fabsf_(u.my - _ly) > 1)) { _lx = u.mx; _ly = u.my; _moved = host.ms(); _controls = true; }
		bool const list = !_wide && u.w > 640; float const m = _wide ? 0 : 16, lw = list ? 226 : 0, x = m + (list ? lw + 14 : 0), W = u.w - x - m, ch = 92;
		_stage = _wide ? Rect { 0, 0, u.w, u.h } : Rect { x, m, W, u.h - 2*m - ch };
		u.fill(_stage, _wide ? 0 : 10, Rgba { 5, 6, 8, 1 }); u.hit(ID_STAGE, _stage);
		Hermos_media::Stream const *s = _stream();
		if (s && s->has_video && _shown != ~0u) _picture(u, _stage);
		if (!s || s->has_video != 1) {
			float const cx = _stage.x + _stage.w/2, cy = _stage.y + _stage.h/2; bool const cover = s && s->has_video == 2 && _shown != ~0u;
			if (!cover) _lyre(u, cx, cy - 50, Scene::minf(170, _stage.h*0.42f), _open ? Col::accent : Rgba { 92, 70, 50, 1 });
			if (_say.n) u.textc(u.f.med, cx, cy + 60, 16, _warn ? Col::warn : Col::text, _say.s);
			else if (_open && !cover) {
				Str<128> t, a; if (s) { _copy(t, s->title); _copy(a, s->artist); } u.textc(u.f.semi, cx, cy + 52, 20, Col::text, t.n ? t.s : _base(_file[_now].path.s)); if (a.n) u.textc(u.f.reg, cx, cy + 82, 15, Col::dim, a.s);
				if (!s) u.textc(u.f.reg, cx, cy + 82, 14, Col::dim, "One moment...");
			} else if (!_open) { u.textc(u.f.semi, cx, cy + 52, 20, Col::text, "Lyra"); u.textc(u.f.reg, cx, cy + 82, 14, Col::dim, _files ? "Choose a film or a piece of music." : "Put films into the folder Videos and music into the folder Music."); }
		}
		if (_open && s && _ended && s->has_video == 1) u.textc(u.f.semi, _stage.x + _stage.w/2, _stage.y + _stage.h - (_wide ? 130 : 34), 14, Col::text, "The end. Press Play to watch it again.");

		if (list) _draw_list(u, { m, m, lw, u.h - 2*m });
		if (_wide && !_controls) return;
		float const cw = _wide ? Scene::minf(W - 40, 860) : W; Rect const p { _wide ? (u.w - cw)/2 : x, u.h - m - ch + (_wide ? -14 : 12), cw, ch - 12 };
		if (_wide) { u.fill(p, 12, Rgba { 13, 15, 19, 0.82f }); u.stroke(p, 12, 1, Col::line); }
		_draw_controls(u, _wide ? Rect { p.x + 14, p.y + 6, p.w - 28, p.h } : p);
	}
	template <size_t N> static void _copy(Str<N> &to, char const *from) { for (size_t i = 0; i < 120 && from[i]; i++) { char const c = from[i]; to.chr(c >= 0 && c < 32 ? ' ' : c); } }

	void _draw_controls(Ui &u, Rect p)
	{
		s64 const at = _m && _open ? _m->position() : 0; float const f = _seek_to >= 0 ? _seek_to : _length > 0 ? Scene::clampf(float(double(at)/double(_length)), 0, 1) : 0;
		Str<32> const a = _clock(_seek_to >= 0 ? s64(double(_seek_to)*double(_length)) : _ended ? _length : at), b = _clock(_length);
		u.text(u.f.med, p.x, p.y + 4, 13, Col::text, a.s); u.textr(u.f.med, p.x + p.w, p.y + 4, 13, Col::dim, _length ? b.s : "");
		_bar = { p.x + 58, p.y + 9, p.w - 116, 6 }; u.fill(_bar, 3, Rgba { 52, 52, 58, 1 }); if (f > 0) u.grad({ _bar.x, _bar.y, _bar.w*f, _bar.h }, 3, Col::light, Col::accent);
		if (_open) { u.fill({ _bar.x + _bar.w*f - 7, _bar.y - 4, 14, 14 }, 7, Col::light); u.hit(ID_SEEK, { _bar.x - 6, _bar.y - 9, _bar.w + 12, 24 }); }
		float const y = p.y + 32, h = 38; float x = p.x; auto put = [&] (int id, float w, char const *t, Ui::Look l = Ui::PLAIN) { u.button(id, { x, y, w, h }, t, l, 14); x += w + 8; };
		put(ID_PLAY, 84, _playing && !_ended && _open ? "Pause" : "Play", Ui::PRIMARY); put(ID_BACK, 52, "\xe2\x88\x92" "10"); put(ID_AHEAD, 52, "+10");
		if (p.w > 560) { put(ID_PREV, 74, "Previous"); put(ID_NEXT, 56, "Next"); }
		float const r = p.x + p.w; u.button(ID_WIDE, { r - 92, y, 92, h }, _wide ? "Small" : "Large", Ui::PLAIN, 14);
		_volume = { r - 92 - 14 - 96, y + 16, 96, 6 }; float const v = _muted ? 0 : _vol; u.fill(_volume, 3, Rgba { 52, 52, 58, 1 }); if (v > 0) u.fill({ _volume.x, _volume.y, _volume.w*v, 6 }, 3, Col::accent); u.fill({ _volume.x + _volume.w*v - 6, _volume.y - 3, 12, 12 }, 6, Col::light); u.hit(ID_VOL, { _volume.x - 6, y, _volume.w + 12, h });
		u.button(ID_MUTE, { _volume.x - 12 - 66, y, 66, h }, _muted ? "Muted" : "Sound", _muted ? Ui::SELECTED : Ui::QUIET, 13);
		if (host.media() && !host.media()->loudspeaker() && p.w > 700) u.textr(u.f.reg, _volume.x - 88, y + 12, 12, Col::dim, "no sound device");
	}

	void _draw_list(Ui &u, Rect p)
	{
		u.fill(p, 12, Col::panel); u.stroke(p, 12, 1, Col::line); float const w = (p.w - 26)/2;
		u.button(ID_TAB, { p.x + 10, p.y + 10, w, 34 }, "Videos", _tab ? Ui::PLAIN : Ui::SELECTED, 14); u.button(ID_TAB + 1, { p.x + 16 + w, p.y + 10, w, 34 }, "Music", _tab ? Ui::SELECTED : Ui::PLAIN, 14);
		int n = 0; for (int i = 0; i < _files; i++) n += _file[i].film == (_tab == 0); int const vis = int((p.h - 64)/50);
		if (_top > n - vis) _top = n - vis;
		if (_top < 0) _top = 0;
		if (!n) { u.text(u.f.reg, p.x + 16, p.y + 60, 13, Col::dim, _tab ? "No music in the folders" : "No films in the folders"); u.text(u.f.reg, p.x + 16, p.y + 78, 13, Col::dim, _tab ? "Music and Downloads." : "Videos and Downloads."); }
		float y = p.y + 54; int k = 0;
		for (int i = 0; i < _files; i++) {
			if (_file[i].film != (_tab == 0)) continue;
			if (k++ < _top) continue;
			if (k > _top + vis) break;
			Rect const r { p.x + 8, y, p.w - 16, 46 }; bool const on = i == _now;
			if (on) { u.fill(r, 8, Rgba { 60, 36, 20, 1 }); u.stroke(r, 8, 1.2f, Col::accent); } else if (r.in(u.mx, u.my)) u.fill(r, 8, Col::raised);
			char const *b = _base(_file[i].path.s); Str<224> t(b); while (t.n && t.s[t.n - 1] != '.') t.n--; if (t.n > 1) t.s[--t.n] = 0; Str<64> d; for (char const *q = _file[i].path.s + 1; *q && *q != '/'; q++) d.chr(*q);
			u.textcut(u.f.med, r.x + 10, r.y + 6, 14, Col::text, t.s, r.w - 20); u.text(u.f.reg, r.x + 10, r.y + 26, 11.5f, Col::dim, same(d.s, "welcome") ? "Part of HermOS" : d.s); u.hit(ID_FILE + i, r); y += 50;
		}
	}
	void close() override { }
};

} /* namespace App */
#endif
