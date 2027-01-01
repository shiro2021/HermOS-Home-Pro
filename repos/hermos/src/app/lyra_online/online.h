/*
 * \brief  Searches PeerTube and the Internet Archive for Lyra, and finds the file she plays
 *
 * libcurl and the C library only; the host test (src/test/lyra_online_host) runs the same code against
 * the real services. Pictures from the internet are decoded here, not in Lyra: she gets plain points
 * of a fixed size.
 */
#ifndef _LYRA_ONLINE__ONLINE_H_
#define _LYRA_ONLINE__ONLINE_H_

#include "../file_fetch/load.h"
#include "json.h"
#include <stdio.h>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#include <stb_image.h>

namespace Online {

	enum { HITS = 24, TW = 288, TH = 162, MAX_JSON = 6*1024*1024, MAX_PICTURE = 3*1024*1024 };

	struct Hit  { std::string id { }, title { }, who { }, where { }, picture { }; long long seconds { 0 }; };
	struct File { std::string url { }; uint64_t size { 0 }; std::string ending { "mp4" }; };
	struct Work
	{
		std::string ca { }; bool (*go_on)(void *) { nullptr }; void *ctx { nullptr }; char const *why { "ok" };
		bool test { false };      /* host test behind a proxy */
	};

	/* one answer that fits into the memory: a list, or a picture */
	struct Box { std::string &b; size_t max; Work &w; };
	static inline size_t box_take(char *d, size_t s, size_t n, void *p) { Box &b = *static_cast<Box *>(p); if (b.b.size() + s*n > b.max) return 0; b.b.append(d, s*n); return s*n; }
	static inline int    box_look(void *p, curl_off_t, curl_off_t, curl_off_t, curl_off_t) { Box &b = *static_cast<Box *>(p); return b.w.go_on && !b.w.go_on(b.w.ctx); }
	static inline bool get(Work &w, std::string const &url, size_t max, std::string &body)
	{
		Box box { body, max, w }; body.clear(); std::string none; Page_fetch::Context net { .body = none };
		CURL *c = curl_easy_init(); w.why = "no_network"; if (!c) return false;
		curl_easy_setopt(c, CURLOPT_URL, url.c_str());
		curl_easy_setopt(c, CURLOPT_USERAGENT, "HermOS-Lyra/1.0 (https://github.com/shiro2021/HermOS-Home-Pro)");
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https"); curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
		curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L); curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L); curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
		if (!w.ca.empty()) curl_easy_setopt(c, CURLOPT_CAINFO, w.ca.c_str());
		curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L); curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L); curl_easy_setopt(c, CURLOPT_TIMEOUT, 25L);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, box_take); curl_easy_setopt(c, CURLOPT_WRITEDATA, &box);
		curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L); curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, box_look); curl_easy_setopt(c, CURLOPT_XFERINFODATA, &box);
		if (!w.test) { curl_easy_setopt(c, CURLOPT_NOPROXY, "*"); curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, Page_fetch::open_socket); curl_easy_setopt(c, CURLOPT_OPENSOCKETDATA, &net); }
		CURLcode const r = curl_easy_perform(c); long http = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http); curl_easy_cleanup(c);
		w.why = r == CURLE_PEER_FAILED_VERIFICATION ? "bad_certificate" : r != CURLE_OK ? "no_network" : http == 429 ? "too_many" : http >= 200 && http < 300 ? "ok" : "server";
		return !strcmp(w.why, "ok");
	}

	static inline bool letter(char c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'); }
	static inline std::string escape(std::string const &s)
	{ std::string o; char b[4]; for (char c : s) if (letter(c) || (c && strchr("-_.~", c))) o += c; else { snprintf(b, sizeof b, "%%%02X", (unsigned)(unsigned char)c); o += b; } return o; }

	/* one line, no control characters, complete letters, not too long */
	static inline std::string line(std::string const &s, size_t max)
	{
		std::string o;
		for (size_t i = 0; i < s.size(); ) {
			unsigned char const u = (unsigned char)s[i]; size_t const l = u < 0x80 ? 1 : u >> 5 == 6 ? 2 : u >> 4 == 14 ? 3 : u >> 3 == 30 ? 4 : 0;
			bool ok = l && i + l <= s.size(); for (size_t k = 1; ok && k < l; k++) ok = ((unsigned char)s[i + k] & 0xc0) == 0x80;
			if (!ok) { i++; continue; }
			if (o.size() + l > max) break;
			if (u < 32 || u == 127) o += ' '; else o.append(s, i, l);
			i += l;
		}
		while (!o.empty() && o.back() == ' ') o.pop_back();
		return o;
	}
	static inline bool word_ok(std::string const &h, char const *more) { if (h.empty() || h.size() > 200 || h[0] == '.') return false; for (char c : h) if (!letter(c) && !(c && strchr(more, c))) return false; return true; }
	static inline bool host_ok(std::string const &h) { return word_ok(h, ".-:") && h.find('.') != std::string::npos; }
	static inline bool secure(std::string const &u) { return !u.compare(0, 8, "https://"); }

	/* PeerTube: its own search engine knows the films of about a thousand servers */
	static inline bool peertube(Work &w, std::string const &text, bool music, unsigned page, unsigned count, std::vector<Hit> &out)
	{
		std::string b; Json::Value j;
		if (!get(w, "https://sepiasearch.org/api/v1/search/videos?search=" + escape(text) + "&start=" + std::to_string(page*count) + "&count=" + std::to_string(count) + "&nsfw=false&isLive=false&sort=-match" + (music ? "&categoryOneOf=1" : ""), MAX_JSON, b)) return false;
		if (!Json::parse(b, j)) { w.why = "server"; return false; }
		for (Json::Value const &v : j["data"].list) {
			Hit h; std::string const url = v["url"].text, id = v["uuid"].text; if (!secure(url)) continue;
			std::string const host = url.substr(8, url.find('/', 8) - 8); if (!host_ok(host) || !word_ok(id, "-")) continue;
			h.id = "p " + host + " " + id; h.title = line(v["name"].text, 150); h.who = line(v["channel"]["displayName"].text, 60); h.where = line(host, 40); h.seconds = v["duration"].number(); h.picture = v["thumbnailUrl"].text;
			/* the smallest that fills a card */
			long long best = 0; for (Json::Value const &t : v["thumbnails"].list) { long long const x = t["width"].number(); if (x >= 270 && x <= 900 && (!best || x < best) && secure(t["fileUrl"].text)) { best = x; h.picture = t["fileUrl"].text; } }
			if (!h.title.empty()) out.push_back(h);
		}
		return true;
	}

	/* the Internet Archive: only collections that everybody may play */
	static inline bool archive(Work &w, std::string const &text, bool music, unsigned page, unsigned count, std::vector<Hit> &out)
	{
		std::string all, x; auto word = [&] { if (!x.empty() && x != "AND" && x != "OR" && x != "NOT") { if (!all.empty()) all += " AND "; all += x; } x.clear(); };
		for (char c : text) if (letter(c) || (unsigned char)c >= 0x80) x += c; else word();
		word(); if (all.empty()) return true;
		std::string const q = "(title:(" + all + ") OR creator:(" + all + ") OR subject:(" + all + ")) AND " + (music ? "mediatype:audio AND collection:(netlabels OR etree)" : "mediatype:movies AND collection:(feature_films OR short_films OR prelinger OR animationandcartoons)");
		std::string b; Json::Value j;
		if (!get(w, "https://archive.org/advancedsearch.php?q=" + escape(q) + "&fl%5B%5D=identifier&fl%5B%5D=title&fl%5B%5D=creator&sort%5B%5D=downloads+desc&rows=" + std::to_string(count) + "&page=" + std::to_string(page + 1) + "&output=json", MAX_JSON, b)) return false;
		if (!Json::parse(b, j)) { w.why = "server"; return false; }
		for (Json::Value const &v : j["response"]["docs"].list) {
			Hit h; std::string const id = v["identifier"].text; if (!word_ok(id, "._-")) continue;
			h.id = "a archive.org " + id; h.title = line(v["title"].first(), 150); h.who = line(v["creator"].first(), 60); h.where = "Internet Archive"; h.picture = "https://archive.org/services/img/" + id;
			if (!h.title.empty()) out.push_back(h);
		}
		return true;
	}

	static inline bool search(Work &w, std::string const &text, bool music, unsigned page, std::vector<Hit> &out)
	{
		std::vector<Hit> a, b; bool const x = peertube(w, text, music, page, HITS*2/3, a); char const *const why = w.why;
		if (w.go_on && !w.go_on(w.ctx)) return false;
		bool const y = archive(w, text, music, page, HITS/3, b);
		for (size_t i = 0, k = 0; (i < a.size() || k < b.size()) && out.size() < HITS; ) { for (int n = 0; n < 2 && i < a.size(); n++) out.push_back(a[i++]); if (k < b.size()) out.push_back(b[k++]); }
		w.why = x || y ? "ok" : why;
		return x || y;
	}

	/* the file to play: a film up to 720 lines, music as small as there is */
	static inline bool locate(Work &w, std::string const &id, bool music, File &f)
	{
		size_t const sp = id.find(' ', 2); w.why = "server"; if (id.size() < 5 || id[1] != ' ' || sp == std::string::npos) return false;
		std::string const host = id.substr(2, sp - 2), name = id.substr(sp + 1); if (!host_ok(host) || !word_ok(name, "._-")) return false;
		std::string body; Json::Value j;
		if (id[0] == 'p') {
			if (!get(w, "https://" + host + "/api/v1/videos/" + name, MAX_JSON, body)) return false;
			if (!Json::parse(body, j)) { w.why = "server"; return false; }
			long long best = -1;
			auto look = [&] (Json::Value const &l) { for (Json::Value const &v : l.list) {
				long long const r = v["resolution"]["id"].number(); std::string const u = v["fileUrl"].text; if (!secure(u) || (r == 0 && !music)) continue;
				if (best < 0 || (music ? r < best : r <= 720 ? best > 720 || r > best : best > 720 && r < best)) { best = r; f.url = u; f.size = uint64_t(v["size"].number()); } } };
			look(j["files"]); if (f.url.empty()) for (Json::Value const &p : j["streamingPlaylists"].list) look(p["files"]);
		} else {
			if (!get(w, "https://archive.org/metadata/" + name, MAX_JSON, body)) return false;
			if (!Json::parse(body, j)) { w.why = "server"; return false; }
			for (Json::Value const &v : j["files"].list) {
				std::string const n = v["name"].text; size_t const d = n.rfind('.'); std::string e = d == std::string::npos ? "" : n.substr(d + 1); for (char &c : e) if (c >= 'A' && c <= 'Z') c = char(c + 32);
				uint64_t const s = uint64_t(v["size"].number()); if (!s || (music ? e != "mp3" && e != "ogg" : e != "mp4" && e != "ogv")) continue;
				if (music ? !f.url.empty() : s > 900ull*1024*1024 || s <= f.size) continue;      /* the first piece; the best film below 900 MB */
				f.url = "https://archive.org/download/" + name; for (size_t i = 0; i <= n.size(); ) { size_t const x = n.find('/', i), l = x == std::string::npos ? n.size() : x; f.url += "/" + escape(n.substr(i, l - i)); i = l + 1; }
				f.size = s; f.ending = e; }
		}
		if (f.url.empty()) { w.why = "no_file"; return false; }
		w.why = "ok"; return true;
	}

	/* a picture of any size into the fixed size of a card. Format: width, height, a number, points */
	static inline bool card(std::string const &jpeg, std::vector<uint32_t> &out)
	{
		int w = 0, h = 0, n = 0; stbi_uc const *const d = (stbi_uc const *)jpeg.data(); int const l = int(jpeg.size());
		if (!stbi_info_from_memory(d, l, &w, &h, &n) || w < 8 || h < 8 || w > 4096 || h > 4096) return false;
		stbi_uc *const p = stbi_load_from_memory(d, l, &w, &h, &n, 3); if (!p) return false;
		int cw = w, ch = h; if (cw*TH > ch*TW) cw = ch*TW/TH; else ch = cw*TH/TW;
		int const x0 = (w - cw)/2, y0 = (h - ch)/2; out.assign(size_t(TW)*TH + 3, 0); out[0] = TW; out[1] = TH;
		for (int y = 0; y < TH; y++) for (int x = 0; x < TW; x++) {
			unsigned q[3] { }; for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) { stbi_uc const *s = p + 3*(size_t(y0 + (y*3 + a)*ch/(TH*3))*size_t(w) + size_t(x0 + (x*3 + b)*cw/(TW*3))); for (int c = 0; c < 3; c++) q[c] += s[c]; }
			out[size_t(y)*TW + size_t(x) + 3] = (q[0]/9) << 16 | (q[1]/9) << 8 | q[2]/9; }
		stbi_image_free(p); return true;
	}
}

#endif /* _LYRA_ONLINE__ONLINE_H_ */
