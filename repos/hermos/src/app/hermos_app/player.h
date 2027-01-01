/*
 * Lira: films and music. Hermes made the first lyre, says the myth.
 *
 * The file is decoded by a Cell of its own (hermos_media). Lira shows its pictures, plays its sound,
 * and does not trust its numbers.
 */
#ifndef _HERMOS_APP__PLAYER_H_
#define _HERMOS_APP__PLAYER_H_
#include "kit.h"
#include "subtitles.h"
#include "lyre.h"

namespace App {

struct Player : Program
{
	using u32 = Hermos_media::u32; using s64 = Hermos_media::s64;
	enum { ID_TAB = 10, ID_PLAY = 20, ID_BACK, ID_AHEAD, ID_PREV, ID_NEXT, ID_SEEK, ID_VOL, ID_MUTE, ID_STAGE, ID_SHUFFLE, ID_REPEAT, ID_SUBS, ID_LIB, ID_SEARCH, ID_CLEAR, ID_GO, ID_MORE, ID_KEEP, ID_WFILM, ID_WMUSIC, ID_HIT = 500, ID_FILE = 1000, ID_LIST = 2000, MAX_FILES = 500 };

	struct File { Str<224> path; bool film; int mine; long seen; };     /* mine: place in the own list, 0 none; seen: where the film was stopped, in ms */
	File *_file; Name *_names; int _files = 0, _now = -1; int _tab = 0;     /* 0 films, 1 music, 2 the own list, 3 online */
	int _ctx = 0, _repeat = 0; bool _shuffle = false, _subs_on = true; int _listed = 0; unsigned _dice = 1;      /* _ctx: the list the playing file was chosen from; _repeat: 0 off, 1 all, 2 this one */
	Subtitles _subs { }; uint64_t _kept = 0, _hint = 0; bool _changed = false;
	Media_cell   *_m;
	bool  _open = false, _playing = false, _ended = false, _muted = false, _told = false;
	float _vol = 1.0f; int _drag = 0; float _seek_to = -1;
	Rect  _bar { 0, 0, 1, 1 }, _volume { 0, 0, 1, 1 }, _stage { 0, 0, 1, 1 };
	uint64_t _asked = 0, _moved = 0; float _lx = 0, _ly = 0; bool _controls = true;
	u32   _shown = ~0u; int _vw = 0, _vh = 0, _fitw = 0, _fith = 0; long _second = -1; s64 _length = 0;
	Str<200> _say; bool _warn = false;
	float _s = 1;

	Player(Host &h) : Program(h), _m(h.media())
	{ _file = (File *)h.alloc(sizeof(File)*(MAX_FILES + 1)); _names = (Name *)h.alloc(sizeof(Name)*MAX_FILES); _scan(); _load(); if (!_films() && _files > _films()) _tab = 1; }

	char const *title() const override { return "Lira"; }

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
		if (host.media_demo()) { _file[0].path = Str<224>("/welcome/Welcome to HermOS.mp4"); _file[0].film = true; _file[0].mine = 0; _file[0].seen = 0; _files = 1; }
		int const first = _files;
		for (char const *d : dirs) {
			unsigned const k = host.list(d, _names, unsigned(MAX_FILES - _files));
			for (unsigned i = 0; i < k && _files < MAX_FILES; i++) {
				int const t = _kind(_names[i].s); if (!t) continue;
				Str<224> p("/"); p.add(d).chr('/').add(_names[i].s);
				int j = _files++; while (j > first && _less(p.s, _file[j - 1].path.s)) { _file[j] = _file[j - 1]; j--; }
				_file[j].path = p; _file[j].film = t == 1; _file[j].mine = 0; _file[j].seen = 0;
			}
		}
	}
	static bool _less(char const *a, char const *b)
	{ auto lo = [] (char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int((unsigned char)c); }; while (*a && lo(*a) == lo(*b)) { a++; b++; } return lo(*a) < lo(*b); }
	static char const *_base(char const *p) { char const *n = p; for (; *p; p++) if (*p == '/') n = p + 1; return n; }

	/* ---- what Lira remembers: the own list, where films were stopped, the choices. A small text file ---- */
	static constexpr char const *STORE = "Music/.lyra"; enum { STORE_MAX = 96*1024 }; char *_text = nullptr;
	int _find(char const *p) const { for (int i = 0; i < _files; i++) if (same(_file[i].path.s, p)) return i; return -1; }
	void _load()
	{
		if (!_text) _text = (char *)host.alloc(STORE_MAX + 1); size_t n = 0; _listed = 0;
		if (!_text || !host.read(STORE, _text, STORE_MAX, n)) return;
		_text[n] = 0;
		for (char *p = _text; *p; ) {
			char *e = p; while (*e && *e != '\n') e++; char const end = *e; *e = 0; char *t = p + 1; long v = 0; while (*t == ' ') t++;
			if (*p == 'M') { int const i = _find(t); if (i >= 0 && !_file[i].mine) _file[i].mine = ++_listed; }
			else if (*p >= 'A' && *p <= 'Z') { while (*t >= '0' && *t <= '9') { if (v < 1000000000) v = v*10 + (*t - '0'); t++; } if (*t == ' ') t++;
				switch (*p) { case 'F': { int const i = _find(t); if (i >= 0) _file[i].seen = v; break; } case 'S': _shuffle = v; break; case 'R': _repeat = v > 2 ? 0 : int(v); break; case 'U': _subs_on = v; break; case 'V': _vol = float(v > 100 ? 100 : v)/100; break; } }
			p = end ? e + 1 : e;
		}
	}
	void _save()
	{
		_changed = false; _kept = host.ms(); if (!_text) return; size_t n = 0;
		auto line = [&] (char k, long v, char const *t) { Str<280> l; l.chr(k).chr(' '); if (v >= 0) l.num(v); if (t) { if (v >= 0) l.chr(' '); l.add(t); } l.chr('\n'); if (n + l.n < STORE_MAX) for (size_t i = 0; i < l.n; i++) _text[n++] = l.s[i]; };
		line('S', _shuffle, nullptr); line('R', _repeat, nullptr); line('U', _subs_on, nullptr); line('V', long(_vol*100 + 0.5f), nullptr);
		for (int m = 1; m <= _listed; m++) for (int i = 0; i < _files; i++) if (_file[i].mine == m) line('M', -1, _file[i].path.s);
		for (int i = 0; i < _files; i++) if (_file[i].seen > 0) line('F', _file[i].seen, _file[i].path.s);
		(void)host.write(STORE, _text, n);
	}
	/* where the film is now; near its end it counts as seen */
	void _remember()
	{
		if (_now < 0 || _now == WEB || !_file[_now].film || !_open || !_m || _length < 180000) return;
		long const at = long(_m->position()); long const v = _ended || at < 20000 || at > long(_length) - (_length > 1200000 ? 120000 : 20000) ? 0 : at;
		if (v != _file[_now].seen) { _file[_now].seen = v; _changed = true; if (v) _photograph(); }
	}
	void _mine(int i)
	{
		if (int const m = _file[i].mine) { _file[i].mine = 0; for (int j = 0; j < _files; j++) if (_file[j].mine > m) _file[j].mine--; _listed--; }
		else _file[i].mine = ++_listed;
		_save();
	}
	void _find_subs()
	{
		_subs.count = 0; if (_now < 0 || _now == WEB || !_file[_now].film) return;
		Str<224> b = _file[_now].path; while (b.n && b.s[b.n - 1] != '.') b.n--; if (!b.n) return;
		static char const *const ends[] = { "srt", "SRT", "bg.srt", "de.srt", "en.srt", "ru.srt", "bul.srt", "ger.srt", "eng.srt", "rus.srt" };
		for (char const *x : ends) { Str<240> p; p.add(b.s, b.n).add(x); if (_subs.load(host, p.s + (p.s[0] == '/'))) { Str<80> l("lyra: subtitles, "); l.num(_subs.count).add(" texts"); host.log(l.s); return; } }
	}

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
		c->used_pictures = 0; c->used_audio = 0; c->clock_ms = at; c->growing = _now == WEB && _wload == 2; c->size = _now == WEB ? _wsize : 0;
		size_t i = 0; for (; _file[_now].path.s[i]; i++) c->path[i] = _file[_now].path.s[i]; c->path[i] = 0;
		c->magic = Hermos_media::CONTROL_MAGIC; Hermos_media::publish(); c->serial = c->serial + 1; Hermos_media::publish();
		_shown = ~0u; _ended = false; _told = false; _asked = host.ms(); _second = -1; _seek_to = -1; _m->notify();
	}
	void play(int i)
	{
		if (i < 0 || (i >= _files && i != WEB)) return;
		if (!_m || !_m->start()) { _note("Lira cannot start its media Cell.", true); return; }
		_remember(); _now = i; _open = _playing = true; _length = 0; _say.clear(); _find_subs();
		long const from = _file[i].film ? _file[i].seen : 0; _run(from); _sound(); _hint = from ? host.ms() : 0;
	}
	/* chosen in a list: that list goes on afterwards */
	void _choose(int i) { if (_open && i == _now) { _lib = false; if (!_playing || _ended) _toggle(); return; } _ctx = _tab; play(i); if (_open && _file[i].film) _lib = false; }
	void open_file(char const *p) override
	{
		_scan_keep(); while (*p == '/') p++;      /* Files names it without the slash in front */
		for (int i = 0; i < _files; i++) if (same(_file[i].path.s + 1, p)) { _tab = _file[i].film ? 0 : 1; _choose(i); return; }
		_note("Lira cannot find this file, or does not know its kind.", true);
	}
	void _sound() { if (_m) _m->sound(_playing && !_ended && _seek_to < 0, _muted ? 0 : _vol); }
	void _note(char const *t, bool w = false) { _say = Str<200>(t); _warn = w; }
	void _stop() { _remember(); if (_changed) _save(); if (_m) { _m->sound(false, 0); _m->stop(); } _open = _playing = false; _now = -1; _lib = true; }
	void _toggle() { if (!_open) { int const i = _step(-1, 1, _tab); if (i >= 0) _choose(i); return; } if (_ended) { _playing = true; _run(0); } else _playing = !_playing; _sound(); _moved = host.ms(); if (!_playing) { _remember(); if (_changed) _save(); } }
	void _jump(s64 to) { if (!_open) return; if (_length > 0 && to > _length - 500) to = _length - 500; if (_now == WEB && _wload == 2 && _wsize > 0 && _length > 0) { s64 const there = s64(double(_length)*double(_whave)/double(_wsize)) - 4000; if (to > there) to = there; } if (to < 0) to = 0; _run(to); _sound(); _moved = host.ms(); }
	bool _in(int i, int tab) const { return tab == 3 ? false : tab == 2 ? _file[i].mine > 0 : _file[i].film == (tab == 0); }
	/* the neighbour of 'from' in a list, -1: there is none; from -1: the first or last one */
	int _step(int from, int d, int tab) const
	{
		if (tab == 2) { int const m = from < 0 ? (d > 0 ? 1 : _listed) : _file[from].mine + d; if (from >= 0 && !_file[from].mine) return -1; for (int i = 0; i < _files; i++) if (m > 0 && _file[i].mine == m) return i; return -1; }
		for (int i = from < 0 ? (d > 0 ? 0 : _files - 1) : from + d; i >= 0 && i < _files; i += d) if (_in(i, tab)) return i;
		return -1;
	}
	void _skip(int d, bool by_itself = false)
	{
		if (_now < 0) return;
		if (_now == WEB && !(by_itself && _repeat == 2)) { if (_wplaying >= 0 && (!by_itself || !_file[WEB].film)) { int const n = _wplaying + d; if (n >= 0 && n < _hits) _web_play(n); } return; }
		if (by_itself && _repeat == 2) { _file[_now].seen = 0; play(_now); return; }
		if (_shuffle && d > 0) {
			int n = 0; for (int i = 0; i < _files; i++) n += _in(i, _ctx) && i != _now;
			if (n) { _dice = _dice*1103515245u + 12345u + unsigned(host.ms()); int k = int((_dice >> 8) % unsigned(n)); for (int i = 0; i < _files; i++) if (_in(i, _ctx) && i != _now && !k--) { play(i); return; } }
		}
		int i = _step(_now, d, _ctx); if (i < 0 && (_repeat == 1 || _shuffle)) i = _step(-1, d, _ctx);
		if (i >= 0) play(i);
	}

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
		if (st > ENDED) { char const *why = st == NO_FILE ? "This file cannot be read." : st == NO_DECODER ? "Lira does not know the format of this file yet." : "This is not a film or a piece of music."; _stop(); _note(why, true); return true; }
		s64 const d = s->duration_ms; _length = d > 0 && d < (1ll << 40) ? d : _now == WEB ? s64(_web.sec)*1000 : 0;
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
			_file[_now].seen = 0; _changed = true;
			if (!_file[_now].film || _ctx == 2 || _repeat == 2) _skip(1, true);      /* music and the own list go on by themselves */
		}
		return dirty;
	}

	bool tick() override { bool const w = _web_tick(); return _tick() || w; }
	bool _tick()
	{
		if (_playing && !_ended && _open && !_told && host.ms() - _asked > 12000) { _told = true; Str<96> l("lyra: the first 12 s: the store of sound ran empty "); l.num(_m->gaps()).add(" times, its sender was late ").num(_m->late()).add(" times"); host.log(l.s); }
		if (_open && _playing && host.ms() - _kept > 30000) { _kept = host.ms(); _remember(); if (_changed) _save(); }
		if (_hint && host.ms() - _hint > 7000) { _hint = 0; return true; }
		bool const d = _advance(); bool const film = _open && _stream() && _stream()->has_video == 1, c = !film || !_playing || _ended || _drag || host.ms() - _moved < 2800; bool const strings = _open && !film && _listen();
		if (c != _controls) { _controls = c; return true; }
		if (_open && !_lib && !_drag && _shown != ~0u && (_absi(int(_stage.w*_s) - _fitw) > 2 || _absi(int(_stage.h*_s) - _fith) > 2) && host.ms() - _asked > 700) { Hermos_media::Stream const *s = _stream(); _fit(); if (s && s->has_video == 1 && (!_playing || _ended)) { _jump(_m->position()); return true; } }
		return d || strings;
	}
	static int _absi(int v) { return v < 0 ? -v : v; }
	unsigned tick_ms() const override { return _open ? 12 : _web_ms(); }

	/* ---- input ---- */
	void key(Key_event k) override
	{
		if (_typing && _lib) {
			switch (k.key) {
			case Key::ENTER: if (!_q.n) return; click(ID_GO, 0, 0); return;
			case Key::BACKSPACE: if (k.ctrl) _q.clear(); else while (_q.n) { unsigned char const c = (unsigned char)_q.s[--_q.n]; _q.s[_q.n] = 0; if ((c & 0xc0) != 0x80) break; } _scroll = _tab == 3 ? _scroll : 0; return;
			case Key::ESC: if (_q.n) _q.clear(); else _typing = false; return;
			case Key::CHAR: if (k.ctrl || (k.cp == ' ' && !_q.n)) return; if (_q.n < 100) { char b[8] { }; utf8_put(k.cp, b); _q.add(b); } if (_tab != 3) _scroll = 0; return;
			default: return;
			}
		}
		if (_lib && k.key == Key::CHAR && (k.cp == '/' || (k.ctrl && k.cp == 'f'))) { _typing = true; return; }
		if (k.repeat && k.key != Key::UP && k.key != Key::DOWN) return;      /* held keys only change the volume */
		switch (k.key) {
		case Key::LEFT:  _jump(_m ? _m->position() - 10000 : 0); return;
		case Key::RIGHT: _jump(_m ? _m->position() + 10000 : 0); return;
		case Key::UP:    _set_vol(_vol + 0.05f); return;
		case Key::DOWN:  _set_vol(_vol - 0.05f); return;
		case Key::HOME:  _jump(0); return;
		case Key::PGUP:  _skip(-1); return;
		case Key::PGDN:  _skip(1); return;
		case Key::ESC:   _lib = _open ? !_lib : true; return;
		case Key::ENTER: _toggle(); return;
		case Key::CHAR: switch (k.cp | 32) { case ' ': _toggle(); return; case 'f': case 'l': if (_open) _lib = !_lib; _moved = host.ms(); return; case 'm': _muted = !_muted; _sound(); return; case 's': _shuffle = !_shuffle; _save(); return; case 'r': _repeat = (_repeat + 1) % 3; _save(); return; case 'c': case 'u': _subs_on = !_subs_on; _save(); return; } return;
		default: return;
		}
	}
	void _set_vol(float v) { _vol = v < 0 ? 0 : v > 1 ? 1 : v; _muted = false; _sound(); _moved = host.ms(); }
	void click(int id, float x, float y) override
	{
		_moved = host.ms();
		_typing = id == ID_SEARCH || (id == ID_CLEAR && _lib);
		if (id >= ID_HIT && id < ID_HIT + _hits) { _web_play(id - ID_HIT); return; }
		if (id >= ID_TAB && id <= ID_TAB + 3) { _tab = id - ID_TAB; _scroll = 0; _scan_keep(); return; }
		if (id >= ID_LIST && id < ID_LIST + _files) { _mine(id - ID_LIST); return; }
		if (id >= ID_FILE && id < ID_FILE + _files) { _say.clear(); _choose(id - ID_FILE); return; }
		switch (id) {
		case ID_CLEAR: _q.clear(); _scroll = 0; return;
		case ID_GO:    if (_tab == 1) _wmusic = true; else if (_tab == 0) _wmusic = false; _web_search(0); return;
		case ID_MORE:  _web_search(_page + 1); return;
		case ID_KEEP:  _web_keep(); return;
		case ID_WFILM: case ID_WMUSIC: if (_wmusic != (id == ID_WMUSIC)) { _wmusic = id == ID_WMUSIC; if (!_q.n) _q = _sought; _hits = 0; _wsay.clear(); _web_search(0); } return;
		case ID_STAGE: if (_lib) { _lib = false; return; } _toggle(); return;
		case ID_PLAY: _toggle(); return;
		case ID_LIB: _lib = true; _remember(); return;
		case ID_BACK: _jump(_m ? _m->position() - 10000 : 0); return;
		case ID_AHEAD: _jump(_m ? _m->position() + 10000 : 0); return;
		case ID_PREV: _skip(-1); return;
		case ID_NEXT: _skip(1); return;
		case ID_MUTE: _muted = !_muted; _sound(); return;
		case ID_SHUFFLE: _shuffle = !_shuffle; _save(); return;
		case ID_REPEAT: _repeat = (_repeat + 1) % 3; _save(); return;
		case ID_SUBS: _subs_on = !_subs_on; _save(); return;
		case ID_SEEK: _drag = 1; drag(x, y); return;
		case ID_VOL:  _drag = 2; drag(x, y); return;
		default: return;
		}
	}
	/* look for new files, but keep the one that is playing */
	void _scan_keep() { Str<224> p; if (_now >= 0) p = _file[_now].path; _remember(); _save(); _scan(); _load(); if (_now >= 0 && _now != WEB) { _now = -1; for (int i = 0; i < _files; i++) if (same(_file[i].path.s, p.s)) _now = i; if (_now < 0) _stop(); } }
	void drag(float x, float) override
	{
		_moved = host.ms();
		if (_drag == 1 && _length > 0) { float f = (x - _bar.x)/_bar.w; _seek_to = f < 0 ? 0 : f > 1 ? 1 : f; _sound(); }
		if (_drag == 2) _set_vol((x - _volume.x)/_volume.w);
	}
	void release() override { if (_drag == 2) _changed = true; if (_drag == 1 && _seek_to >= 0) { float const f = _seek_to; _seek_to = -1; _jump(s64(double(f)*double(_length))); } _drag = 0; }
	void wheel(int d) override { if (_open && !_lib) _set_vol(_vol + float(d)*0.04f); else { _scroll -= float(d)*58; if (_scroll < 0) _scroll = 0; } }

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

	/* ---- small signs, all drawn ---- */
	enum Sign { S_PLAY, S_PAUSE, S_PREV, S_NEXT, S_BACK10, S_AHEAD10, S_SHUFFLE, S_REPEAT, S_SUBS, S_SOUND, S_MUTE, S_LIBRARY, S_PLUS, S_MINUS, S_SEARCH, S_CROSS, S_KEEP, S_DONE };
	static void _shape(Ui &u, Rgba c, float ax, float ay, float bx, float by, float cx, float cy)
	{ Scene::Poly p; p.add(ax*u.s, ay*u.s); p.add(bx*u.s, by*u.s); p.add(cx*u.s, cy*u.s); p.finish(); Scene::fill_poly(u.c, p, Scene::Solid { c }); }
	void _sign(Ui &u, Sign g, float x, float y, float z, Rgba c)      /* centre, size */
	{
		float const k = z/20; auto l = [&] (float a, float b, float d, float e, float t = 1.8f) { u.line(x + a*k, y + b*k, x + d*k, y + e*k, t*k, c); };
		auto tri = [&] (float a, float b, float d, float e, float f, float h) { _shape(u, c, x + a*k, y + b*k, x + d*k, y + e*k, x + f*k, y + h*k); };
		switch (g) {
		case S_PLAY:  tri(-5, -8, 9, 0, -5, 8); break;
		case S_PAUSE: u.fill({ x - 7*k, y - 8*k, 5*k, 16*k }, 1.4f*k, c); u.fill({ x + 2*k, y - 8*k, 5*k, 16*k }, 1.4f*k, c); break;
		case S_PREV:  tri(7, -7, -4, 0, 7, 7); u.fill({ x - 7.5f*k, y - 7*k, 2.6f*k, 14*k }, 1*k, c); break;
		case S_NEXT:  tri(-7, -7, 4, 0, -7, 7); u.fill({ x + 5*k, y - 7*k, 2.6f*k, 14*k }, 1*k, c); break;
		case S_BACK10: case S_AHEAD10: {
			float const f = g == S_BACK10 ? 1.0f : -1.0f; float px = 0, py = 0;
			for (int i = 0; i <= 18; i++) { float const a = -1.35f + float(i)*0.29f, nx = Scene::cosf_(a)*9*f, ny = Scene::sinf_(a)*9; if (i) l(px, py, nx, ny, 1.7f); px = nx; py = ny; }
			l(2*f, -9, 5.5f*f, -12); l(2*f, -9, 5.5f*f, -5.5f); u.textc(u.f.semi, x, y - 6.2f*k, 9.5f*k, c, "10"); break; }
		case S_SHUFFLE: l(-9, -5, -5, -5); l(-5, -5, 4, 6); l(4, 6, 9, 6); l(-9, 6, -5, 6); l(-5, 6, 4, -5); l(4, -5, 9, -5); for (int o = 0; o < 2; o++) { float const e = o ? 6.0f : -5.0f; l(6.4f, e - 2.8f, 9, e); l(6.4f, e + 2.8f, 9, e); } break;
		case S_REPEAT: l(-9, 0, -9, -3); l(-9, -3, -6, -6); l(-6, -6, 9, -6); l(6, -9, 9, -6); l(6, -3, 9, -6); l(9, 1, 9, 4); l(9, 4, 6, 7); l(6, 7, -9, 7); l(-6, 4, -9, 7); l(-6, 10, -9, 7); if (_repeat == 2) u.textc(u.f.semi, x, y - 5*k, 9*k, c, "1"); break;
		case S_SUBS:  u.stroke({ x - 10*k, y - 7.5f*k, 20*k, 15*k }, 3.4f*k, 1.6f*k, c); l(-6, -0.5f, 0, -0.5f); l(3, -0.5f, 6, -0.5f); l(-6, 3.5f, -3, 3.5f); l(0, 3.5f, 6, 3.5f); break;
		case S_SOUND: case S_MUTE: u.fill({ x - 9*k, y - 3*k, 5*k, 6*k }, 1*k, c); tri(-7, 0, 0, -7.5f, 0, 7.5f);
			if (g == S_MUTE) { l(4, -3.4f, 10, 3.4f); l(10, -3.4f, 4, 3.4f); } else for (int w = 0; w < 2; w++) { float const rr = 4.0f + 4.0f*float(w); float px = 0, py = 0; for (int i = 0; i <= 8; i++) { float const a = -0.8f + 0.2f*float(i), nx = 0.6f + Scene::cosf_(a)*rr, ny = Scene::sinf_(a)*rr; if (i) l(px, py, nx, ny, 1.6f); px = nx; py = ny; } }
			break;
		case S_LIBRARY: l(3.5f, -7, -3.5f, 0, 2); l(-3.5f, 0, 3.5f, 7, 2); break;
		case S_PLUS: l(0, -6, 0, 6); l(-6, 0, 6, 0); break;
		case S_MINUS: l(-6, 0, 6, 0); break;
		case S_SEARCH: u.stroke({ x - 8*k, y - 8*k, 12.5f*k, 12.5f*k }, 6.25f*k, 2*k, c); l(3.4f, 3.4f, 8.5f, 8.5f, 2.3f); break;
		case S_CROSS: l(-6, -6, 6, 6); l(-6, 6, 6, -6); break;
		case S_KEEP: l(0, -9, 0, 3.5f, 2); l(-5, -1.5f, 0, 3.5f, 2); l(5, -1.5f, 0, 3.5f, 2); l(-7.5f, 8, 7.5f, 8, 2); break;
		case S_DONE: l(-7, 0, -2, 5.5f, 2.2f); l(-2, 5.5f, 7.5f, -6, 2.2f); break;
		}
	}
	/* a round button without a frame */
	void _touch(Ui &u, int id, Sign g, float x, float y, float z, bool on = false, float reach = 21)
	{
		Rect const q { x - reach, y - reach, 2*reach, 2*reach }; bool const over = q.in(u.mx, u.my);
		if (over) u.fill(q, reach, Rgba { 255, 255, 255, 0.10f });
		_sign(u, g, x, y, z, on ? Col::accent : over ? Rgba { 255, 255, 255, 1 } : Rgba { 214, 217, 224, 1 }); if (on) u.fill({ x - 2, y + z*0.5f + 5, 4, 4 }, 2, Col::accent); u.hit(id, q);
	}

	/* ---- the music, seen: seven strings of the lyre, each moves with its own part of the sound ---- */
	enum { STRINGS = 7 }; float _amp[STRINGS] { }, _loud = 0; uint64_t _heard = 0;
	bool _listen()
	{
		using namespace Hermos_media;
		uint64_t const t = host.ms(); if (t - _heard < 33) return false;
		_heard = t; float e[STRINGS] { }, sum = 0; Stream const *s = _stream();
		if (s && _playing && !_ended) {
			enum { N = 960 }; static float const hz[STRINGS] = { 70, 150, 320, 680, 1400, 3000, 6400 }; u32 const at = _m->control()->used_audio; float v[N]; 
			for (u32 i = 0; i < N; i++) { u32 const k = (at + i) % AUDIO_FRAMES; float a = s->audio[k*2] + s->audio[k*2 + 1]; if (!(a > -4 && a < 4)) a = 0; float const w = 0.5f - 0.5f*Scene::cosf_(6.2831853f*float(i)/float(N)); v[i] = a*0.5f*w; sum += v[i]*v[i]; }
			for (int b = 0; b < STRINGS; b++) { float const c = 2*Scene::cosf_(6.2831853f*hz[b]/float(RATE)); float p = 0, q = 0; for (float x : v) { float const n = x + c*p - q; q = p; p = n; } float const m = p*p + q*q - c*p*q; e[b] = Scene::minf(1, Scene::sqrtf_(m > 0 ? m : 0)*4/float(N)*(1.6f + float(b)*0.9f)); }
			sum = Scene::minf(1, Scene::sqrtf_(sum/float(N))*2.6f);
		}
		float before = _loud; bool moves = false;
		for (int b = 0; b < STRINGS; b++) { float const w = e[b] > _amp[b] ? e[b] : _amp[b]*0.86f; moves |= w > 0.004f; _amp[b] = w > 0.004f ? w : 0; }
		_loud = sum > _loud ? sum : _loud*0.9f; if (_loud < 0.004f) _loud = 0;
		return moves || before > 0;
	}
	Lyre _metal { }, _mark { };
	void _harp(Ui &u, float cx, float cy, float z)
	{
		float const k = z/100, ph = float(host.ms() % 100000)*0.001f;
		{ float const q = (125 + _loud*30)*k*u.s, X = cx*u.s, Y = cy*u.s, a = 0.15f + _loud*0.22f; Scene::fill_rrect(u.c, X - q, Y - q, 2*q, 2*q, q, [=] (float x, float y) { float const d = 1 - Scene::sqrtf_((x - X)*(x - X) + (y - Y)*(y - Y))/q; return Rgba { 255, 138, 44, d > 0 ? a*d*d : 0 }; }); }
		_metal.draw(u.c, host, cx*u.s, cy*u.s, k*u.s, false);
		Lyre::strings(u.c, cx*u.s, cy*u.s, k*u.s, _amp, STRINGS, ph);
		_metal.draw(u.c, host, cx*u.s, cy*u.s, k*u.s, true);      /* the bowl lies over the ends of the strings */
		Lyre::star(u.c, cx*u.s, (cy + 42*k)*u.s, k*u.s, 0.85f + 0.75f*_loud, ph);
	}

	/* ---- a picture of the place where a film was stopped ---- */
	enum { TW = 288, TH = 162, THUMBS = 24 };
	struct Thumb { Str<224> path; uint32_t *px; int w, h; bool tried; uint64_t used; } _thumb[THUMBS] { };
	static Str<64> _thumb_file(char const *p) { u32 a = 2166136261u, b = 5381; for (; *p; p++) { a = (a ^ (unsigned char)*p)*16777619u; b = b*33 + (unsigned char)*p; } Str<64> f("Videos/.lyra-"); f.num(long(a)).chr('-').num(long(b)); return f; }
	Thumb *_thumb_of(char const *p, bool make)
	{
		Thumb *old = &_thumb[0]; for (Thumb &t : _thumb) { if (t.path.n && same(t.path.s, p)) { t.used = host.ms(); return &t; } if (t.used < old->used) old = &t; }
		Thumb &t = *old; if (!t.px) t.px = (uint32_t *)host.alloc(size_t(TW)*TH*4 + 8); if (!t.px) return nullptr;
		t.path = Str<224>(p); t.used = host.ms(); t.w = t.h = 0; size_t n = 0;
		if (!make && host.read(_thumb_file(p).s, (char *)t.px, size_t(TW)*TH*4 + 8, n) && n > 8) { int const w = int(t.px[0]), h = int(t.px[1]); if (w > 0 && h > 0 && w <= TW && h <= TH && n == size_t(w)*size_t(h)*4 + 8) { for (int i = 0; i < w*h; i++) t.px[i] = t.px[i + 2]; t.w = w; t.h = h; } }
		return &t;
	}
	void _photograph()
	{
		using namespace Hermos_media;
		Stream const *s = _stream(); if (!s || _shown == ~0u || _now < 0 || !_file[_now].film || s->has_video != 1) return;
		u32 const slot = _shown % SLOTS; int const w = int(s->picture[slot].w), h = int(s->picture[slot].h); if (w < 16 || h < 16 || w > int(MAX_W) || h > int(MAX_H)) return;
		Thumb *t = _thumb_of(_file[_now].path.s, true); if (!t) return;
		/* fills the card: what does not fit is cut off at the sides or above and below */
		int cw = w, ch = h; if (cw*TH > ch*TW) cw = ch*TW/TH; else ch = cw*TH/TW;
		int const x0 = (w - cw)/2, y0 = (h - ch)/2; uint32_t const *px = (uint32_t const *)s->pixels(slot);
		for (int y = 0; y < TH; y++) for (int x = 0; x < TW; x++) { u32 q[3] { }; for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) { uint32_t const v = px[size_t(y0 + (y*2 + a)*ch/(TH*2))*size_t(w) + size_t(x0 + (x*2 + b)*cw/(TW*2))]; q[0] += v >> 16 & 255; q[1] += v >> 8 & 255; q[2] += v & 255; } t->px[y*TW + x] = (q[0]/4) << 16 | (q[1]/4) << 8 | q[2]/4; }
		t->w = TW; t->h = TH; uint32_t *out = (uint32_t *)(void *)_shot; if (!out) out = (uint32_t *)(_shot = host.alloc(size_t(TW)*TH*4 + 8));
		if (out) { out[0] = TW; out[1] = TH; for (int i = 0; i < TW*TH; i++) out[i + 2] = t->px[i]; (void)host.write(_thumb_file(_file[_now].path.s).s, (char const *)out, size_t(TW)*TH*4 + 8); }
	}
	void *_shot = nullptr;

	static Str<224> _name(char const *path) { Str<224> t(_base(path)); while (t.n && t.s[t.n - 1] != '.') t.n--; if (t.n > 1) t.s[--t.n] = 0; for (size_t i = 0; i < t.n; i++) if (t.s[i] == '_') t.s[i] = ' '; return t; }

#include "web.h"

	/* a picture of any size on a card */
	void _paint(Ui &u, uint32_t const *px, int tw, int th, Rect r, float rad)
	{
		Scene::Canvas &c = u.c; float const X = r.x*u.s, Y = r.y*u.s, W = r.w*u.s, H = r.h*u.s; 
			Scene::fill_rrect(c, X, Y, W, H, rad*u.s, [=] (float x, float y) { float const a = Scene::clampf((x - X)*float(tw)/W - 0.5f, 0, float(tw) - 1.01f), b = Scene::clampf((y - Y)*float(th)/H - 0.5f, 0, float(th) - 1.01f); int const p = int(a), q = int(b); float const f = a - float(p), g = b - float(q);
				uint32_t const m[4] = { px[q*tw + p], px[q*tw + p + 1], px[(q + 1)*tw + p], px[(q + 1)*tw + p + 1] }; float o[3]; for (int k = 0; k < 3; k++) { int const s = 16 - 8*k; float const e = float(m[0] >> s & 255)*(1 - f) + float(m[1] >> s & 255)*f, d = float(m[2] >> s & 255)*(1 - f) + float(m[3] >> s & 255)*f; o[k] = e*(1 - g) + d*g; } return Rgba { o[0], o[1], o[2], 1 }; });
	}
	/* the picture of a film; without one: quiet colours made of the name, and its first letter */
	void _poster(Ui &u, int i, Rect r, float rad)
	{
		if (i == WEB) { if (_web.there) _paint(u, _web.px, WW, WH, r, rad); else _blank(u, _web.title.s, r, rad); return; }
		Thumb *t = _thumb_of(_file[i].path.s, false); if (t && t->w) _paint(u, t->px, t->w, t->h, r, rad); else _blank(u, _name(_file[i].path.s).s, r, rad);
	}
	void _blank(Ui &u, char const *name, Rect r, float rad)
	{
		static Rgba const tone[][2] = { { { 122, 58, 28, 1 }, { 38, 20, 16, 1 } }, { { 92, 44, 58, 1 }, { 30, 16, 26, 1 } }, { { 48, 66, 92, 1 }, { 16, 22, 34, 1 } }, { { 50, 82, 74, 1 }, { 15, 27, 27, 1 } }, { { 104, 78, 34, 1 }, { 33, 25, 15, 1 } }, { { 74, 58, 104, 1 }, { 24, 19, 36, 1 } } };
		u32 h = 7; for (char const *p = name; *p; p++) h = h*31 + (unsigned char)*p; auto const &q = tone[h % 6];
		Scene::fill_rrect(u.c, r.x*u.s, r.y*u.s, r.w*u.s, r.h*u.s, rad*u.s, Scene::VGrad { r.y*u.s, (r.y + r.h)*u.s, q[0], q[1] });
		char one[8] { }; char const *p = name; if (*p) { char const *e = p; int const cp = Scene::utf8_next(e); utf8_put(unsigned(cp >= 'a' && cp <= 'z' ? cp - 32 : cp >= 0x430 && cp <= 0x44f ? cp - 32 : cp), one); }
		u.textc(u.f.semi, r.x + r.w/2, r.y + r.h/2 - r.h*0.30f, r.h*0.48f, Rgba { 255, 255, 255, 0.20f }, one);
	}

	/* ---- the library ---- */
	void _library(Ui &u)
	{
		bool const small = _open; float const foot = small ? 74 : 0, m = 26;
		Scene::fill_rrect(u.c, 0, 0, u.w*u.s, 230*u.s, 0, Scene::VGrad { 0, 230*u.s, Rgba { 44, 26, 15, 1 }, Rgba { 13, 15, 19, 1 } });
		_harp_mark(u, m + 15, 36); u.text(u.f.semi, m + 42, 20, 25, Col::text, "Lira");
		static char const *const names[] = { "Films", "Music", "My list", "Online" }; float x = m - 6; _search_bar(u, m + 118, 16, u.w - 2*m - 118);
		for (int i = 0; i < 4; i++) { float const w = u.width(u.f.med, 15, names[i]) + 30; Rect const q { x, 70, w, 34 }; bool const on = _tab == i, over = q.in(u.mx, u.my); if (on) u.fill(q, 17, Rgba { 255, 255, 255, 0.13f }); else if (over) u.fill(q, 17, Rgba { 255, 255, 255, 0.06f }); u.textc(on ? u.f.semi : u.f.med, x + w/2, 78, 15, on ? Col::text : Rgba { 176, 178, 184, 1 }, names[i]); u.hit(ID_TAB + i, q); x += w + 6; }
		float right = u.w - m;
		if (_tab == 3) for (int i = 1; i >= 0; i--) { char const *const t = i ? "Music" : "Films"; float const w = u.width(u.f.med, 13.5f, t) + 24; Rect const q { right - w, 72, w, 30 }; bool const on = _wmusic == bool(i); if (on) u.stroke(q, 15, 1.4f, Col::accent); else if (q.in(u.mx, u.my)) u.fill(q, 15, Rgba { 255, 255, 255, 0.08f }); u.textc(on ? u.f.semi : u.f.med, q.x + w/2, 78.5f, 13.5f, on ? Col::light : Col::dim, t); u.hit(i ? ID_WMUSIC : ID_WFILM, q); right -= w + 4; }
		if (_tab == 3 && _hits && _wsay.n) u.textr(u.f.reg, right - 14, 79, 13, Col::warn, _wsay.s); else if (_say.n) u.textr(u.f.reg, right, 79, 13, _warn ? Col::warn : Col::dim, _say.s);

		float const top = 126, bot = u.h - foot; float y = top - _scroll; int n = 0; for (int i = 0; i < _files; i++) n += _listed_here(i, _tab);
		_clip(u, top - 8, bot);
		if (_tab == 3) _online(u, m, top, bot);
		else if (!n && _q.n) { _unclip(u); _say_big(u, "Nothing of yours has this name", "Enter looks for it on PeerTube and in the Internet Archive."); }
		else if (!n) {
			_unclip(u); _harp(u, u.w/2, u.h/2 - 40, Scene::minf(150, u.h*0.28f));
			u.textc(u.f.semi, u.w/2, u.h/2 + 70, 20, Col::text, _tab == 2 ? "Your list is still empty" : _tab ? "No music here yet" : "No films here yet");
			u.textc(u.f.reg, u.w/2, u.h/2 + 102, 14.5f, Col::dim, _tab == 2 ? "The + on a film or a song puts it here. They play one after the other." : _tab ? "Put songs into the folder Music. Iris loads them there too." : "Put films into the folder Videos. Iris loads them there too."); _full = 0;
		} else if (_tab == 0) {
			int go = -1; if (!_q.n) for (int i = 0; i < _files; i++) if (_file[i].film && _file[i].seen > 0 && (go < 0 || _file[i].seen > 0)) { if (go < 0) go = i; }
			if (go >= 0) {      /* the first thing one wants: the film from yesterday */
				Rect const q { m, y, u.w - 2*m, 148 }; bool const over = q.in(u.mx, u.my) && u.my > top - 8 && u.my < bot; float const pw = 148*16.0f/9;
				u.fill(q, 16, over ? Rgba { 40, 42, 49, 1 } : Rgba { 29, 31, 37, 1 }); _poster(u, go, { q.x, q.y, pw, q.h }, 16);
				u.text(u.f.med, q.x + pw + 24, q.y + 24, 13, Col::accent, "GO ON WATCHING"); u.textcut(u.f.semi, q.x + pw + 24, q.y + 44, 23, Col::text, _name(_file[go].path.s).s, q.w - pw - 130);
				Str<64> t("Stopped at "); t.add(_clock(_file[go].seen).s); u.text(u.f.reg, q.x + pw + 24, q.y + 80, 14.5f, Col::dim, t.s);
				float const cx = q.x + q.w - 58, cy = q.y + 74; u.fill({ cx - 28, cy - 28, 56, 56 }, 28, over ? Col::light : Col::accent); _sign(u, S_PLAY, cx + 1, cy, 22, Rgba { 28, 16, 8, 1 }); if (y + 148 > top && y < bot) u.hit(ID_FILE + go, q); y += 148 + 24;
			}
			int cols = int((u.w - 2*m + 16)/226); if (cols < 1) cols = 1; float const cw = (u.w - 2*m - 16*float(cols - 1))/float(cols), ph = cw*9/16, ch = ph + 58; int k = 0;
			for (int i = 0; i < _files; i++) {
				if (!_listed_here(i, 0)) continue;
				float const cx = m + float(k % cols)*(cw + 16), cy = y + float(k/cols)*ch; k++; if (cy + ch < top - 8 || cy > bot) continue;
				Rect const q { cx, cy, cw, ph }, all { cx, cy, cw, ch - 10 }; bool const over = all.in(u.mx, u.my) && u.my > top - 8 && u.my < bot;
				_poster(u, i, q, 12); if (i == _now) u.stroke(q, 12, 2, Col::accent); else if (over) u.stroke(q, 12, 1.4f, Rgba { 255, 255, 255, 0.55f });
				if (over) { float const a = q.x + q.w/2, b = q.y + q.h/2; u.fill({ a - 24, b - 24, 48, 48 }, 24, Rgba { 10, 10, 12, 0.66f }); _sign(u, S_PLAY, a + 1, b, 19, Col::text); }
				u.textcut(u.f.med, cx + 2, cy + ph + 8, 14.5f, Col::text, _name(_file[i].path.s).s, cw - 34); Str<96> d; if (_file[i].seen > 0) d.add("Stopped at ").add(_clock(_file[i].seen).s); else _where(d, i); u.text(u.f.reg, cx + 2, cy + ph + 28, 12.5f, Col::dim, d.s);
				_hit_in(u, ID_FILE + i, all, top - 8, bot); _put_button(u, i, cx + cw - 14, cy + ph + 24, top - 8, bot);
			}
			_full = y + _scroll - top + float((k + cols - 1)/cols)*ch;
		} else {
			int k = 0;
			for (int o = 0; o < (_tab == 2 ? _listed : _files); o++) {
				int i = o; if (_tab == 2) { for (i = 0; i < _files && _file[i].mine != o + 1; i++) { } if (i == _files) continue; } if (!_listed_here(i, _tab)) continue;
				float const ry = y + float(k++)*58; if (ry + 58 < top - 8 || ry > bot) continue;
				Rect const q { m - 8, ry, u.w - 2*m + 16, 54 }; bool const over = q.in(u.mx, u.my) && u.my > top - 8 && u.my < bot, on = i == _now;
				if (on) u.fill(q, 12, Rgba { 255, 140, 40, 0.13f }); else if (over) u.fill(q, 12, Rgba { 255, 255, 255, 0.06f });
				Rect const p { q.x + 8, q.y + 6, _file[i].film ? 74.6f : 42, 42 }; _poster(u, i, p, 8);
				if (on) _bars(u, p.x + p.w/2, p.y + p.h/2); else if (over) { u.fill(p, 8, Rgba { 0, 0, 0, 0.5f }); _sign(u, S_PLAY, p.x + p.w/2 + 1, p.y + p.h/2, 14, Col::text); }
				float const tx = p.x + p.w + 16; u.textcut(u.f.med, tx, q.y + 9, 15.5f, on ? Col::light : Col::text, _name(_file[i].path.s).s, q.x + q.w - tx - 60); Str<96> d; _where(d, i); u.text(u.f.reg, tx, q.y + 30, 12.5f, Col::dim, d.s);
				_hit_in(u, ID_FILE + i, q, top - 8, bot); _put_button(u, i, q.x + q.w - 26, q.y + 27, top - 8, bot);
			}
			_full = float(k)*58;
		}
		_unclip(u); _view = bot - top;
		if (_full > _view) { float const h = _view*_view/_full, a = top + (_view - h)*_scroll/(_full - _view); u.fill({ u.w - 9, a, 4, h }, 2, Rgba { 255, 255, 255, 0.22f }); }

		if (small) {      /* what is playing stays below */
			float const b = u.h - foot; u.fill({ 0, b, u.w, foot }, 0, Rgba { 23, 24, 29, 1 }); s64 const at = _m->position(); float const f = _length > 0 ? Scene::clampf(float(double(at)/double(_length)), 0, 1) : 0;
			_bar = { 0, b, u.w, 3 }; u.fill(_bar, 0, Rgba { 58, 58, 64, 1 }); if (f > 0) u.fill({ 0, b, u.w*f, 3 }, 0, Col::accent);
			Rect const p { m, b + 15, 80, 45 }; if (_now >= 0) _poster(u, _now, p, 8); if (_playing && !_ended) _bars(u, p.x + 40, p.y + 22);
			if (_now >= 0) u.textcut(u.f.semi, p.x + 96, b + 18, 15.5f, Col::text, _title().s, u.w - 2*m - 330); Str<64> t = _clock(at).s; if (_length) t.add(" / ").add(_clock(_length).s); u.text(u.f.reg, p.x + 96, b + 40, 12.5f, Col::dim, t.s);
			u.hit(ID_STAGE, { 0, b, u.w, foot }); u.hit(ID_SEEK, { 0, b - 6, u.w, 14 });
			float const cx = u.w - m - 70; _touch(u, ID_PREV, S_PREV, cx - 50, b + 38, 16); u.fill({ cx - 21, b + 17, 42, 42 }, 21, Col::accent); _sign(u, _playing && !_ended ? S_PAUSE : S_PLAY, cx + (_playing ? 0 : 1), b + 38, 16, Rgba { 28, 16, 8, 1 }); u.hit(ID_PLAY, { cx - 21, b + 17, 42, 42 }); _touch(u, ID_NEXT, S_NEXT, cx + 50, b + 38, 16);
		}
	}
	float _scroll = 0, _full = 0, _view = 1; bool _lib = true;
	void _harp_mark(Ui &u, float x, float y) { _mark.draw(u.c, host, x*u.s, (y - 1)*u.s, 0.34f*u.s, false); _mark.draw(u.c, host, x*u.s, (y - 1)*u.s, 0.34f*u.s, true); Lyre::star(u.c, x*u.s, (y - 1 + 42*0.34f)*u.s, 0.34f*u.s, 0.9f, 0); }
	void _where(Str<96> &d, int i) { Str<64> f; for (char const *q = _file[i].path.s + 1; *q && *q != '/'; q++) f.chr(*q); d.add(same(f.s, "welcome") ? "Part of HermOS" : f.s); }
	void _bars(Ui &u, float x, float y) { u.fill({ x - 14, y - 12, 28, 24 }, 7, Rgba { 0, 0, 0, 0.55f }); for (int i = 0; i < 4; i++) { float const h = 3 + 14*Scene::minf(1, _amp[i + 1]*1.6f); u.fill({ x - 9 + float(i)*5, y + 8 - h, 3, h }, 1.2f, Col::accent); } }
	void _put_button(Ui &u, int i, float x, float y, float a, float b)
	{ Rect const q { x - 14, y - 14, 28, 28 }; bool const over = q.in(u.mx, u.my), in = _file[i].mine; if (over) u.fill(q, 14, Rgba { 255, 255, 255, 0.13f }); _sign(u, in ? S_MINUS : S_PLUS, x, y, 15, in ? Col::accent : over ? Col::text : Col::dim); _hit_in(u, ID_LIST + i, q, a, b); }
	static void _hit_in(Ui &u, int id, Rect r, float a, float b) { if (r.y < a) { r.h -= a - r.y; r.y = a; } if (r.y + r.h > b) r.h = b - r.y; if (r.h > 2) u.hit(id, r); }
	static void _clip(Ui &u, float a, float b) { u.c.cy0 = int(a*u.s); u.c.cy1 = int(b*u.s); }
	static void _unclip(Ui &u) { u.c.cy0 = 0; u.c.cy1 = 1 << 30; }

	Str<200> _title() { Hermos_media::Stream const *s = _stream(); Str<128> t; if (s) _copy(t, s->title); return Str<200>(t.n && !(_now >= 0 && _file[_now].film) ? t.s : _now == WEB ? _web.title.s : _now >= 0 ? _name(_file[_now].path.s).s : ""); }

	/* ---- the player: the picture has the whole window, everything else comes and goes with the mouse ---- */
	void _player(Ui &u)
	{
		Hermos_media::Stream const *s = _stream(); bool const film = s && s->has_video == 1, cover = s && s->has_video == 2 && _shown != ~0u, seen = !film || _controls;
		_stage = { 0, 0, u.w, u.h }; if (cover) { float const z = Scene::minf(u.h - 270, u.w*0.5f); _stage = { (u.w - z)/2, 62, z, z }; }
		if (film) u.fill({ 0, 0, u.w, u.h }, 0, Rgba { 0, 0, 0, 1 });
		else Scene::fill_rrect(u.c, 0, 0, u.w*u.s, u.h*u.s, 0, Scene::VGrad { 0, u.h*u.s, Rgba { 40 + 26*_loud, 23 + 10*_loud, 14, 1 }, Rgba { 11, 12, 15, 1 } });
		u.hit(ID_STAGE, { 0, 0, u.w, u.h });
		if (s && s->has_video && _shown != ~0u) _picture(u, _stage);
		float const cx = u.w/2;
		if (!film) {
			if (!cover) _harp(u, cx, (u.h - 226)*0.5f + 4, Scene::minf((u.h - 226)*0.74f, 300));
			Str<128> a; if (s) _copy(a, s->artist); float const ty = cover ? _stage.y + _stage.h + 14 : u.h - 226;
			float const px = 25, w = u.width(u.f.semi, px, _title().s); if (w < u.w - 80) u.textc(u.f.semi, cx, ty, px, Col::text, _title().s); else u.textcut(u.f.semi, 40, ty, px, Col::text, _title().s, u.w - 80);
			u.textc(u.f.reg, cx, ty + 34, 15.5f, Rgba { 196, 178, 160, 1 }, !s ? "One moment..." : a.n ? a.s : "");
		}
		if (_subs_on && _subs.count && !_ended && _m) _subs.draw(u, { 0, 0, u.w, u.h - (seen ? 118.0f : 0.0f) }, long(_m->position()));
		if (_hint && _now >= 0) { Str<96> t("Goes on where you stopped. From the beginning: key Home"); float const w = u.width(u.f.med, 14, t.s) + 36; Rect const q { cx - w/2, 22, w, 36 }; u.fill(q, 18, Rgba { 13, 15, 19, 0.86f }); u.textc(u.f.med, cx, q.y + 9, 14, Col::text, t.s); }
		if (film && _ended) { u.fill({ 0, 0, u.w, u.h }, 0, Rgba { 0, 0, 0, 0.55f }); u.textc(u.f.semi, cx, u.h/2 - 34, 24, Col::text, "The end"); u.textc(u.f.reg, cx, u.h/2 + 2, 15, Col::dim, "Play shows it again."); }
		if (!seen) return;

		if (film) { Scene::fill_rrect(u.c, 0, 0, u.w*u.s, 92*u.s, 0, Scene::VGrad { 0, 92*u.s, Rgba { 0, 0, 0, 0.72f }, Rgba { 0, 0, 0, 0 } }); Scene::fill_rrect(u.c, 0, (u.h - 190)*u.s, u.w*u.s, 190*u.s, 0, Scene::VGrad { (u.h - 190)*u.s, u.h*u.s, Rgba { 0, 0, 0, 0 }, Rgba { 0, 0, 0, 0.85f } }); }
		_touch(u, ID_LIB, S_LIBRARY, 34, 36, 20); if (film) u.textcut(u.f.semi, 64, 25, 17, Col::text, _title().s, u.w - 130);

		float const m = 30; s64 const at = _m ? _m->position() : 0; float const f = _seek_to >= 0 ? _seek_to : _length > 0 ? Scene::clampf(float(double(at)/double(_length)), 0, 1) : 0;
		Str<32> const a = _clock(_seek_to >= 0 ? s64(double(_seek_to)*double(_length)) : _ended ? _length : at), b = _clock(_length);
		float const by = u.h - 100; _bar = { m, by, u.w - 2*m, 5 }; bool const over = Rect { m - 6, by - 10, _bar.w + 12, 25 }.in(u.mx, u.my) || _drag == 1; float const t = over ? 7 : 4;
		u.fill({ m, by + 2.5f - t/2, _bar.w, t }, t/2, Rgba { 255, 255, 255, 0.20f }); if (_now == WEB && _wload == 2 && _wsize > 0) u.fill({ m, by + 2.5f - t/2, _bar.w*Scene::clampf(float(double(_whave)/double(_wsize)), 0, 1), t }, t/2, Rgba { 255, 255, 255, 0.30f }); if (f > 0) u.fill({ m, by + 2.5f - t/2, _bar.w*f, t }, t/2, Col::accent); { float const q = over ? 9.0f : 6.5f; u.fill({ m + _bar.w*f - q, by + 2.5f - q, 2*q, 2*q }, q, Rgba { 255, 246, 234, 1 }); } u.hit(ID_SEEK, { m - 6, by - 10, _bar.w + 12, 25 });
		if (over && _length > 0) { float const q = Scene::clampf((u.mx - m)/_bar.w, 0, 1); Str<32> const z = _clock(s64(double(q)*double(_length))); float const w = u.width(u.f.med, 13, z.s) + 18; u.fill({ u.mx - w/2, by - 38, w, 25 }, 8, Rgba { 13, 15, 19, 0.9f }); u.textc(u.f.med, u.mx, by - 34, 13, Col::text, z.s); }

		float const y = u.h - 48; { Str<80> z(a.s); if (_length) z.add("  /  ").add(b.s); u.text(u.f.med, m, y - 9, 14, Rgba { 214, 217, 224, 1 }, z.s); }
		u.fill({ cx - 27, y - 27, 54, 54 }, 27, Rect { cx - 27, y - 27, 54, 54 }.in(u.mx, u.my) ? Col::light : Col::accent); _sign(u, _playing && !_ended ? S_PAUSE : S_PLAY, cx + (_playing && !_ended ? 0 : 1.5f), y, 21, Rgba { 28, 16, 8, 1 }); u.hit(ID_PLAY, { cx - 27, y - 27, 54, 54 });
		_touch(u, ID_BACK, S_BACK10, cx - 62, y, 22); _touch(u, ID_AHEAD, S_AHEAD10, cx + 62, y, 22); if (u.w > 620) { _touch(u, ID_PREV, S_PREV, cx - 114, y, 17); _touch(u, ID_NEXT, S_NEXT, cx + 114, y, 17); }
		_volume = { u.w - m - 92, y - 2.5f, 92, 5 }; float const v = _muted ? 0 : _vol; u.fill(_volume, 2.5f, Rgba { 255, 255, 255, 0.20f }); if (v > 0) u.fill({ _volume.x, _volume.y, _volume.w*v, 5 }, 2.5f, Rgba { 236, 232, 226, 1 }); u.fill({ _volume.x + _volume.w*v - 6, y - 6, 12, 12 }, 6, Rgba { 255, 246, 234, 1 }); u.hit(ID_VOL, { _volume.x - 7, y - 16, 106, 32 });
		_touch(u, ID_MUTE, _muted || _vol < 0.01f ? S_MUTE : S_SOUND, _volume.x - 28, y, 19);
		if (u.w > 780) { float x = _volume.x - 74; _touch(u, ID_REPEAT, S_REPEAT, x, y, 18, _repeat); x -= 44; _touch(u, ID_SHUFFLE, S_SHUFFLE, x, y, 18, _shuffle); x -= 44; if (_subs.count) _touch(u, ID_SUBS, S_SUBS, x, y, 19, _subs_on); if (_now == WEB) _touch(u, ID_KEEP, _wkept ? S_DONE : S_KEEP, x, y, 17, _wkeep || _wkept); }
		if (host.media() && !host.media()->loudspeaker()) u.textr(u.f.reg, u.w - m, 28, 13, Col::dim, "no sound device");
	}

	void draw(Ui &u) override
	{
		_s = u.s; if (u.mx >= 0 && (Scene::fabsf_(u.mx - _lx) > 1 || Scene::fabsf_(u.my - _ly) > 1)) { _lx = u.mx; _ly = u.my; _moved = host.ms(); _controls = true; }
		if (_open && !_lib) _player(u); else _library(u);
		if (_scroll > _full - _view) _scroll = _full - _view;
		if (_scroll < 0) _scroll = 0;
	}
	template <size_t N> static void _copy(Str<N> &to, char const *from) { for (size_t i = 0; i < 120 && from[i]; i++) { char const c = from[i]; to.chr(c >= 0 && c < 32 ? ' ' : c); } }

	void close() override { _remember(); _save(); }
};

} /* namespace App */
#endif
