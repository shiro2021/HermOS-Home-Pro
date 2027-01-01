	/*
	 * Lyra online: part of the Player, included inside it. Two helpers with network (lyra_online) look and
	 * load; she talks to them through small files in Videos (the list is in lyra_online/work.h) and does
	 * not trust what they write.
	 */
	enum { WEB = MAX_FILES, W_PAGE = 24, W_MAX = 72, WW = 288, WH = 162, W_ANSWER = 24*1024 };
	struct Hit { Str<220> id; Str<160> title; Str<64> who, where; long sec; int slot; u32 nr; uint32_t *px; bool there; };
	Hit *_hit = nullptr; int _hits = 0, _page = 0, _last = 0; u32 _fnr = 0, _gnr = 0;
	Str<120> _q, _sought; bool _typing = false, _wmusic = false;
	int _wfind = 0; uint64_t _fsince = 0, _flook = 0, _fseen = 0; Str<160> _wsay;      /* _wfind: 0 nothing, 1 waits for the list, 2 waits for pictures */
	int _wload = 0; uint64_t _gsince = 0, _glook = 0; s64 _whave = 0, _wsize = 0;       /* 0 nothing, 1 comes, 2 plays while it comes, 3 complete */
	Hit _web { }; int _wplaying = -1; bool _wkeep = false, _wkept = false;              /* what is loaded or played; its place in the list */
	char *_answer = nullptr;

	static int _fold(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c >= 0x410 && c <= 0x42f ? c + 32 : c >= 0x400 && c <= 0x40f ? c + 80 : c >= 0xc0 && c <= 0xde && c != 0xd7 ? c + 32 : c; }
	/* every word of the search is somewhere in the name */
	static bool _match(char const *name, char const *words)
	{
		for (char const *w = words; *w; ) {
			while (*w == ' ') w++;
			if (!*w) break;
			bool found = false;
			for (char const *n = name; *n && !found; ) { char const *a = n, *b = w; while (*b && *b != ' ' && *a) { char const *x = a, *y = b; if (_fold(Scene::utf8_next(x)) != _fold(Scene::utf8_next(y))) break; a = x; b = y; } found = !*b || *b == ' '; Scene::utf8_next(n); }
			if (!found) return false;
			while (*w && *w != ' ') w++;
		}
		return true;
	}
	bool _listed_here(int i, int tab) { return _in(i, tab) && (!_q.n || _match(_name(_file[i].path.s).s, _q.s)); }

	static long _num(char const *&p) { long v = 0; while (*p == ' ') p++; while (*p >= '0' && *p <= '9') { if (v < 100000000000000l) v = v*10 + (*p - '0'); p++; } return v; }
	bool _read_answer(char const *path) { size_t n = 0; if (!_answer) _answer = (char *)host.alloc(W_ANSWER + 1); if (!_answer || !host.read(path, _answer, W_ANSWER, n)) return false; _answer[n] = 0; return true; }
	u32 _next_nr(char const *path, u32 now) { if (!now && _read_answer(path)) { char const *p = _answer; now = u32(_num(p)); } return now >= 2000000000u ? 1 : now + 1; }

	void _web_search(int page)
	{
		while (_q.n && _q.s[_q.n - 1] == ' ') _q.s[--_q.n] = 0;
		if (!_q.n && !page) return;
		_tab = 3; _typing = false; _wsay.clear(); if (!page) { _scroll = 0; _hits = 0; _page = 0; _wplaying = -1; _sought = _q; }
		if (!host.persistent()) return;
		if (!_hit) _hit = (Hit *)host.alloc(sizeof(Hit)*W_MAX);
		if (!_hit) return;
		_fnr = _next_nr("Videos/.lo-ask", _fnr); _page = page; Str<200> a; a.num(long(_fnr)).add(_wmusic ? "\n1\n" : "\n0\n").num(page).chr('\n').add(_sought.s).chr('\n');
		_fsince = host.ms(); _wfind = host.write("Videos/.lo-ask", a.s, a.n) ? 1 : 0; if (!_wfind) _wsay = Str<160>("The disk takes no file.");
	}
	static char const *_reason(char const *w)
	{ return starts(w, "no_network") ? "No connection to the internet." : starts(w, "too_many") ? "The server is busy. Try again in a minute." : starts(w, "bad_cert") ? "The server could not prove who it is, so Lyra did not connect." : starts(w, "no_file") || starts(w, "not_found") ? "This one has no file that Lyra can play." : starts(w, "disk_full") ? "The disk is full." : "The server gives no answer."; }
	static bool starts(char const *t, char const *w) { while (*w) if (*t++ != *w++) return false; return true; }

	void _take_list()
	{
		char *p = _answer; while (*p && *p != '\n') p++; if (*p) p++;
		int const from = _hits; int k = 0;
		while (*p && _hits < W_MAX && k < W_PAGE) {
			char *f[5]; int n = 0; f[n++] = p; while (*p && *p != '\n') { if (*p == '\t' && n < 5) { *p++ = 0; f[n++] = p; } else p++; } if (*p) *p++ = 0;
			if (n == 5) { Hit &h = _hit[_hits]; h.id = Str<220>(f[0]); h.title = Str<160>(f[1]); h.who = Str<64>(f[2]); h.where = Str<64>(f[3]); char const *q = f[4]; h.sec = _num(q); if (h.sec > 360000) h.sec = 0; h.nr = _fnr; h.slot = _page*W_PAGE + k; h.there = false; if (h.id.n < 219) _hits++; }
			k++;
		}
		_last = _hits - from;
	}
	void _web_play(int i)
	{
		if (i < 0 || i >= _hits) return;
		if (_wload && _wplaying == i) { if (_wload > 1 && (_now != WEB || !_open)) { _ctx = 3; play(WEB); if (_open) _lib = !_file[WEB].film; } else if (_now == WEB) { _lib = false; if (!_playing || _ended) _toggle(); } return; }
		if (_now == WEB) _stop();      /* its file goes when the next one comes */
		uint32_t *px = _web.px; _web = _hit[i]; _web.px = px; if (!px) _web.px = (uint32_t *)host.alloc(size_t(WW)*WH*4); if (_web.px && _web.there) for (int k = 0; k < WW*WH; k++) _web.px[k] = _hit[i].px[k]; else _web.there = false;
		_wplaying = i; _wkeep = _wkept = false; _file[WEB].film = !_wmusic; _file[WEB].mine = 0; _file[WEB].seen = 0; _whave = _wsize = 0; _wsay.clear(); _say.clear();
		_gnr = _next_nr("Videos/.lo-get", _gnr); _gsince = host.ms(); _wload = _get("play") ? 1 : 0; if (!_wload) _wsay = Str<160>("The disk takes no file.");
	}
	bool _get(char const *what) { Str<480> a; a.num(long(_gnr)).chr('\n').add(what).chr('\n').add(_web.id.s).add(_file[WEB].film ? "\n0\n" : "\n1\n").add(_web.title.s).chr('\n'); return host.write("Videos/.lo-get", a.s, a.n); }
	void _web_keep() { if (_wload < 1 || _wkeep || _wkept) return; _wkeep = _get("keep"); }

	bool _web_tick()
	{
		uint64_t const t = host.ms(); bool dirty = false;
		if (_wfind && t - _flook >= 250) {
			_flook = t;
			if (_wfind == 1) {
				if (_read_answer("Videos/.lo-hits")) { char const *p = _answer; if (u32(_num(p)) == _fnr && *p == ' ') { p++; if (starts(p, "ok")) { _take_list(); _wfind = _last ? 2 : 0; _fseen = t; if (!_hits) _wsay = Str<160>("Nothing found. Try other words."); } else { _wsay = Str<160>(_reason(p)); _wfind = 0; } dirty = true; } }
				if (_wfind == 1 && t - _fsince > 75000) { _wfind = 0; _wsay = Str<160>("No connection to the internet."); dirty = true; }
			} else if (_read_answer("Videos/.lo-seen")) {
				char const *p = _answer; int got = 0, left = 0; bool const mine = u32(_num(p)) == _fnr && *p == ' '; if (mine) p++;
				for (int i = 0; mine && i < _hits; i++) { Hit &h = _hit[i]; if (h.nr != _fnr || h.there) continue; int const k = h.slot % W_PAGE; if (k < int(len(p)) && p[k] == '1' && got < 4) { got++; dirty |= _take_picture(h); } if (!h.there && !(k < int(len(p)) && p[k] == 'x')) left++; }
				if ((mine && !left) || t - _fseen > 40000) _wfind = 0;
			}
		}
		if (_wload && (_wload < 3 || _wkeep) && t - _glook >= (_wload == 1 ? 200u : 500u)) {
			_glook = t; char const *p = nullptr;
			if (_read_answer("Videos/.lo-state")) { p = _answer; if (u32(_num(p)) != _gnr || *p++ != ' ') p = nullptr; }
			if (p) {
				char const *w = p; while (*p && *p != ' ') p++; s64 const have = _num(p), size = _num(p); while (*p && *p != '\n') p++; if (*p) p++;
				bool const load = starts(w, "load"), ready = starts(w, "ready"), kept = starts(w, "kept"); if (load || ready || kept) { dirty |= size > 0 && have*100/size != _whave*100/(_wsize > 0 ? _wsize : 1); _whave = have; _wsize = size; }
				if (_wload == 1 && (ready || (load && have > (_file[WEB].film ? 1500000 : 300000)))) {
					Str<224> f; while (*p && *p != '\n') f.chr(*p++);
					/* only the two names that the helper may give */
					if ((starts(f.s, "/Videos/.lo-film") || starts(f.s, "/Music/.lo-film")) && !_has_dots(f.s)) { _file[WEB].path = f; _wload = ready ? 3 : 2; _ctx = 3; play(WEB); if (_file[WEB].film && _tab == 3) _lib = false; dirty = true; } else { _wload = 0; _wplaying = -1; }
				} else if (_wload == 2 && (ready || kept)) { _wload = 3; _grown(); dirty = true; }
				if (kept && !_wkept) { Str<224> f; while (*p && *p != '\n') f.chr(*p++); if ((starts(f.s, "/Videos/") || starts(f.s, "/Music/")) && !_has_dots(f.s)) _file[WEB].path = f; _wkept = true; _wkeep = false; _keep_picture(); _scan_keep(); dirty = true; }
				if (!load && !ready && !kept && !starts(w, "look")) { bool const played = _wload == 2; _wsay = Str<160>(played ? "The connection broke. Lyra plays what has arrived." : _reason(w)); _grown(); _wload = played ? 3 : 0; if (!played) _wplaying = -1; _wkeep = false; dirty = true; }
			}
			if (_wload == 1 && t - _gsince > 90000) { _wload = 0; _wplaying = -1; _wsay = Str<160>("The server gives no answer."); dirty = true; }
		}
		return dirty;
	}
	/* its card keeps the picture */
	void _keep_picture()
	{
		if (!_web.there || !_file[WEB].film) return;
		if (!_pic) _pic = (uint32_t *)host.alloc((WW*WH + 3)*4); if (!_pic) return;
		_pic[0] = WW; _pic[1] = WH; for (int i = 0; i < WW*WH; i++) _pic[i + 2] = _web.px[i];
		(void)host.write(_thumb_file(_file[WEB].path.s).s, (char const *)_pic, size_t(WW)*WH*4 + 8);
	}
	static bool _has_dots(char const *p) { for (; *p; p++) if (p[0] == '.' && p[1] == '.') return true; return false; }
	void _grown() { if (_m && _now == WEB) if (Hermos_media::Control *c = _m->control()) { c->size = _whave; Hermos_media::publish(); c->growing = 0; } }
	bool _take_picture(Hit &h)
	{
		enum { N = (WW*WH + 3)*4 }; if (!_pic) _pic = (uint32_t *)host.alloc(N); if (!h.px) h.px = (uint32_t *)host.alloc(size_t(WW)*WH*4); if (!_pic || !h.px) return false;
		Str<32> f("Videos/.lo-p"); f.num(h.slot); size_t n = 0; if (!host.read(f.s, (char *)_pic, N, n) || n != N || _pic[0] != WW || _pic[1] != WH || _pic[2] != h.nr) return false;
		for (int i = 0; i < WW*WH; i++) h.px[i] = _pic[i + 3];
		return h.there = true;
	}
	uint32_t *_pic = nullptr;
	unsigned _web_ms() const { return _wfind || _wload == 1 || (_wload && _wkeep) ? 100 : 0; }

	/* ---- its page ---- */
	void _search_bar(Ui &u, float x, float y, float w)
	{
		Rect const q { x, y, w, 40 }; bool const over = q.in(u.mx, u.my); _sbar = q;
		u.fill(q, 20, _typing ? Rgba { 8, 9, 12, 0.72f } : over ? Rgba { 255, 255, 255, 0.13f } : Rgba { 255, 255, 255, 0.09f }); u.stroke(q, 20, _typing ? 1.6f : 1, _typing ? Col::accent : Rgba { 255, 255, 255, 0.14f }); u.hit(ID_SEARCH, q);
		_sign(u, S_SEARCH, x + 22, y + 20, 17, _typing ? Col::accent : Col::dim); float right = x + w - 8;
		if (_q.n) {
			_touch(u, ID_CLEAR, S_CROSS, right - 14, y + 20, 13, false, 14); right -= 36;
			if (_tab != 3 || !same(_q.s, _sought.s)) { float const bw = u.width(u.f.med, 13.5f, "Search online") + 26; Rect const b { right - bw, y + 6, bw, 28 }; bool const o = b.in(u.mx, u.my); u.fill(b, 14, o ? Col::light : Col::accent); u.textc(u.f.semi, b.x + bw/2, b.y + 5.5f, 13.5f, Rgba { 32, 18, 8, 1 }, "Search online"); u.hit(ID_GO, b); right -= bw + 10; }
		}
		float const tx = x + 42, room = right - tx - 8;
		if (!_q.n) u.textcut(u.f.reg, tx, y + 10.5f, 15, Col::dim, _typing ? "A name, an artist, a subject" : "Search your films and music, PeerTube and the Internet Archive", room);
		/* the end of a long text stays in sight */
		char const *t = _q.s; while (*t && u.width(u.f.reg, 15, t) > room) Scene::utf8_next(t);
		if (_q.n) u.text(u.f.reg, tx, y + 10.5f, 15, Col::text, t);
		if (_typing) { float const cx = tx + (_q.n ? u.width(u.f.reg, 15, t) + 1.5f : 0); u.fill({ cx, y + 10, 1.8f, 20 }, 0.9f, Col::accent); }
	}
	Rect _sbar { 0, 0, 1, 1 };

	void _say_big(Ui &u, char const *a, char const *b)
	{ _harp(u, u.w/2, u.h/2 - 40, Scene::minf(150, u.h*0.28f)); u.textc(u.f.semi, u.w/2, u.h/2 + 70, 20, Col::text, a); u.textc(u.f.reg, u.w/2, u.h/2 + 102, 14.5f, Col::dim, b); _full = 0; }

	void _online(Ui &u, float m, float top, float bot)
	{
		if (!host.persistent()) { _unclip(u); _say_big(u, "Online needs a place on the disk", "Install HermOS, then Lyra can search and load here."); return; }
		if (!_hits) {
			_unclip(u);
			if (_wfind == 1) _say_big(u, "Looking...", _sought.s); else if (_wsay.n) _say_big(u, _wsay.s, "PeerTube and the Internet Archive");
			else _say_big(u, "Films and music from the whole world", "PeerTube and the Internet Archive: free, without advertising. Write above what you are looking for.");
			return;
		}
		int cols = int((u.w - 2*m + 16)/226); if (cols < 1) cols = 1; float const cw = (u.w - 2*m - 16*float(cols - 1))/float(cols), ph = cw*9/16, ch = ph + 60, y = top - _scroll;
		for (int i = 0; i < _hits; i++) {
			Hit const &h = _hit[i]; float const cx = m + float(i % cols)*(cw + 16), cy = y + float(i/cols)*ch; if (cy + ch < top - 8 || cy > bot) continue;
			Rect const q { cx, cy, cw, ph }, all { cx, cy, cw, ch - 10 }; bool const over = all.in(u.mx, u.my) && u.my > top - 8 && u.my < bot, mine = i == _wplaying && _wload, on = mine && _now == WEB;
			if (h.there) _paint(u, h.px, WW, WH, q, 12); else _blank(u, h.title.s, q, 12);
			if (h.sec) { Str<32> const t = _clock(s64(h.sec)*1000); float const w = u.width(u.f.med, 12, t.s) + 12; u.fill({ q.x + q.w - w - 7, q.y + q.h - 27, w, 20 }, 6, Rgba { 0, 0, 0, 0.72f }); u.textc(u.f.med, q.x + q.w - w/2 - 7, q.y + q.h - 24.5f, 12, Col::text, t.s); }
			float const a = q.x + q.w/2, b = q.y + q.h/2;
			if (mine && !on) { u.fill(q, 12, Rgba { 0, 0, 0, 0.62f }); Str<32> t; if (_wsize > 0) t.num(long(_whave*100/_wsize)).add(" %"); else t.add("Loading..."); u.textc(u.f.semi, a, b - 11, 17, Col::text, t.s); if (_wsize > 0) { u.fill({ q.x + 16, b + 16, q.w - 32, 4 }, 2, Rgba { 255, 255, 255, 0.22f }); u.fill({ q.x + 16, b + 16, (q.w - 32)*Scene::clampf(float(double(_whave)/double(_wsize)), 0.02f, 1), 4 }, 2, Col::accent); } }
			else if (on) _bars(u, a, b);
			else if (over) { u.fill({ a - 24, b - 24, 48, 48 }, 24, Rgba { 10, 10, 12, 0.66f }); _sign(u, S_PLAY, a + 1, b, 19, Col::text); }
			if (mine) u.stroke(q, 12, 2, Col::accent); else if (over) u.stroke(q, 12, 1.4f, Rgba { 255, 255, 255, 0.55f });
			u.textcut(u.f.med, cx + 2, cy + ph + 8, 14.5f, Col::text, h.title.s, cw - (mine ? 36 : 4)); Str<140> d; if (h.who.n) d.add(h.who.s).add("  \xc2\xb7  "); d.add(h.where.s); u.textcut(u.f.reg, cx + 2, cy + ph + 29, 12.5f, Col::dim, d.s, cw - (mine ? 36 : 4));
			_hit_in(u, ID_HIT + i, all, top - 8, bot);
			if (mine) { Rect const k { cx + cw - 30, cy + ph + 8, 30, 30 }; bool const o = k.in(u.mx, u.my); if (o) u.fill(k, 15, Rgba { 255, 255, 255, 0.13f }); _sign(u, _wkept ? S_DONE : S_KEEP, k.x + 15, k.y + 15, 16, _wkeep || _wkept ? Col::accent : o ? Col::text : Col::dim); _hit_in(u, ID_KEEP, k, top - 8, bot); }
		}
		float end = y + float((_hits + cols - 1)/cols)*ch;
		if (_page < 2 && _last >= W_PAGE/2 && _hits + W_PAGE <= W_MAX) { Rect const b { u.w/2 - 80, end + 4, 160, 38 }; if (b.y + 38 > top && b.y < bot) { if (_wfind == 1) u.textc(u.f.med, u.w/2, b.y + 9, 15, Col::dim, "Looking..."); else { u.button(ID_MORE, b, "More"); } } end += 56; }
		_full = end + _scroll - top;
	}
