/*
 * \brief  Download of one file into a folder: Videos, Music, or Downloads
 *
 * libcurl and the C library only; the host test (src/test/file_fetch_host) runs the same code.
 * The file grows as "<name>.part" and gets its name when it is complete, so a half film never looks
 * like a whole one. A broken connection is continued. Nothing is ever overwritten.
 */
#ifndef _FILE_FETCH__LOAD_H_
#define _FILE_FETCH__LOAD_H_

#include "../page_fetch/fetch.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>

namespace File_fetch {

	struct Job
	{
		std::string url { }, dir { }, name { }, ca { };
		bool        allow_private { false };             /* host tests only */
		bool        proxy { false };                     /* host tests only */
		uint64_t    have { 0 }, size { 0 };              /* size 0: the server does not tell */
		int         fd { -1 };
		bool        started { false }, disk_full { false }, page { false }, gone { false }, refused { false };
		uint64_t    first { 0 };                         /* where this connection began */
		CURL       *curl { nullptr };
		Page_fetch::Context net;
		std::string no_body { };
		void       *ctx { nullptr };
		bool      (*progress)(void *, Job const &) { nullptr };      /* false: stop */
		bool        stopped { false };
		Job() : net { .body = no_body } { }
	};

	/* a name that is safe in every folder; a server decides it, so nothing of a path survives */
	static inline std::string safe_name(std::string const &url)
	{
		size_t const cut = url.find_first_of("?#"); std::string p = url.substr(0, cut);
		size_t const host = p.find("://"); size_t const slash = p.rfind('/');
		p = slash == std::string::npos || (host != std::string::npos && slash < host + 3) ? "" : p.substr(slash + 1);
		std::string o;
		auto hex = [] (char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
		for (size_t i = 0; i < p.size(); i++) {
			char c = p[i];
			if (c == '%' && i + 2 < p.size() && hex(p[i + 1]) >= 0 && hex(p[i + 2]) >= 0) { c = char(hex(p[i + 1])*16 + hex(p[i + 2])); i += 2; }
			if (c == '_') c = ' ';
			unsigned char const u = (unsigned char)c;
			o += u < 32 || u == 127 || strchr("/\\:*?\"<>|", c) ? '-' : c;
		}
		/* only complete UTF-8, otherwise the name cannot be shown */
		std::string v;
		for (size_t i = 0; i < o.size(); ) {
			unsigned char const u = (unsigned char)o[i]; size_t const l = u < 0x80 ? 1 : u >> 5 == 6 ? 2 : u >> 4 == 14 ? 3 : u >> 3 == 30 ? 4 : 0;
			bool ok = l && i + l <= o.size(); for (size_t k = 1; ok && k < l; k++) ok = ((unsigned char)o[i + k] & 0xc0) == 0x80;
			if (ok) { v += o.substr(i, l); i += l; } else { v += '-'; i++; }
		}
		while (!v.empty() && (v[0] == '.' || v[0] == ' ')) v.erase(0, 1);
		while (!v.empty() && (v.back() == '.' || v.back() == ' ')) v.pop_back();
		if (v.size() > 120) {                             /* keep the ending */
			size_t const dot = v.rfind('.'); std::string const e = dot != std::string::npos && v.size() - dot < 8 ? v.substr(dot) : "";
			v.resize(120 - e.size()); while (!v.empty() && ((unsigned char)v.back() & 0xc0) == 0x80) v.pop_back();
			if (!v.empty() && (unsigned char)v.back() >= 0xc0) v.pop_back();
			v += e;
		}
		return v.empty() ? "Download" : v;
	}

	static inline char const *folder_of(std::string const &name)
	{
		size_t const dot = name.rfind('.'); std::string e = dot == std::string::npos ? "" : name.substr(dot); for (char &c : e) if (c >= 'A' && c <= 'Z') c = char(c + 32);
		for (char const *x : { ".mp4", ".mkv", ".webm", ".avi", ".mov", ".mpg", ".mpeg", ".m4v", ".ogv" }) if (e == x) return "Videos";
		for (char const *x : { ".mp3", ".flac", ".wav", ".ogg", ".oga", ".opus", ".m4a", ".aac" }) if (e == x) return "Music";
		return "Downloads";
	}

	static inline bool there(std::string const &p) { struct stat s { }; return stat(p.c_str(), &s) == 0; }

	static inline std::string free_name(std::string const &dir, std::string const &name)
	{
		size_t const d = name.rfind('.'); size_t const dot = d == std::string::npos || !d ? name.size() : d; std::string n = name;
		for (int i = 2; there(dir + "/" + n) && i < 10000; i++) n = name.substr(0, dot) + " (" + std::to_string(i) + ")" + name.substr(dot);
		return n;
	}

	static size_t receive(char *data, size_t s, size_t n, void *p)
	{
		Job &j = *static_cast<Job *>(p); size_t const len = s*n;
		long http = 0; curl_easy_getinfo(j.curl, CURLINFO_RESPONSE_CODE, &http);
		if (http >= 400) return len;                      /* the error page is of no use */
		if (!j.started) {
			j.started = true;
			char *type = nullptr; curl_easy_getinfo(j.curl, CURLINFO_CONTENT_TYPE, &type);
			if (type && (!strncasecmp(type, "text/html", 9) || !strncasecmp(type, "application/xhtml", 17))) { j.page = true; return 0; }
			if (j.have && http != 206) { j.have = 0; if (ftruncate(j.fd, 0)) { } }
			lseek(j.fd, off_t(j.have), SEEK_SET);
			curl_off_t more = -1; curl_easy_getinfo(j.curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &more);
			j.size = more >= 0 ? j.have + uint64_t(more) : 0;
		}
		for (size_t done = 0; done < len; ) {
			ssize_t const w = write(j.fd, data + done, len - done);
			if (w <= 0) { j.disk_full = true; return 0; }
			done += size_t(w);
		}
		j.have += len;
		if (j.progress && !j.progress(j.ctx, j)) { j.stopped = true; return 0; }
		return len;
	}

	static int look(void *p, curl_off_t, curl_off_t, curl_off_t, curl_off_t)      /* also while nothing arrives */
	{ Job &j = *static_cast<Job *>(p); if (j.progress && !j.progress(j.ctx, j)) { j.stopped = true; return 1; } return 0; }

	/* ok, no_network, bad_certificate, not_found, a_page, private_address, disk_full, stopped, interrupted */
	static inline char const *connect_once(Job &j)
	{
		CURL *c = curl_easy_init(); if (!c) return "no_network";
		j.curl = c; j.started = false; j.net.allow_private = j.allow_private; j.net.blocked = false; j.first = j.have;
		curl_easy_setopt(c, CURLOPT_URL, j.url.c_str());
		curl_easy_setopt(c, CURLOPT_USERAGENT, "Mozilla/5.0 (compatible; HermOS-Iris/1.0; download)");
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR,       "http,https");
		curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, !strncasecmp(j.url.c_str(), "https", 5) ? "https" : "http,https");
		curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(c, CURLOPT_MAXREDIRS,      8L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
		if (!j.ca.empty()) curl_easy_setopt(c, CURLOPT_CAINFO, j.ca.c_str());
		if (!j.proxy) curl_easy_setopt(c, CURLOPT_NOPROXY, "*");
		curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 200L);
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME,  60L);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
		curl_easy_setopt(c, CURLOPT_WRITEDATA, &j);
		curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
		curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, look);
		curl_easy_setopt(c, CURLOPT_XFERINFODATA, &j);
		if (!j.proxy) { curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, Page_fetch::open_socket); curl_easy_setopt(c, CURLOPT_OPENSOCKETDATA, &j.net); }
		if (j.have) curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, curl_off_t(j.have));

		CURLcode const res = curl_easy_perform(c);
		long http = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
		curl_easy_cleanup(c); j.curl = nullptr;

		if (j.stopped)     return "stopped";
		if (j.net.blocked) return "private_address";
		if (j.page)        return "a_page";
		if (j.disk_full)   return "disk_full";
		/* the server cannot continue: from the beginning */
		if ((res == CURLE_RANGE_ERROR || http == 416) && j.have) { j.have = 0; if (ftruncate(j.fd, 0)) { } return "interrupted"; }
		if (res == CURLE_PEER_FAILED_VERIFICATION) return "bad_certificate";
		if (http >= 500) return "interrupted";
		if (http >= 400) return "not_found";
		if (res == CURLE_OK) return !j.size || j.have == j.size ? "ok" : "interrupted";
		if (res == CURLE_COULDNT_RESOLVE_HOST || res == CURLE_COULDNT_CONNECT) return "no_network";
		if (res == CURLE_URL_MALFORMAT || res == CURLE_UNSUPPORTED_PROTOCOL)   return "not_found";
		return "interrupted";
	}

	/* the whole download; 'wait' pauses between two attempts and returns false to stop */
	template <typename WAIT>
	static inline char const *run(Job &j, WAIT const &wait)
	{
		j.name = free_name(j.dir, j.name);
		std::string const part = j.dir + "/" + j.name + ".part";
		unlink(part.c_str());                             /* left over: its address is not known any more */
		j.fd = open(part.c_str(), O_RDWR | O_CREAT, 0600);
		if (j.fd < 0) return "no_folder";
		char const *r = "interrupted";
		for (int fails = 0; fails < 6; ) {
			uint64_t const before = j.have;
			r = connect_once(j);
			if (strcmp(r, "no_network") && strcmp(r, "interrupted")) break;
			fails = j.have > before ? 0 : fails + 1;
			if (fails < 6 && !wait()) { r = "stopped"; break; }
		}
		if (!strcmp(r, "ok") && !j.have) r = "not_found";
		if (!strcmp(r, "ok") && fsync(j.fd)) r = "disk_full";
		close(j.fd); j.fd = -1;
		if (strcmp(r, "ok")) { unlink(part.c_str()); return r; }
		j.name = free_name(j.dir, j.name);
		return rename(part.c_str(), (j.dir + "/" + j.name).c_str()) ? "no_folder" : "ok";
	}
}

#endif /* _FILE_FETCH__LOAD_H_ */
