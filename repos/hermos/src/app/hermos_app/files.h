/* Files: folders and files of Home, with icons, right click, copy, move, trash, and a small text editor */
#ifndef _HERMOS_APP__FILES_H_
#define _HERMOS_APP__FILES_H_
#include "kit.h"

namespace App {

struct Files : Program
{
	enum { MAX = 2000, MAX_JOBS = 4000, CHUNK = 512*1024, TEXT = 512*1024, MAX_LINES = 20000 };
	using Path = Str<768>;

	enum Kind { DIR, TXT, IMAGE, PDF, AUDIO, VIDEO, ARCHIVE, OTHER };

	/* ids of the hits */
	enum { ID_BACK = 1, ID_UP, ID_NEW_DIR, ID_NEW_FILE, ID_VIEW, ID_CANCEL, ID_YES, ID_NO, ID_CLOSE, ID_SAVE, ID_EMPTY_TRASH, ID_AREA, ID_TEXT, ID_FIELD, ID_BLOCK,
	       ID_PLACE = 40, ID_CRUMB = 60, ID_MENU = 100, ID_ENTRY = 1000 };

	struct Place { char const *name, *dir; };
	static constexpr int PLACES = 8;
	static Place place(int i)
	{
		static Place const p[PLACES] = { { "Home", "Home" }, { "Documents", "Home/Documents" }, { "Pictures", "Home/Pictures" }, { "Videos", "Home/Videos" },
		                                 { "Music", "Home/Music" }, { "Downloads", "Home/Downloads" }, { "Notes", "Home/Notes" }, { "Trash", "Home/Trash" } };
		return p[i];
	}

	Path   _dir { "Home" };
	Entry *_e; bool *_sel; int _n = 0, _cur = -1; float _top = 0, _content = 0, _area_h = 0; int _cols = 1;
	bool   _list = false;
	Path   _back[16]; int _backs = 0;
	Str<200> _msg; bool _warn = false; uint64_t _msg_until = 0;
	uint64_t _last_click = 0; int _last_id = -1;
	uint64_t _looked = 0;

	/* right click */
	enum Action { NONE, OPEN, RENAME, CUT, COPY, PASTE, TRASH, RESTORE, DELETE, NEW_DIR, NEW_FILE, EMPTY, SHOW, ALL };
	struct Item { Action a; char const *label; bool on; };
	Item  _menu[12]; int _items = 0; float _menu_x = 0, _menu_y = 0; bool _menu_open = false;

	/* typing a name */
	enum Field { F_NONE, F_NEW_DIR, F_NEW_FILE, F_RENAME };
	Field _field = F_NONE; Str<256> _name; size_t _npos = 0; bool _all = false; Str<256> _old;

	/* a question that needs a yes */
	Action _ask = NONE; Str<200> _question;

	/* copied or cut */
	Path   *_clip; int _clips = 0; bool _cut = false; static constexpr int MAX_CLIP = 500;

	/* copying and deleting go on piece by piece, so the window keeps answering */
	enum Work { IDLE, W_COPY, W_DELETE };
	struct Job { Path from, to; bool dir; uint64_t size; };
	Work   _work = IDLE; Job *_job; int _jobs = 0, _at = 0; uint64_t _off = 0, _bytes = 0, _done = 0; char *_buf; int _copied = 0;

	/* the open text */
	bool  _edit = false, _dirty = false, _readonly = false; Path _file; char *_t; size_t _len = 0, _pos = 0, _mark = 0; uint64_t _edited = 0;
	struct Line { unsigned a, b; }; Line *_ln; int _lines = 0; float _wrap = 0, _ttop = 0, _th = 0; Rect _tr { }; bool _laid = false; Fonts &_f; float _goal = -1;

	Files(Host &h, Fonts &f) : Program(h), _f(f)
	{
		_e    = (Entry *)h.alloc(sizeof(Entry)*MAX);     _sel = (bool *)h.alloc(MAX);
		_clip = (Path *)h.alloc(sizeof(Path)*MAX_CLIP);  _job = (Job *)h.alloc(sizeof(Job)*MAX_JOBS);
		_buf  = (char *)h.alloc(CHUNK);                  _t   = (char *)h.alloc(TEXT + 1);  _ln = (Line *)h.alloc(sizeof(Line)*MAX_LINES);
		/* the live system starts with an empty Home */
		for (int i = 1; i < PLACES; i++) if (!host.persistent() && !host.exists(place(i).dir)) host.make_dir(place(i).dir);
		_load();
	}
	char const *title() const override { return "Files"; }

	/* ---- names and paths ---- */
	static int low(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : uint8_t(c); }
	static int cmp(char const *a, char const *b)          /* 2.txt before 10.txt, capitals do not matter */
	{
		for (;;) {
			if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
				while (*a == '0') a++;
				while (*b == '0') b++;
				int la = 0, lb = 0; while (a[la] >= '0' && a[la] <= '9') la++;
				while (b[lb] >= '0' && b[lb] <= '9') lb++;
				if (la != lb) return la - lb;
				for (; la; la--, a++, b++) if (*a != *b) return *a - *b;
				continue;
			}
			int const x = low(*a), y = low(*b); if (x != y) return x - y;
			if (!x) return 0;
			a++; b++;
		}
	}
	static bool starts(char const *t, char const *p) { while (*p) if (*t++ != *p++) return false; return true; }
	static Path join(char const *d, char const *n) { return Path(d).chr('/').add(n); }
	static char const *leaf(char const *p) { char const *r = p; for (; *p; p++) if (*p == '/') r = p + 1; return r; }
	static Path parent(char const *p) { char const *l = leaf(p); return l == p ? Path(p) : Path().add(p, size_t(l - p) - 1); }
	/* '.txt', or the end of the name */
	static char const *ext(char const *n) { char const *r = nullptr, *s = n; for (; *s; s++) if (*s == '.' && s != n) r = s; return r ? r : s; }

	static Kind kind(Entry const &e)
	{
		if (e.dir) return DIR;
		Str<12> x; for (char const *p = ext(e.name.s); *p && x.n < 10; p++) x.chr(char(low(*p)));
		auto in = [&] (char const *l) { for (char const *p = l; *p; ) { size_t i = 0; while (p[i] && p[i] != ' ') i++; if (i == x.n) { bool ok = true; for (size_t k = 0; k < i; k++) ok = ok && p[k] == x.s[k]; if (ok) return true; } p += i; while (*p == ' ') p++; } return false; };
		if (in(".txt .md .log .csv .cfg .conf .ini .json .hid .xml .html .css .js .c .h .cc .cpp .py .sh .rs .run .mk")) return TXT;
		if (in(".png .jpg .jpeg .gif .bmp .webp .svg")) return IMAGE;
		if (in(".pdf")) return PDF;
		if (in(".mp3 .flac .wav .ogg .opus .m4a .aac")) return AUDIO;
		if (in(".mp4 .mkv .webm .avi .mov .mpg .mpeg .ts .m4v")) return VIDEO;
		if (in(".zip .tar .gz .xz .7z .iso .img")) return ARCHIVE;
		return OTHER;
	}
	static char const *kind_name(Kind k)
	{ static char const *const n[] = { "Folder", "Text", "Picture", "PDF", "Music", "Film", "Archive", "File" }; return n[k]; }

	bool _trash() const { return starts(_dir.s, "Home/Trash") && (_dir.s[10] == 0 || _dir.s[10] == '/'); }
	/* the folders HermOS itself needs stay where they are */
	static bool fixed(char const *path)
	{
		static char const *const f[] = { "Documents", "Downloads", "Pictures", "Videos", "Music", "Notes", "Calendar", "Trash", "Updates" };
		if (!starts(path, "Home/")) return true;
		for (char const *n : f) if (same(path + 5, n)) return true;
		return false;
	}
	static bool hidden(char const *dir, char const *n) { return n[0] == '.' || (same(dir, "Home") && (same(n, "lost+found") || same(n, "Updates"))); }

	static Str<24> size_text(uint64_t b)
	{
		static char const *const u[] = { " B", " KB", " MB", " GB", " TB" }; int i = 0; uint64_t r = 0;
		while (b >= 1024 && i < 4) { r = b % 1024; b /= 1024; i++; }
		Str<24> o; o.num(long(b)); if (i && b < 10) { o.chr('.'); o.num(long(r*10/1024)); }
		return o.add(u[i]);
	}
	void _say(char const *m, bool warn = false) { _msg = Str<200>(m); _warn = warn; _msg_until = host.ms() + 7000; }

	/* ---- folder ---- */
	void _load(char const *select = nullptr)
	{
		unsigned const k = host.entries(_dir.s, _e, MAX); _n = 0; _cur = -1;
		for (unsigned i = 0; i < k; i++) { if (hidden(_dir.s, _e[i].name.s)) continue; if (unsigned(_n) != i) _e[_n] = _e[i]; _n++; }
		auto before = [] (Entry const &a, Entry const &b) { if (a.dir != b.dir) return a.dir; int const c = cmp(a.name.s, b.name.s); return c < 0; };
		for (int gap = _n/2; gap > 0; gap /= 2)
			for (int i = gap; i < _n; i++) { Entry const x = _e[i]; int j = i; for (; j >= gap && before(x, _e[j - gap]); j -= gap) _e[j] = _e[j - gap]; _e[j] = x; }
		for (int i = 0; i < _n; i++) { _sel[i] = select && same(_e[i].name.s, select); if (_sel[i]) _cur = i; }
		_looked = host.ms();
		if (_cur >= 0) _reveal();
	}
	void _go(char const *dir, bool remember = true)
	{
		if (remember && !same(dir, _dir.s)) { if (_backs == 16) { for (int i = 1; i < 16; i++) _back[i - 1] = _back[i]; _backs--; } _back[_backs++] = _dir; }
		Path const d(dir); _dir = d; _top = 0; _msg.clear(); _field = F_NONE; _load();
	}
	void _go_up() { if (same(_dir.s, "Home")) return; Str<256> const from(leaf(_dir.s)); _go(parent(_dir.s).s); _load(from.s); }
	int _selected() const { int k = 0; for (int i = 0; i < _n; i++) k += _sel[i]; return k; }
	void _only(int i) { for (int k = 0; k < _n; k++) _sel[k] = k == i; _cur = i; }
	Path _path(int i) const { return join(_dir.s, _e[i].name.s); }

	Path _free_name(char const *dir, char const *name) const      /* "Film (2).mp4" when there is one already */
	{
		Path p = join(dir, name); char const *x = ext(name);
		for (int i = 2; host.exists(p.s) && i < 10000; i++) { p = Path(dir).chr('/').add(name, size_t(x - name)).add(" (").num(i).chr(')').add(x); }
		return p;
	}

	/* ---- actions ---- */
	void _begin_name(Field f)
	{
		_field = f; _all = true;
		if (f == F_RENAME) {
			if (_cur < 0) { _field = F_NONE; return; }
			if (fixed(_path(_cur).s)) { _field = F_NONE; _say("HermOS needs this folder under its name.", true); return; }
			_old = _name = _e[_cur].name;
		} else _name = Str<256>(leaf(_free_name(_dir.s, f == F_NEW_DIR ? "New folder" : "New text.txt").s));
		_npos = _name.n;
	}
	void _end_name()
	{
		Field const f = _field;
		while (_name.n && _name.s[_name.n - 1] == ' ') _name.s[--_name.n] = 0;
		if (!_name.n || same(_name.s, ".") || same(_name.s, "..")) { _say("Please type a name.", true); return; }
		if (_name.s[0] == '.') { _say("A name that starts with a point would be hidden.", true); return; }
		if (f == F_RENAME && same(_name.s, _old.s)) { _field = F_NONE; return; }
		Path const p = join(_dir.s, _name.s);
		if (host.exists(p.s)) { _say("There is already something with this name.", true); return; }
		bool ok = f == F_NEW_DIR ? host.make_dir(p.s) : f == F_NEW_FILE ? host.write(p.s, "", 0) : host.move(join(_dir.s, _old.s).s, p.s);
		if (!ok) { _say("The disk refused it.", true); return; }
		_field = F_NONE; Str<256> const n = _name; _load(n.s);
	}
	void _take(bool cut)
	{
		_clips = 0; int refused = 0;
		for (int i = 0; i < _n; i++) if (_sel[i]) { if (cut && fixed(_path(i).s)) { refused++; continue; } if (_clips < MAX_CLIP) _clip[_clips++] = _path(i); }
		_cut = cut;
		if (refused) _say("Folders that HermOS needs can be copied, but not moved.", true);
		else if (_clips) { Str<200> m; if (_clips == 1) m.add("\xe2\x80\x9c").add(leaf(_clip[0].s)).add("\xe2\x80\x9d"); else m.num(_clips).add(" things"); m.add(cut ? " will be moved. Open the new place, then Paste." : " will be copied. Open the new place, then Paste."); _say(m.s); }
	}
	bool _add_jobs(Path const &from, Path const &to, int depth)
	{
		if (depth > 24 || _jobs >= MAX_JOBS) return false;
		Path const up = parent(from.s); char const *l = leaf(from.s);
		/* is it a folder? */
		Entry *es = (Entry *)_scan; if (!es) es = (Entry *)(_scan = host.alloc(sizeof(Entry)*MAX));
		unsigned k = host.entries(up.s, es, MAX); bool dir = false, found = false; uint64_t size = 0;
		for (unsigned i = 0; i < k; i++) if (same(es[i].name.s, l)) { dir = es[i].dir; size = es[i].size; found = true; }
		return found && _add(from, to, dir, size, depth);
	}
	void *_scan = nullptr;
	bool _add(Path const &from, Path const &to, bool dir, uint64_t size, int depth)
	{
		if (_jobs >= MAX_JOBS) return false;
		Job &j = _job[_jobs++]; j.from = from; j.to = to; j.dir = dir; j.size = size; _bytes += size;
		return !dir || _expand(from, to, depth);
	}
	/* a folder always comes before what is in it; deleting goes backwards */
	bool _expand(Path const from, Path const to, int depth)
	{
		if (depth > 24) return false;
		Entry *es = (Entry *)_scan; if (!es) es = (Entry *)(_scan = host.alloc(sizeof(Entry)*MAX));
		unsigned const k = host.entries(from.s, es, MAX); int const first = _jobs;
		if (k >= MAX) return false;
		for (unsigned i = 0; i < k; i++) {
			if (_jobs >= MAX_JOBS) return false;
			Job &j = _job[_jobs++]; j.from = join(from.s, es[i].name.s); j.to = join(to.s, es[i].name.s); j.dir = es[i].dir; j.size = es[i].size; _bytes += j.size;
		}
		int const last = _jobs;
		for (int i = first; i < last; i++) if (_job[i].dir && !_expand(_job[i].from, _job[i].to, depth + 1)) return false;
		return true;
	}
	void _paste()
	{
		if (!_clips || _work) return;
		if (_cut) {
			int moved = 0; Str<256> last;
			for (int i = 0; i < _clips; i++) {
				if (same(parent(_clip[i].s).s, _dir.s)) continue;
				if (starts(_dir.s, _clip[i].s) && (_dir.s[_clip[i].n] == 0 || _dir.s[_clip[i].n] == '/')) { _say("A folder cannot be moved into itself.", true); continue; }
				Path const to = _free_name(_dir.s, leaf(_clip[i].s));
				if (host.move(_clip[i].s, to.s)) { moved++; last = Str<256>(leaf(to.s)); } else _say("The disk refused it.", true);
			}
			_clips = 0; _load(moved ? last.s : nullptr); return;
		}
		_jobs = _at = _copied = 0; _off = _bytes = _done = 0;
		for (int i = 0; i < _clips; i++) {
			if (starts(_dir.s, _clip[i].s) && (_dir.s[_clip[i].n] == 0 || _dir.s[_clip[i].n] == '/')) { _say("A folder cannot be copied into itself.", true); _jobs = 0; return; }
			Path const to = _free_name(_dir.s, leaf(_clip[i].s));
			if (!host.exists(_clip[i].s)) { _say("It is not there any more.", true); _jobs = 0; return; }
			if (!_add_jobs(_clip[i], to, 0)) { _say("That is too much at once. Please copy it in smaller parts.", true); _jobs = 0; return; }
		}
		_work = W_COPY;
	}
	/* where things in the trash came from */
	static constexpr char const *ORIGINS = "Home/Trash/.origins";
	void _remember(char const *name, char const *from)
	{
		size_t g = 0; host.read(ORIGINS, _buf, CHUNK - 2000, g);
		size_t const ln = len(name), lf = len(from); if (g + ln + lf + 2 > CHUNK) g = 0;
		for (size_t i = 0; i < ln; i++) _buf[g++] = name[i];
		_buf[g++] = '\t';
		for (size_t i = 0; i < lf; i++) _buf[g++] = from[i];
		_buf[g++] = '\n'; host.write(ORIGINS, _buf, g);
	}
	Path _origin(char const *name)
	{
		size_t g = 0; Path r; host.read(ORIGINS, _buf, CHUNK, g); size_t const ln = len(name);
		for (size_t i = 0; i < g; ) {
			size_t e = i; while (e < g && _buf[e] != '\n') e++;
			bool m = i + ln < e && _buf[i + ln] == '\t'; for (size_t k = 0; m && k < ln; k++) m = _buf[i + k] == name[k];
			if (m) r = Path().add(_buf + i + ln + 1, e - i - ln - 1);
			i = e + 1;
		}
		return r;
	}
	void _to_trash()
	{
		int ok = 0, kept = 0; bool failed = false;
		for (int i = 0; i < _n; i++) if (_sel[i]) {
			Path const from = _path(i); if (fixed(from.s)) { kept++; continue; }
			Path const to = _free_name("Home/Trash", _e[i].name.s);
			if (host.move(from.s, to.s)) { ok++; _remember(leaf(to.s), from.s); } else failed = true;
		}
		_load();
		if (failed) _say("The disk refused it.", true);
		else if (kept) _say("HermOS needs this folder. It stays.", true);
		else if (ok) { Str<200> m; if (ok > 1) m.num(ok).add(" things moved to the trash."); else m.add("Moved to the trash."); _say(m.s); }
	}
	void _restore()
	{
		int ok = 0; Path last;
		for (int i = 0; i < _n; i++) if (_sel[i]) {
			Path o = _origin(_e[i].name.s); Path d = o.n ? parent(o.s) : Path("Home/Documents");
			if (!host.exists(d.s)) d = Path("Home/Documents");
			Path const to = _free_name(d.s, o.n ? leaf(o.s) : _e[i].name.s);
			if (host.move(_path(i).s, to.s)) { ok++; last = d; }
		}
		_load();
		if (ok) { Str<200> m("Put back into "); m.add(last.s); _say(m.s); } else _say("The disk refused it.", true);
	}
	void _delete_now(bool all)
	{
		_jobs = _at = 0; _off = _bytes = _done = 0; bool ok = true;
		for (int i = 0; i < _n; i++) if (all || _sel[i]) ok = ok && _add(_path(i), Path(), _e[i].dir, 0, 0);
		if (!ok) { _say("That is too much at once. Please delete it in smaller parts.", true); _jobs = 0; return; }
		if (all && same(_dir.s, "Home/Trash") && host.exists(ORIGINS)) host.remove(ORIGINS);
		_at = _jobs; _work = W_DELETE;
	}
	void _open(int i)
	{
		if (i < 0) return;
		Path const p = _path(i); Kind const k = kind(_e[i]);
		if (k == DIR) { _go(p.s); return; }
		if (_trash()) { _say("It is in the trash. Put it back first: right click, Put back."); return; }
		if (k == AUDIO || k == VIDEO) { if (!host.open_with("lyra", p.s)) _say("Lira plays what is in Videos, Music and Downloads.", true); return; }
		if (k == PDF) { if (!host.open_with("notes", p.s)) _say("Notes opens PDF files in Documents and Downloads.", true); return; }
		if (k == IMAGE) { _say("HermOS has no program for pictures yet."); return; }
		if (k == ARCHIVE) { _say("HermOS has no program for archives yet."); return; }
		_open_text(p);
	}
	void _do(Action a)
	{
		switch (a) {
		case OPEN:     _open(_cur); break;
		case RENAME:   _begin_name(F_RENAME); break;
		case CUT:      _take(true); break;
		case COPY:     _take(false); break;
		case PASTE:    if (_trash()) _say("Nothing can be pasted into the trash.", true); else _paste(); break;
		case TRASH:    if (_selected()) { if (_trash()) _do(DELETE); else _to_trash(); } break;
		case RESTORE:  _restore(); break;
		case DELETE:   { int const k = _selected(); if (!k || _work) break; _ask = DELETE; _question.clear(); if (k == 1 && _cur >= 0) _question.add("Delete \xe2\x80\x9c").add(_e[_cur].name.s).add("\xe2\x80\x9d for good?"); else _question.add("Delete ").num(k).add(" things for good?"); break; }
		case EMPTY:    if (_n && !_work) { _ask = EMPTY; _question = Str<200>("Empty the trash? Everything in it is deleted for good."); } break;
		case NEW_DIR:  if (!_trash()) _begin_name(F_NEW_DIR); break;
		case NEW_FILE: if (!_trash()) _begin_name(F_NEW_FILE); break;
		case SHOW:     _list = !_list; _top = 0; if (_cur >= 0) _reveal(); break;
		case ALL:      for (int i = 0; i < _n; i++) _sel[i] = true; if (_n && _cur < 0) _cur = 0; break;
		case NONE:     break;
		}
	}

	/* ---- work in small steps ---- */
	bool _step()
	{
		if (_work == W_DELETE) {
			for (int k = 0; k < 20 && _at > 0; k++) if (!host.remove(_job[--_at].from.s) && host.exists(_job[_at].from.s)) { _work = IDLE; _load(); _say("The disk refused it.", true); return true; }
			if (!_at) { _work = IDLE; _load(); _say("Deleted."); }
			return true;
		}
		if (_at >= _jobs) { Str<256> const l(_jobs ? leaf(_job[0].to.s) : ""); bool const here = _jobs && same(parent(_job[0].to.s).s, _dir.s); _work = IDLE; _load(here ? l.s : nullptr); _say("Copied."); return true; }
		Job &j = _job[_at];
		if (j.dir) { if (!host.exists(j.to.s) && !host.make_dir(j.to.s)) return _stop("The disk refused it."); _at++; return true; }
		if (!_off) { if (host.exists(j.to.s) && !_started) { _at++; return true; } if (!_started && !host.write(j.to.s, "", 0)) return _stop("The disk refused it."); _started = true; }
		size_t g = 0;
		if (!host.read_at(j.from.s, _off, _buf, CHUNK, g)) return _stop("It cannot be read.");
		if (g && !host.append(j.to.s, _buf, g)) return _stop("There is no more room on the disk.");
		_off += g; _done += g;
		if (g < CHUNK) {
			if (_off < j.size) return _stop("It could not be read to the end.");
			_at++; _off = 0; _started = false;
		}
		return true;
	}
	bool _started = false;
	bool _stop(char const *why)
	{
		/* half a file is worse than none */
		if (_work == W_COPY && _started && _at < _jobs) host.remove(_job[_at].to.s);
		_work = IDLE; _started = false; _off = 0; _load(); _say(why, true); return true;
	}

	/* ---- text ---- */
	void _open_text(Path const &p)
	{
		size_t g = 0;
		if (!host.read(p.s, _t, TEXT, g)) { _say("It cannot be read.", true); return; }
		if (g >= TEXT) { _say("This file is too large for the text editor.", true); return; }
		bool text = true;
		for (size_t i = 0; i < g && text; ) {                                 /* valid UTF-8 without control characters */
			uint8_t const c = uint8_t(_t[i]); int const l = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 0;
			if (!l || i + size_t(l) > g || (c < 32 && c != '\n' && c != '\t' && c != '\r')) { text = false; break; }
			for (int k = 1; k < l; k++) if (!utf8_cont(_t[i + size_t(k)])) text = false;
			i += size_t(l);
		}
		if (!text) { _say("This is not a text. HermOS has no program for it yet."); return; }
		_len = g; _t[g] = 0; _file = p; _edit = true; _dirty = false; _pos = _mark = 0; _ttop = 0; _laid = false; _goal = -1; _msg.clear();
	}
	bool _save_text() { if (!_dirty) return true; if (!host.write(_file.s, _t, _len)) { _say("Not saved: the disk refused it.", true); _edited = host.ms(); return false; } _dirty = false; return true; }
	void _close_text() { if (!_save_text()) return; _edit = false; Str<256> const n(leaf(_file.s)); _load(n.s); }
	size_t _a() const { return _pos < _mark ? _pos : _mark; }
	size_t _b() const { return _pos < _mark ? _mark : _pos; }
	void _put(char const *s, size_t l)
	{
		size_t const a = _a(), b = _b(); if (_len - (b - a) + l >= TEXT) { _say("The text is full.", true); return; }
		size_t const rest = _len - b;
		if (l > b - a) for (size_t i = rest; i-- > 0; ) _t[a + l + i] = _t[b + i]; else for (size_t i = 0; i < rest; i++) _t[a + l + i] = _t[b + i];
		for (size_t i = 0; i < l; i++) _t[a + i] = s[i];
		_len = _len - (b - a) + l; _t[_len] = 0; _pos = _mark = a + l; _dirty = true; _laid = false; _edited = host.ms(); _goal = -1; _show_cursor();
	}
	size_t _pv(size_t p) const { if (p) do p--; while (p && utf8_cont(_t[p])); return p; }
	size_t _nx(size_t p) const { if (p < _len) do p++; while (p < _len && utf8_cont(_t[p])); return p; }
	static constexpr float TPX = 15, TLH = 22;
	float _adv(int cp) { if (cp == '\t') return 32; if (cp < 32) return 0; int a, l; float &v = _aw[cp < 0x530 ? cp : 0]; if (cp >= 0x530 || v == 0) { stbtt_GetCodepointHMetrics(&_f.reg.info, cp, &a, &l); v = float(a)*stbtt_ScaleForMappingEmToPixels(&_f.reg.info, 1)*TPX + 1e-5f; } return v; }
	float _aw[0x530] { };
	void _lay()
	{
		if (_laid) return;
		_lines = 0; size_t a = 0, sp = 0, p = 0; float x = 0, xs = 0; bool have = false;
		auto out = [&] (size_t f, size_t t) { if (_lines < MAX_LINES) _ln[_lines++] = { unsigned(f), unsigned(t) }; };
		while (p < _len) {
			if (_t[p] == '\n') { out(a, p); a = ++p; x = 0; have = false; continue; }
			char const *q = _t + p; int const cp = Scene::utf8_next(q); float const w = _adv(cp);
			if (x + w > _wrap && p > a && cp != ' ') { if (have) { out(a, sp); a = sp; x -= xs; } else { out(a, p); a = p; x = 0; } have = false; }
			x += w; p = size_t(q - _t); if (cp == ' ') { sp = p; xs = x; have = true; }
		}
		out(a, _len); _laid = true;
	}
	int _line_of(size_t p) { _lay(); int r = 0; for (int i = 0; i < _lines && _ln[i].a <= p; i++) r = i; return r; }
	float _x_of(int i, size_t p) { float x = 0; char const *q = _t + _ln[i].a; while (size_t(q - _t) < p && size_t(q - _t) < _ln[i].b) x += _adv(Scene::utf8_next(q)); return x; }
	size_t _at_x(int i, float gx) { float x = 0; size_t p = _ln[i].a; while (p < _ln[i].b) { char const *q = _t + p; float const w = _adv(Scene::utf8_next(q)); if (x + w/2 > gx) break; x += w; p = size_t(q - _t); } if (p == _ln[i].b && p > _ln[i].a && i + 1 < _lines && _ln[i + 1].a == p) p = _pv(p); return p; }
	void _show_cursor() { if (_wrap <= 0) return; float const y = float(_line_of(_pos))*TLH; if (y < _ttop) _ttop = y; if (_th > TLH && y + TLH > _ttop + _th) _ttop = y + TLH - _th; }
	size_t _point(float x, float y) { _lay(); int i = int((y - _tr.y - 8 + _ttop)/TLH); if (i < 0) i = 0; if (i >= _lines) i = _lines - 1; return _at_x(i, x - _tr.x - 12); }

	/* ---- drawing ---- */
	static void poly(Ui &u, float x, float y, float k, float const (*p)[2], int n, Rgba c)
	{ Scene::Poly o; for (int i = 0; i < n; i++) o.add((x + p[i][0]*k)*u.s, (y + p[i][1]*k)*u.s); o.finish(); Scene::fill_poly(u.c, o, Scene::Solid { c }); }

	/* a small sign, 24 units wide, in the middle of a folder or a sheet */
	static void sign(Ui &u, char const *what, float cx, float cy, float k, Rgba c)
	{
		auto L = [&] (float a, float b, float d, float e, float t = 2.2f) { u.line(cx + a*k, cy + b*k, cx + d*k, cy + e*k, t*k, c); };
		auto O = [&] (float a, float b, float r) { Scene::fill_circle(u.c, (cx + a*k)*u.s, (cy + b*k)*u.s, r*k*u.s, c); };
		if (same(what, "Music") || same(what, "audio")) { O(-6, 7, 3.6f); O(6, 5, 3.6f); L(-3, 7, -3, -8); L(9, 5, 9, -10); L(-3, -8, 9, -10, 3.4f); }
		else if (same(what, "Videos") || same(what, "video")) { static float const t[3][2] = { { -6, -9 }, { 10, 0 }, { -6, 9 } }; poly(u, cx, cy, k, t, 3, c); }
		else if (same(what, "Pictures") || same(what, "image")) { static float const m[5][2] = { { -12, 9 }, { -4, -5 }, { 1, 2 }, { 5, -2 }, { 12, 9 } }; poly(u, cx, cy, k, m, 2, c); static float const a[3][2] = { { -12, 9 }, { -4, -5 }, { 4, 9 } }, b[3][2] = { { 0, 9 }, { 6, -1 }, { 12, 9 } }; poly(u, cx, cy, k, a, 3, c); poly(u, cx, cy, k, b, 3, c); O(6, -7, 2.6f); (void)m; }
		else if (same(what, "Downloads")) { L(0, -10, 0, 4, 2.8f); L(-6, -1, 0, 5, 2.8f); L(6, -1, 0, 5, 2.8f); L(-9, 10, 9, 10, 2.8f); }
		else if (same(what, "Documents") || same(what, "text")) { L(-8, -7, 8, -7); L(-8, -1, 8, -1); L(-8, 5, 3, 5); }
		else if (same(what, "Notes")) { L(-7, 7, 6, -6, 3.2f); L(-9, 9.5f, -7, 7, 2); L(8, -8, 9, -9, 3.2f); }
		else if (same(what, "Calendar")) { u.stroke({ cx - 9*k, cy - 7*k, 18*k, 16*k }, 2*k, 1.8f*k, c); L(-9, -2, 9, -2, 1.8f); L(-4, -10, -4, -6); L(4, -10, 4, -6); O(0, 4, 2); }
		else if (same(what, "Trash")) { L(-8, -7, 8, -7); L(-3, -10, 3, -10); L(-6, -6, -5, 9); L(6, -6, 5, 9); L(-5, 9, 5, 9); L(0, -3, 0, 6, 1.6f); }
		else if (same(what, "Home")) { L(-10, 0, 0, -9); L(10, 0, 0, -9); L(-7, -2, -7, 9); L(7, -2, 7, 9); L(-7, 9, 7, 9); }
		else if (same(what, "archive")) { for (int i = 0; i < 4; i++) { L(i & 1 ? 0.f : -3.f, float(i*5 - 9), i & 1 ? 3.f : 0.f, float(i*5 - 9), 3); } O(0, 9, 2.4f); }
	}
	/* a folder, 'w' units wide, 0.8 w high */
	static void folder(Ui &u, float x, float y, float w, char const *what, bool dim = false)
	{
		float const h = w*0.78f, a = dim ? 0.55f : 1;
		u.grad({ x, y, w*0.46f, h*0.4f }, w*0.06f, Rgba { 214, 104, 28, a }, Rgba { 170, 74, 16, a });
		u.grad({ x, y + h*0.12f, w, h*0.8f }, w*0.07f, Rgba { 196, 88, 20, a }, Rgba { 140, 58, 12, a });
		u.grad({ x + w*0.07f, y + h*0.18f, w*0.86f, h*0.3f }, w*0.03f, Rgba { 252, 240, 224, a }, Rgba { 224, 204, 180, a });
		u.grad({ x, y + h*0.28f, w, h*0.72f }, w*0.07f, Rgba { 255, 172, 84, a }, Rgba { 222, 104, 24, a });
		u.line(x + w*0.05f, y + h*0.295f, x + w*0.95f, y + h*0.295f, w*0.018f, Rgba { 255, 222, 176, 0.9f*a });
		if (what) sign(u, what, x + w/2, y + h*0.645f, w/64, Rgba { 116, 44, 6, 0.92f*a });
	}
	static void sheet(Ui &u, float x, float y, float w, Kind k, char const *name, bool dim = false)
	{
		struct Look { Rgba c; char const *s; }; static Look const l[] = { { { 0, 0, 0, 1 }, "" }, { { 120, 150, 190, 1 }, "text" }, { { 72, 160, 120, 1 }, "image" }, { { 208, 62, 48, 1 }, "" }, { { 160, 92, 200, 1 }, "audio" }, { { 60, 120, 214, 1 }, "video" }, { { 190, 150, 60, 1 }, "archive" }, { { 130, 134, 144, 1 }, "" } };
		float const pw = w*0.66f, h = w*0.84f, px = x + (w - pw)/2, a = dim ? 0.55f : 1; Rgba c = l[k].c; c.a = a;
		u.grad({ px, y, pw, h }, w*0.06f, Rgba { 246, 243, 238, a }, Rgba { 214, 210, 204, a });
		float const f = w*0.17f; static float const cut[3][2] = { { 0, 0 }, { 1, 1 }, { 1, 0 } }, fold[3][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 } };
		poly(u, px + pw - f, y - 0.4f, f + 0.6f, cut, 3, Col::bg); poly(u, px + pw - f, y, f, fold, 3, Rgba { 176, 170, 162, a });
		if (l[k].s[0]) sign(u, l[k].s, px + pw/2, y + h*0.45f, w/70, c);
		else if (k == PDF) u.textc(u.f.semi, px + pw/2, y + h*0.27f, w*0.22f, c, "PDF");
		Str<8> e; char const *x0 = ext(name); if (*x0) for (x0++; *x0 && e.n < 5; x0++) e.chr(*x0 >= 'a' && *x0 <= 'z' ? char(*x0 - 32) : *x0);
		u.fill({ px, y + h*0.76f, pw, h*0.24f }, w*0.05f, c); if (e.n) u.textc(u.f.semi, px + pw/2, y + h*0.785f, w*0.135f, Rgba { 255, 255, 255, a }, e.s);
	}
	static void icon(Ui &u, float x, float y, float w, Entry const &e, char const *dir, bool dim)
	{
		if (!e.dir) { sheet(u, x, y, w, kind(e), e.name.s, dim); return; }
		folder(u, x, y + w*0.03f, w, same(dir, "Home") && fixed(join(dir, e.name.s).s) ? e.name.s : nullptr, dim);
	}

	/* a name below its icon: two lines, the second one is cut */
	static void label(Ui &u, float cx, float y, float w, char const *t, Rgba c)
	{
		if (u.width(u.f.med, 13, t) <= w) { u.textc(u.f.med, cx, y, 13, c, t); return; }
		Str<256> a; char const *p = t, *brk = nullptr; size_t bn = 0;
		while (*p) { char const *q = p; Scene::utf8_next(q); Str<256> n = a; n.add(p, size_t(q - p)); if (u.width(u.f.med, 13, n.s) > w) break; a = n; p = q; if (p[-1] == ' ' || p[-1] == '-' || p[-1] == '_') { brk = p; bn = a.n; } }
		if (brk && bn > 3) { a.s[a.n = bn] = 0; p = brk; }
		u.textc(u.f.med, cx, y, 13, c, a.s); float const r = u.width(u.f.med, 13, p); if (r <= w) u.textc(u.f.med, cx, y + 16, 13, c, p); else u.textcut(u.f.med, cx - w/2, y + 16, 13, c, p, w);
	}

	static constexpr float CW = 116, CH = 118, LH = 36;
	void _reveal()
	{
		float const h = _list ? LH : CH, y = _list ? float(_cur)*LH : float(_cur/_cols)*CH;
		if (y < _top) _top = y; if (_area_h > h && y + h > _top + _area_h) _top = y + h - _area_h;
	}
	void _field_box(Ui &u, Rect r)
	{
		u.fill(r, 6, Rgba { 14, 15, 18, 1 }); u.stroke(r, 6, 1.4f, Col::accent); u.hit(ID_FIELD, r);
		Str<256> head; head.add(_name.s, _npos); float const hw = u.width(u.f.med, 13.5f, head.s), max = r.w - 16; float off = hw > max ? hw - max : 0;
		Str<256> stem; stem.add(_name.s, size_t(ext(_name.s) - _name.s));
		if (_all && _name.n) u.fill({ r.x + 6, r.y + 5, Scene::minf(u.width(u.f.med, 13.5f, stem.s) + 4, r.w - 12), r.h - 10 }, 3, Rgba { 150, 74, 20, 1 });
		char const *t = _name.s; while (off > 0 && *t) { char const *q = t; Scene::utf8_next(q); Str<8> one; one.add(t, size_t(q - t)); off -= u.width(u.f.med, 13.5f, one.s); t = q; }
		u.textcut(u.f.med, r.x + 8, r.y + r.h/2 - 8.5f, 13.5f, Col::text, t, max + 6);
		if (!_all) { Str<256> vis; if (t < _name.s + _npos) vis.add(t, size_t(_name.s + _npos - t)); float const x = r.x + 8 + u.width(u.f.med, 13.5f, vis.s); u.line(x, r.y + 6, x, r.y + r.h - 6, 1.4f, Col::light); }
	}

	void draw(Ui &u) override
	{
		if (_edit) { _draw_text(u); return; }
		float const m = 12, sw = u.w > 640 ? 164 : 0, x = m + (sw ? sw + 12 : 0), W = u.w - x - m;

		/* the list of files first, everything around it covers what sticks out */
		float const top = m + 50, foot = 30; Rect const area { x, top, W, u.h - top - m - foot }; _area_h = area.h - 12;
		u.hit(ID_AREA, area);
		bool const typing_new = _field == F_NEW_DIR || _field == F_NEW_FILE; int const shift_ = typing_new ? 1 : 0;
		_cols = int((W - 8)/CW); if (_cols < 1) _cols = 1;
		float const cw = (W - 8)/float(_cols); int const total = _n + shift_;
		_content = _list ? float(total)*LH : float((total + _cols - 1)/_cols)*CH;
		if (_top > _content - _area_h) _top = _content - _area_h; if (_top < 0) _top = 0;
		auto cell = [&] (int i) { return _list ? Rect { x + 4, area.y + 6 + float(i)*LH - _top, W - 14, LH - 2 } : Rect { x + 4 + float(i % _cols)*cw, area.y + 6 + float(i/_cols)*CH - _top, cw - 6, CH - 6 }; };
		if (typing_new) {
			Rect const r = cell(0); Entry e; e.dir = _field == F_NEW_DIR; e.name = _name;
			if (_list) { icon(u, r.x + 8, r.y + 4, 28, e, "", false); _field_box(u, { r.x + 46, r.y + 3, Scene::minf(r.w - 60, 340), 28 }); }
			else { u.stroke(r, 10, 1.3f, Col::accent); icon(u, r.x + r.w/2 - 30, r.y + 8, 60, e, "", false); _field_box(u, { r.x + 4, r.y + 66, r.w - 8, 30 }); }
		}
		for (int i = 0; i < _n; i++) {
			Rect const r = cell(i + shift_); if (r.y + r.h < area.y || r.y > area.y + area.h) continue;
			Entry const &e = _e[i]; bool const over = !_menu_open && r.in(u.mx, u.my) && area.in(u.mx, u.my), ren = _field == F_RENAME && i == _cur;
			if (_sel[i]) { u.fill(r, 10, Rgba { 66, 40, 22, 1 }); u.stroke(r, 10, 1.2f, Col::accent); } else if (over) u.fill(r, 10, Rgba { 30, 32, 38, 1 });
			bool dim = false; if (_cut) for (int k = 0; k < _clips; k++) if (same(_clip[k].s, _path(i).s)) dim = true;
			if (_list) {
				icon(u, r.x + 8, r.y + 4, 28, e, _dir.s, dim);
				if (ren) _field_box(u, { r.x + 46, r.y + 3, Scene::minf(r.w - 60, 340), 28 }); else u.textcut(u.f.med, r.x + 50, r.y + 8, 14, Col::text, e.name.s, r.w - 50 - 190);
				if (r.w > 330 && !ren) { u.text(u.f.reg, r.x + r.w - 170, r.y + 9, 13, Col::dim, kind_name(kind(e))); if (!e.dir) u.textr(u.f.reg, r.x + r.w - 10, r.y + 9, 13, Col::dim, size_text(e.size).s); }
			} else {
				icon(u, r.x + r.w/2 - 30, r.y + 8, 60, e, _dir.s, dim);
				if (ren) _field_box(u, { r.x + 4, r.y + 66, r.w - 8, 30 }); else label(u, r.x + r.w/2, r.y + 68, r.w - 10, e.name.s, _sel[i] ? Rgba { 255, 246, 236, 1 } : Col::text);
			}
			Rect v = r; if (v.y < area.y) { v.h -= area.y - v.y; v.y = area.y; } if (v.y + v.h > area.y + area.h) v.h = area.y + area.h - v.y;
			if (!ren) u.hit(ID_ENTRY + i, v);
		}
		if (!_n && !typing_new) {
			char const *what = _trash() ? "Trash" : leaf(_dir.s); folder(u, area.x + area.w/2 - 40, area.y + area.h/2 - 78, 80, what, true);
			u.textc(u.f.med, area.x + area.w/2, area.y + area.h/2 + 4, 16, Col::text, _trash() ? "The trash is empty" : "This folder is empty");
			if (!_trash()) u.textc(u.f.reg, area.x + area.w/2, area.y + area.h/2 + 28, 13.5f, Col::dim, "Right click here for a new folder or a new text");
		}
		if (_content > _area_h) { float const bh = Scene::maxf(area.h*_area_h/_content, 26); u.fill({ x + W - 6, area.y + (area.h - bh)*_top/(_content - _area_h), 4, bh }, 2, Rgba { 110, 100, 92, 1 }); }

		/* frame around the files */
		u.fill({ 0, 0, u.w, top }, 0, Col::bg); u.fill({ 0, area.y + area.h, u.w, u.h - area.y - area.h }, 0, Col::bg); u.fill({ 0, 0, x, u.h }, 0, Col::bg);
		u.line(x, top - 1, x + W, top - 1, 1, Col::line);

		if (sw) {
			Rect const p { m, m, sw, u.h - 2*m }; u.fill(p, 12, Col::panel); u.stroke(p, 12, 1, Col::line); float y = p.y + 10;
			for (int i = 0; i < PLACES; i++, y += 38) {
				if (i == PLACES - 1) { u.line(p.x + 14, y + 4, p.x + sw - 14, y + 4, 1, Col::line); y += 10; }
				Rect const r { p.x + 8, y, sw - 16, 34 }; bool const on = same(_dir.s, place(i).dir) || (i == PLACES - 1 && _trash());
				if (on) { u.fill(r, 8, Rgba { 60, 36, 20, 1 }); u.stroke(r, 8, 1.2f, Col::accent); } else if (r.in(u.mx, u.my) && !_menu_open) u.fill(r, 8, Col::raised);
				sign(u, place(i).name, r.x + 20, r.y + 17, 0.72f, on ? Col::light : Col::accent); u.text(on ? u.f.semi : u.f.med, r.x + 40, r.y + 8, 14.5f, Col::text, place(i).name); u.hit(ID_PLACE + i, r);
			}
		}

		/* bar: back, path, buttons */
		auto arrow = [&] (int id, float bx, int way, bool on) { Rect const r { bx, m, 36, 36 }; u.button(id, r, "", Ui::PLAIN); Rgba const c = on ? Col::light : Rgba { 90, 88, 86, 1 }; float const cx = r.x + 18, cy = r.y + 18;
			if (way == 0) { u.line(cx + 3, cy - 7, cx - 4, cy, 2.2f, c); u.line(cx - 4, cy, cx + 3, cy + 7, 2.2f, c); } else { u.line(cx - 7, cy + 3, cx, cy - 4, 2.2f, c); u.line(cx, cy - 4, cx + 7, cy + 3, 2.2f, c); } };
		arrow(ID_BACK, x, 0, _backs > 0); arrow(ID_UP, x + 42, 1, !same(_dir.s, "Home"));
		float bx = x + W - 36; { Rect const r { bx, m, 36, 36 }; u.button(ID_VIEW, r, "", Ui::PLAIN);
			if (_list) for (int i = 0; i < 4; i++) u.fill({ r.x + 10 + float(i & 1)*9, r.y + 10 + float(i >> 1)*9, 7, 7 }, 1.5f, Col::light); else for (int i = 0; i < 3; i++) u.line(r.x + 10, r.y + 12 + float(i)*6, r.x + 26, r.y + 12 + float(i)*6, 2, Col::light); }
		if (_trash()) { bx -= 124; u.button(ID_EMPTY_TRASH, { bx, m, 116, 36 }, "Empty trash", Ui::PLAIN, 14); }
		else { bx -= 92; u.button(ID_NEW_FILE, { bx, m, 84, 36 }, "+ Text", Ui::PLAIN, 14); bx -= 104; u.button(ID_NEW_DIR, { bx, m, 98, 36 }, "+ Folder", Ui::PRIMARY, 14); }
		{
			/* the path, each part can be clicked; the front is left out when there is no room */
			char const *part[32]; int parts = 0; for (char const *p = _dir.s; parts < 32; ) { part[parts++] = p; while (*p && *p != '/') p++; if (!*p) break; p++; }
			auto text = [&] (int i) { Str<256> t; char const *p = part[i]; while (*p && *p != '/') t.chr(*p++); return t; };
			float room = bx - (x + 92) - 8; int first = parts - 1; float w = u.width(u.f.semi, 16, text(first).s) + 12;
			while (first > 0 && w + u.width(u.f.semi, 16, text(first - 1).s) + 26 < room) { first--; w += u.width(u.f.semi, 16, text(first).s) + 26; }
			float px = x + 92;
			for (int i = first; i < parts; i++) { Str<256> const t = text(i); float const tw = Scene::minf(u.width(u.f.semi, 16, t.s), room); Rect const r { px - 4, m + 4, tw + 8, 28 }; bool const last = i == parts - 1;
				if (!last && r.in(u.mx, u.my)) u.fill(r, 6, Col::raised); u.textcut(u.f.semi, px, m + 8, 16, last ? Col::text : Col::dim, t.s, room); u.hit(ID_CRUMB + i, r); px += tw + 10; if (!last) { u.text(u.f.reg, px, m + 8, 16, Rgba { 110, 100, 92, 1 }, "/"); px += 16; } }
		}

		/* foot */
		float const fy = u.h - m - 20;
		if (_work) {
			Str<200> t; if (_work == W_COPY) { t.add("Copying ").add(_at < _jobs ? leaf(_job[_at].from.s) : ""); } else t.add("Deleting\xe2\x80\xa6");
			float const part = _work == W_COPY ? (_bytes ? float(double(_done)/double(_bytes)) : _jobs ? float(_at)/float(_jobs) : 0) : _jobs ? 1 - float(_at)/float(_jobs) : 0;
			u.textcut(u.f.med, x + 2, fy, 13, Col::light, t.s, W - 330); Rect const b { x + W - 310, fy + 4, 200, 8 }; u.fill(b, 4, Col::raised); u.fill({ b.x, b.y, Scene::maxf(200*Scene::clampf(part, 0, 1), 6), 8 }, 4, Col::accent); u.button(ID_CANCEL, { x + W - 96, fy - 5, 96, 28 }, "Cancel", Ui::PLAIN, 13);
		} else if (_msg.n && host.ms() < _msg_until) u.textcut(u.f.med, x + 2, fy, 13, _warn ? Col::warn : Col::light, _msg.s, W - 8);
		else {
			Str<200> t; int const k = _selected(); uint64_t b = 0; for (int i = 0; i < _n; i++) if (_sel[i]) b += _e[i].size;
			if (k == 1 && _cur >= 0) { t.add(_e[_cur].name.s).add("   ").add(kind_name(kind(_e[_cur]))); if (!_e[_cur].dir) t.add(", ").add(size_text(_e[_cur].size).s); }
			else if (k) { t.num(k).add(" selected"); if (b) t.add(", ").add(size_text(b).s); }
			else { t.num(_n).add(_n == 1 ? " item" : " items"); if (!host.persistent()) t.add("   Live system: files are lost when the computer is switched off"); }
			u.textcut(u.f.reg, x + 2, fy, 13, Col::dim, t.s, W - 8);
		}

		if (_menu_open) _draw_menu(u);
		if (_ask) {
			u.fill({ 0, 0, u.w, u.h }, 0, Rgba { 6, 7, 9, 0.6f }); u.hit(ID_BLOCK, { 0, 0, u.w, u.h });
			float const qw = Scene::minf(u.w - 40, 460); Rect const r { (u.w - qw)/2, u.h/2 - 76, qw, 152 }; u.fill(r, 14, Rgba { 28, 29, 34, 1 }); u.stroke(r, 14, 1.4f, Col::accent);
			if (u.width(u.f.semi, 16, _question.s) <= qw - 40) u.textc(u.f.semi, u.w/2, r.y + 30, 16, Col::text, _question.s); else u.textcut(u.f.semi, r.x + 20, r.y + 30, 15, Col::text, _question.s, qw - 40);
			u.textc(u.f.reg, u.w/2, r.y + 58, 13.5f, Col::dim, "This cannot be undone.");
			u.button(ID_NO, { r.x + 24, r.y + 94, (qw - 60)/2, 38 }, "Keep"); u.button(ID_YES, { r.x + 36 + (qw - 60)/2, r.y + 94, (qw - 60)/2, 38 }, "Delete", Ui::PRIMARY);
		}
	}
	void _draw_menu(Ui &u)
	{
		float const w = 216, h = 14 + float(_items)*34; float x = _menu_x, y = _menu_y; if (x + w > u.w - 6) x = u.w - 6 - w; if (y + h > u.h - 6) y = u.h - 6 - h; if (y < 6) y = 6;
		u.fill({ x + 3, y + 5, w, h }, 12, Rgba { 0, 0, 0, 0.45f }); u.fill({ x, y, w, h }, 12, Rgba { 30, 31, 36, 1 }); u.stroke({ x, y, w, h }, 12, 1.2f, Rgba { 150, 92, 44, 1 });
		for (int i = 0; i < _items; i++) { Rect const r { x + 6, y + 7 + float(i)*34, w - 12, 33 }; bool const over = _menu[i].on && r.in(u.mx, u.my); if (over) u.fill(r, 7, Rgba { 92, 50, 20, 1 }); u.text(u.f.med, r.x + 12, r.y + 8, 14, !_menu[i].on ? Rgba { 104, 104, 108, 1 } : _menu[i].a == DELETE ? Col::warn : Col::text, _menu[i].label); u.hit(ID_MENU + i, r); }
	}
	void _draw_text(Ui &u)
	{
		float const m = 12; _tr = { m, m + 50, u.w - 2*m, u.h - 2*m - 50 - 28 }; _th = _tr.h - 16;
		if (_wrap != _tr.w - 34) { _wrap = _tr.w - 34; _laid = false; } _lay();
		float const content = float(_lines)*TLH; if (_ttop > content - _th) _ttop = content - _th; if (_ttop < 0) _ttop = 0;
		u.fill(_tr, 0, Rgba { 17, 19, 23, 1 }); size_t const a = _a(), b = _b(); int const cl = _line_of(_pos);
		for (int i = int(_ttop/TLH); i < _lines; i++) {
			float const y = _tr.y + 8 + float(i)*TLH - _ttop; if (y > _tr.y + _tr.h) break; float const x = _tr.x + 12;
			if (a != b && _ln[i].b >= a && _ln[i].a < b) { float const x0 = _x_of(i, a > _ln[i].a ? a : _ln[i].a), x1 = b > _ln[i].b ? _x_of(i, _ln[i].b) + 5 : _x_of(i, b); if (x1 > x0) u.fill({ x + x0, y, x1 - x0, TLH }, 2, Rgba { 112, 60, 22, 1 }); }
			/* parts between tabs */
			size_t p = _ln[i].a; float tx = x; while (p < _ln[i].b) { size_t e = p; while (e < _ln[i].b && _t[e] != '\t' && e - p < 230) e = _nx(e); if (e > p) { Str<256> s; for (size_t k = p; k < e; k++) if (_t[k] != '\r') s.chr(_t[k]); u.text(u.f.reg, tx, y + 2, TPX, Col::text, s.s); tx += u.width(u.f.reg, TPX, s.s); } if (e < _ln[i].b && _t[e] == '\t') { tx += 32; e++; } p = e; }
			if (i == cl) { float const cx = x + _x_of(i, _pos); u.line(cx, y + 2, cx, y + TLH - 2, 1.5f, Col::light); }
		}
		u.fill({ 0, 0, u.w, _tr.y }, 0, Col::bg); u.fill({ 0, _tr.y + _tr.h, u.w, u.h }, 0, Col::bg); u.stroke(_tr, 2, 1, Col::line); u.hit(ID_TEXT, _tr);
		if (content > _th) { float const bh = Scene::maxf(_tr.h*_th/content, 26); u.fill({ _tr.x + _tr.w - 7, _tr.y + (_tr.h - bh)*_ttop/(content - _th), 4, bh }, 2, Rgba { 110, 100, 92, 1 }); }
		u.button(ID_CLOSE, { m, m, 92, 36 }, "Close", Ui::PRIMARY, 14.5f); u.textcut(u.f.semi, m + 106, m + 9, 16, Col::text, leaf(_file.s), u.w - 2*m - 120);
		if (_msg.n && host.ms() < _msg_until) u.text(u.f.med, m + 2, u.h - m - 18, 13, _warn ? Col::warn : Col::light, _msg.s); else u.text(u.f.reg, m + 2, u.h - m - 18, 13, Col::dim, _dirty ? "Is saved in a moment" : "Saved");
	}

	/* ---- mouse and keyboard ---- */
	void _fill_menu(bool on_entry)
	{
		_items = 0; auto add = [&] (Action a, char const *l, bool on = true) { _menu[_items++] = { a, l, on }; }; int const k = _selected(); bool const lock = k == 1 && _cur >= 0 && fixed(_path(_cur).s);
		if (_trash()) { if (on_entry) { add(RESTORE, "Put back"); add(DELETE, "Delete for good"); } else { add(EMPTY, "Empty trash", _n > 0); add(SHOW, _list ? "Show as icons" : "Show as list"); } return; }
		if (on_entry) { add(OPEN, "Open", k == 1); add(CUT, "Cut", !lock); add(COPY, "Copy"); add(RENAME, "Rename", k == 1 && !lock); add(TRASH, "Move to trash", !lock); }
		else { add(NEW_DIR, "New folder"); add(NEW_FILE, "New text"); add(PASTE, "Paste", _clips > 0 && !_work); add(ALL, "Select all", _n > 0); add(SHOW, _list ? "Show as icons" : "Show as list"); }
	}
	void menu(int id, float x, float y) override
	{
		if (_edit || _ask) return;
		if (_field) _field = F_NONE;
		if (id >= ID_MENU && id < ID_ENTRY) { _menu_open = false; return; }
		bool const on = id >= ID_ENTRY && id - ID_ENTRY < _n; if (!on && id != ID_AREA) { _menu_open = false; return; }
		if (on) { if (!_sel[id - ID_ENTRY]) _only(id - ID_ENTRY); _cur = id - ID_ENTRY; } else { for (int i = 0; i < _n; i++) _sel[i] = false; _cur = -1; }
		_fill_menu(on); _menu_x = x; _menu_y = y; _menu_open = true;
	}
	void click(int id, float x, float y) override
	{
		if (_edit) { if (id == ID_CLOSE) _close_text(); else if (id == ID_TEXT) { _pos = _point(x, y); if (!shift) _mark = _pos; _goal = -1; } return; }
		if (_ask) { Action const a = _ask; if (id == ID_YES) { _ask = NONE; _delete_now(a == EMPTY); } else if (id == ID_NO) _ask = NONE; return; }
		if (_menu_open) { _menu_open = false; if (id >= ID_MENU && id < ID_MENU + _items) { if (_menu[id - ID_MENU].on) _do(_menu[id - ID_MENU].a); } return; }
		if (id == ID_FIELD) { _all = false; _npos = _name.n; return; }
		if (_field) { Field const f = _field; _end_name(); if (_field) { _field = F_NONE; (void)f; } if (id >= ID_ENTRY) return; }      /* the order has changed */
		if (id >= ID_ENTRY && id - ID_ENTRY < _n) {
			int const i = id - ID_ENTRY; uint64_t const now = host.ms();
			if (ctrl) { _sel[i] = !_sel[i]; _cur = i; _last_id = -1; return; }
			if (shift && _cur >= 0) { int const a = _cur < i ? _cur : i, b = _cur < i ? i : _cur; for (int k = 0; k < _n; k++) _sel[k] = k >= a && k <= b; return; }
			if (_last_id == i && now - _last_click < 500) { _last_id = -1; _open(i); return; }
			_last_id = i; _last_click = now; _only(i); return;
		}
		_last_id = -1;
		if (id >= ID_PLACE && id < ID_PLACE + PLACES) { _go(place(id - ID_PLACE).dir); return; }
		if (id >= ID_CRUMB && id < ID_CRUMB + 32) { Path p; int k = id - ID_CRUMB; for (char const *c = _dir.s; *c; c++) { if (*c == '/' && !k--) break; p.chr(*c); } _go(p.s); return; }
		switch (id) {
		case ID_BACK:     if (_backs) { Path const d = _back[--_backs]; _go(d.s, false); } break;
		case ID_UP:       _go_up(); break;
		case ID_NEW_DIR:  _top = 0; _do(NEW_DIR); break;
		case ID_NEW_FILE: _top = 0; _do(NEW_FILE); break;
		case ID_VIEW:     _do(SHOW); break;
		case ID_EMPTY_TRASH: _do(EMPTY); break;
		case ID_CANCEL:   if (_work) _stop(_work == W_COPY ? "Stopped. What was finished stays." : "Stopped."); break;
		case ID_AREA:     for (int i = 0; i < _n; i++) _sel[i] = false; _cur = -1; break;
		}
	}
	void drag(float x, float y) override { if (_edit && _tr.in(x, y)) _pos = _point(x, y); }
	void wheel(int d) override { if (_edit) _ttop -= float(d)*TLH*3; else if (!_menu_open && !_ask) _top -= float(d)*(_list ? LH*3 : CH/2); }

	void _name_key(Key_event k)
	{
		auto clear = [&] { Str<256> const e(ext(_name.s)); _name = e; _npos = 0; _all = false; };
		auto del = [&] (size_t a, size_t b) { for (size_t i = b; i <= _name.n; i++) _name.s[a + i - b] = _name.s[i]; _name.n -= b - a; _npos = a; };
		switch (k.key) {
		case Key::ENTER: _end_name(); return;
		case Key::ESC:   _field = F_NONE; return;
		case Key::BACKSPACE: if (_all) { clear(); return; } if (_npos) { size_t a = _npos; do a--; while (a && utf8_cont(_name.s[a])); del(a, _npos); } return;
		case Key::DEL:       if (_all) { clear(); return; } if (_npos < _name.n) { size_t b = _npos; do b++; while (b < _name.n && utf8_cont(_name.s[b])); size_t const a = _npos; del(a, b); } return;
		case Key::LEFT:  if (_all) _npos = 0; else if (_npos) do _npos--; while (_npos && utf8_cont(_name.s[_npos])); _all = false; return;
		case Key::RIGHT: if (_all) _npos = _name.n; else if (_npos < _name.n) do _npos++; while (_npos < _name.n && utf8_cont(_name.s[_npos])); _all = false; return;
		case Key::HOME:  _npos = 0; _all = false; return;
		case Key::END:   _npos = _name.n; _all = false; return;
		case Key::CHAR: {
			if (k.ctrl) { if ((k.cp | 32) == 'a') _all = true; return; }
			if (k.cp == '/' || k.cp == '\\') { _say("A name cannot contain / or \\.", true); return; }
			if (_all) { Str<256> const e(ext(_name.s)); _name = e; _npos = 0; _all = false; }      /* the ending stays */
			char b[4]; unsigned const l = utf8_put(k.cp, b); if (_name.n + l > 200) return;
			for (size_t i = _name.n + 1; i-- > _npos; ) _name.s[i + l] = _name.s[i];
			for (unsigned i = 0; i < l; i++) _name.s[_npos + i] = b[i];
			_name.n += l; _npos += l; return; }
		default: return;
		}
	}
	void _text_key(Key_event k)
	{
		auto move = [&] (size_t p) { _pos = p; if (!k.shift) _mark = p; _show_cursor(); }; bool const sel = _pos != _mark;
		if (k.key != Key::UP && k.key != Key::DOWN && k.key != Key::PGUP && k.key != Key::PGDN) _goal = -1;
		if (k.ctrl && k.key == Key::CHAR) switch (k.cp | 32) {
			case 'a': _mark = 0; _pos = _len; return;
			case 's': if (_save_text()) _say("Saved."); return;
			case 'c': case 'x': if (sel) { _clipt_n = 0; if (!_tclip) _tclip = (char *)host.alloc(TEXT); for (size_t i = _a(); i < _b(); i++) _tclip[_clipt_n++] = _t[i]; if ((k.cp | 32) == 'x') _put("", 0); } return;
			case 'v': if (_clipt_n) _put(_tclip, _clipt_n); return;
			default: return;
		}
		switch (k.key) {
		case Key::CHAR:  { char b[4]; unsigned const l = utf8_put(k.cp, b); _put(b, l); return; }
		case Key::ENTER: _put("\n", 1); return;
		case Key::TAB:   _put("\t", 1); return;
		case Key::BACKSPACE: if (!sel) _mark = _pv(_pos); if (_pos != _mark) _put("", 0); return;
		case Key::DEL:       if (!sel) _mark = _nx(_pos); if (_pos != _mark) _put("", 0); return;
		case Key::LEFT:  move(sel && !k.shift ? _a() : _pv(_pos)); return;
		case Key::RIGHT: move(sel && !k.shift ? _b() : _nx(_pos)); return;
		case Key::HOME:  move(k.ctrl ? 0 : _ln[_line_of(_pos)].a); return;
		case Key::END:   { int const i = _line_of(_pos); move(k.ctrl ? _len : _at_x(i, 1e9f)); return; }
		case Key::UP: case Key::DOWN: case Key::PGUP: case Key::PGDN: {
			int i = _line_of(_pos); if (_goal < 0) _goal = _x_of(i, _pos); float const g = _goal; int const page = int(_th/TLH) - 1;
			i += k.key == Key::UP ? -1 : k.key == Key::DOWN ? 1 : k.key == Key::PGUP ? -page : page;
			move(i < 0 ? 0 : i >= _lines ? _len : _at_x(i, g)); _goal = g; return; }
		case Key::ESC: _close_text(); return;
		}
	}
	char *_tclip = nullptr; size_t _clipt_n = 0;
	void key(Key_event k) override
	{
		if (_edit) { _text_key(k); return; }
		if (_ask) { if (k.key == Key::ESC) _ask = NONE; return; }
		if (_field) { _name_key(k); return; }
		if (_menu_open) { if (k.key == Key::ESC) _menu_open = false; return; }
		auto to = [&] (int i) { if (!_n) return; if (i < 0) i = 0; if (i >= _n) i = _n - 1; _only(i); _reveal(); }; int const row = _list ? 1 : _cols;
		switch (k.key) {
		case Key::ENTER: if (!k.repeat) _open(_cur); return;
		case Key::BACKSPACE: _go_up(); return;
		case Key::DEL:   if (!k.repeat) _do(TRASH); return;
		case Key::LEFT:  to(_cur - 1); return;
		case Key::RIGHT: to(_cur + 1); return;
		case Key::UP:    to(_cur < 0 ? 0 : _cur - row < 0 ? _cur : _cur - row); return;
		case Key::DOWN:  to(_cur < 0 ? 0 : _cur + row); return;
		case Key::HOME:  to(0); return;
		case Key::END:   to(_n - 1); return;
		case Key::PGUP:  to(_cur - row*4); return;
		case Key::PGDN:  to(_cur + row*4); return;
		case Key::ESC:   if (_clips) { _clips = 0; _msg.clear(); } else { for (int i = 0; i < _n; i++) _sel[i] = false; _cur = -1; } return;
		case Key::CHAR:
			if (k.ctrl) switch (k.cp | 32) { case 'a': _do(ALL); return; case 'c': _do(COPY); return; case 'x': _do(CUT); return; case 'v': _do(PASTE); return; case 'n': _do(NEW_DIR); return; case 'r': _do(RENAME); return; default: return; }
			/* a letter goes to the next name that starts with it */
			for (int n = 1; n <= _n; n++) { int const i = ((_cur < 0 ? -1 : _cur) + n) % _n; if (k.cp < 128 && low(_e[i].name.s[0]) == low(char(k.cp))) { to(i); break; } }
			return;
		default: return;
		}
	}
	bool tick() override
	{
		if (_work) { uint64_t const t = host.ms(); do _step(); while (_work && host.ms() - t < 40); return true; }
		uint64_t const now = host.ms(); bool r = false;
		if (_edit && _dirty && now - _edited > 900) { _save_text(); r = true; }
		if (_msg.n && now >= _msg_until) { _msg.clear(); r = true; }
		return r;
	}
	unsigned tick_ms() const override { return _work ? 10 : 300; }
	void close() override { if (_edit) _save_text(); }
};

} /* namespace App */
#endif /* _HERMOS_APP__FILES_H_ */
