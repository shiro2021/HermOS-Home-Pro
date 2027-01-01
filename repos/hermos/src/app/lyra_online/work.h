/*
 * \brief  What the two helpers of Lyra do: one looks for films and music, one loads what is played
 *
 * They talk to Lyra through small files in the folder Videos, because she has no network and they have
 * no window. Every file is written aside and renamed, so nobody reads half of one.
 *   .lo-ask     "<nr>\n<music 0|1>\n<page>\n<words>\n"                     Lyra asks for a list
 *   .lo-hits    "<nr> <ok or reason>\n", then id, title, who, where, seconds separated by tabs
 *   .lo-seen    "<nr> <pictures that are there, as 0 and 1, x: does not come>\n"
 *   .lo-p<slot> one picture: width, height, the number of the question, points; slot = page * HITS + place
 *   .lo-get     "<nr>\n<play|keep|stop>\n<id>\n<music 0|1>\n<title>\n"     Lyra asks for a file
 *   .lo-state   "<nr> <look|load|ready|kept|a reason> <have> <size>\n<path>\n"
 */
#ifndef _LYRA_ONLINE__WORK_H_
#define _LYRA_ONLINE__WORK_H_
#include "online.h"
#include <dirent.h>

namespace Online {

	struct Place { std::string videos { "/home/Videos" }, music { "/home/Music" }, ca { "/etc/ssl/ca-bundle.crt" }; bool test { false }; };

	static inline void nap(long ms) { struct timespec const ts { ms/1000, (ms % 1000)*1000000 }; nanosleep(&ts, nullptr); }
	static inline uint64_t clock_ms() { struct timespec t { }; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec)*1000 + uint64_t(t.tv_nsec)/1000000; }

	static inline std::vector<std::string> lines(std::string const &path)
	{
		std::vector<std::string> v; std::string s; int const fd = open(path.c_str(), O_RDONLY); if (fd < 0) return v;
		char b[1024]; ssize_t n; while (s.size() < 8192 && (n = read(fd, b, sizeof b)) > 0) s.append(b, size_t(n));
		close(fd); for (size_t i = 0, e; (e = s.find('\n', i)) != std::string::npos; i = e + 1) v.push_back(s.substr(i, e - i));
		return v;
	}
	static inline bool put(std::string const &path, void const *d, size_t n)
	{
		std::string const t = path + ".tmp"; int const fd = open(t.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600); if (fd < 0) return false;
		size_t done = 0; while (done < n) { ssize_t const w = write(fd, (char const *)d + done, n - done); if (w <= 0) break; done += size_t(w); }
		close(fd); if (done == n && !rename(t.c_str(), path.c_str())) return true;
		unlink(t.c_str()); return false;
	}
	static inline bool put(std::string const &path, std::string const &s) { return put(path, s.data(), s.size()); }
	static inline std::string first_word(std::string const &path) { auto const v = lines(path); return v.empty() ? "" : v[0].substr(0, v[0].find(' ')); }

	/* ---- the one who looks ---- */
	struct Finder
	{
		Place const at; Work w { }; std::string nr { }, last { }; uint64_t looked { 0 };
		Finder(Place const &p) : at(p) { w.ca = at.ca; w.test = at.test; w.ctx = this; w.go_on = [] (void *c) { return static_cast<Finder *>(c)->_same(); }; last = first_word(at.videos + "/.lo-hits"); }
		bool _same() { uint64_t const t = clock_ms(); if (t - looked < 250) return true; looked = t; return first_word(at.videos + "/.lo-ask") == nr; }

		struct Shot { Box *box; std::string body; CURL *c; size_t i; };
		/* all pictures of a list at once, at most six at a time */
		void _pictures(std::vector<Hit> const &h, unsigned page)
		{
			std::string seen(h.size(), '0'), none; Page_fetch::Context net { .body = none }; CURLM *m = curl_multi_init(); if (!m) return;
			curl_multi_setopt(m, CURLMOPT_MAX_TOTAL_CONNECTIONS, 6L); std::vector<Shot> s(h.size());
			for (size_t i = 0; i < h.size(); i++) {
				CURL *c = s[i].c = curl_easy_init(); s[i].i = i; s[i].box = nullptr; if (!c || !secure(h[i].picture)) { if (c) curl_easy_cleanup(c); s[i].c = nullptr; continue; }
				s[i].box = new Box { s[i].body, MAX_PICTURE, w };
				curl_easy_setopt(c, CURLOPT_URL, h[i].picture.c_str()); curl_easy_setopt(c, CURLOPT_USERAGENT, "HermOS-Lyra/1.0 (https://github.com/shiro2021/HermOS-Home-Pro)");
				curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https"); curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https"); curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L); curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
				curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L); curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L); if (!at.ca.empty()) curl_easy_setopt(c, CURLOPT_CAINFO, at.ca.c_str());
				curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L); curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L); curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L); curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
				curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, box_take); curl_easy_setopt(c, CURLOPT_WRITEDATA, s[i].box); curl_easy_setopt(c, CURLOPT_PRIVATE, &s[i]);
				if (!at.test) { curl_easy_setopt(c, CURLOPT_NOPROXY, "*"); curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, Page_fetch::open_socket); curl_easy_setopt(c, CURLOPT_OPENSOCKETDATA, &net); }
				curl_multi_add_handle(m, c);
			}
			for (int left = 1; left && _same(); ) {
				if (curl_multi_perform(m, &left) != CURLM_OK) break;
				bool more = false; int q = 0;
				while (CURLMsg *x = curl_multi_info_read(m, &q)) {
					if (x->msg != CURLMSG_DONE) continue;
					Shot *p = nullptr; curl_easy_getinfo(x->easy_handle, CURLINFO_PRIVATE, &p); bool const ok = x->data.result == CURLE_OK; std::vector<uint32_t> out;
					if (ok && card(p->body, out)) { out[2] = uint32_t(strtoul(nr.c_str(), nullptr, 10)); if (put(at.videos + "/.lo-p" + std::to_string(page*HITS + p->i), out.data(), out.size()*4)) { seen[p->i] = '1'; more = true; } }
					std::string().swap(p->body); }
				if (more) put(at.videos + "/.lo-seen", nr + " " + seen + "\n");
				if (left) curl_multi_poll(m, nullptr, 0, 200, nullptr);
			}
			for (char &c : seen) if (c == '0') c = 'x';      /* these do not come */
			put(at.videos + "/.lo-seen", nr + " " + seen + "\n");
			for (Shot &x : s) if (x.c) { curl_multi_remove_handle(m, x.c); curl_easy_cleanup(x.c); delete x.box; }
			curl_multi_cleanup(m);
		}
		/* looks once; true: something was asked. 'said' gets how it ended, never what was looked for */
		bool step(char const *&said, size_t &count)
		{
			auto const q = lines(at.videos + "/.lo-ask"); if (q.size() < 4 || q[0].empty() || q[0] == last) return false;
			nr = last = q[0]; looked = clock_ms(); unsigned const page = unsigned(strtoul(q[2].c_str(), nullptr, 10)) % 3; std::vector<Hit> h; bool const ok = search(w, q[3], q[1] == "1", page, h); said = w.why; count = h.size();
			if (!_same()) { said = "another question"; return true; }
			std::string out = nr + " " + (ok ? "ok" : w.why) + "\n"; for (Hit const &x : h) out += x.id + "\t" + x.title + "\t" + x.who + "\t" + x.where + "\t" + std::to_string(x.seconds) + "\n";
			put(at.videos + "/.lo-hits", out); if (ok && !h.empty()) _pictures(h, page);
			return true;
		}
	};

	/* ---- the one who loads ---- */
	struct Loader
	{
		Place const at; Work w { }; std::string nr { }, last { }, path { }, shown { }; bool keep { false }; uint64_t looked { 0 }, told { 0 }, have { 0 }, size { 0 };
		Loader(Place const &p) : at(p)
		{
			w.ca = at.ca; w.test = at.test; w.ctx = this; w.go_on = [] (void *c) { return static_cast<Loader *>(c)->_same(); }; last = first_word(at.videos + "/.lo-state"); 
			_sweep(at.videos); _sweep(at.music);
		}
		/* what was only watched goes when the next one comes */
		static void _sweep(std::string const &dir)
		{ std::vector<std::string> v; if (DIR *d = opendir(dir.c_str())) { while (struct dirent const *e = readdir(d)) if (!strncmp(e->d_name, ".lo-film", 8)) v.push_back(e->d_name); closedir(d); } for (auto const &n : v) unlink((dir + "/" + n).c_str()); }
		bool _same() { uint64_t const t = clock_ms(); if (t - looked < 250) return true; looked = t; auto const q = lines(at.videos + "/.lo-get"); if (q.size() > 1 && q[0] == nr && q[1] == "keep") keep = true; return q.size() > 1 && q[0] == nr && q[1] != "stop"; }
		void _tell(char const *s) { told = clock_ms(); put(at.videos + "/.lo-state", nr + " " + s + " " + std::to_string(have) + " " + std::to_string(size) + "\n" + shown + "\n"); }

		static bool _progress(void *p, File_fetch::Job const &j)
		{ Loader &l = *static_cast<Loader *>(p); l.have = j.have; if (j.size) l.size = j.size; if (clock_ms() - l.told > 400) l._tell("load"); return l._same(); }

		/* the address may have changed since; on a break the rest is fetched */
		char const *_load(File const &f)
		{
			File_fetch::Job j; j.url = f.url; j.ca = at.ca; j.ctx = this; j.progress = _progress; j.allow_private = false; j.proxy = at.test; size = f.size;
			unlink(path.c_str()); j.fd = open(path.c_str(), O_RDWR | O_CREAT, 0600); if (j.fd < 0) return "no_folder";
			char const *r = "interrupted";
			for (int fails = 0; fails < 5; ) { uint64_t const before = j.have; r = File_fetch::connect_once(j); if (strcmp(r, "no_network") && strcmp(r, "interrupted")) break; fails = j.have > before ? 0 : fails + 1; for (int i = 0; i < 8 && fails < 5; i++) { nap(200); if (!_same()) { r = "stopped"; fails = 5; } } }
			have = j.have; if (!strcmp(r, "ok") && !j.have) r = "not_found";
			close(j.fd); return r;
		}
		bool step(char const *&said)
		{
			auto const q = lines(at.videos + "/.lo-get");
			if (q.size() < 2 || q[0].empty()) return false;
			if (q[0] == last) {
				if (path.empty()) return false;
				if (q[1] == "stop") { unlink(path.c_str()); path.clear(); said = "stopped"; return true; }
				if (q[1] == "keep" && !keep && q.size() > 4) { keep = true; said = _keep(q[4], q[3] == "1"); return true; }
				return false;
			}
			if (!path.empty()) unlink(path.c_str()); path.clear(); _sweep(at.videos); _sweep(at.music);
			nr = last = q[0]; have = size = 0; keep = false; shown.clear(); looked = clock_ms(); if (q[1] == "stop" || q.size() < 5) { _tell("stopped"); return false; }
			bool const music = q[3] == "1"; _tell("look"); File f { }; if (!locate(w, q[2], music, f)) { said = w.why; _tell(said); return true; }
			std::string const n = ".lo-film" + nr + "." + f.ending; path = (music ? at.music : at.videos) + "/" + n; shown = (music ? "/Music/" : "/Videos/") + n; size = f.size;
			said = _load(f);
			if (strcmp(said, "ok")) { unlink(path.c_str()); path.clear(); if (strcmp(said, "stopped")) _tell(said); return true; }
			size = have; _tell("ready"); if (keep) { keep = false; _same(); } if (keep) said = _keep(q[4], music);
			return true;
		}
		/* it gets its name and stays; the one who plays it goes on with the open file */
		char const *_keep(std::string const &title, bool music)
		{
			std::string n; for (char c : title) n += strchr("/\\:*?\"<>|", c) ? '-' : c; while (!n.empty() && (n[0] == '.' || n[0] == ' ')) n.erase(0, 1);
			n = line(n, 110); if (n.empty()) n = music ? "Music" : "Film"; std::string e = path.substr(path.rfind('.')); if (music && e == ".mp4") e = ".m4a";
			std::string const dir = music ? at.music : at.videos; n = File_fetch::free_name(dir, n + e);
			if (rename(path.c_str(), (dir + "/" + n).c_str())) return "no_folder";
			path.clear(); shown = (music ? "/Music/" : "/Videos/") + n; _tell("kept"); return "kept";
		}
	};
}
#endif
