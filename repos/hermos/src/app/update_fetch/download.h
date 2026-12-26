/*
 * \brief  Download of a HermOS update: a small text, or a large file that can be continued
 *
 * libcurl and the C library only; the host test (src/test/update_host) runs the same code.
 */

#ifndef _UPDATE_FETCH__DOWNLOAD_H_
#define _UPDATE_FETCH__DOWNLOAD_H_

#include <curl/curl.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <string>

namespace Update_fetch {

	struct Job
	{
		std::string url { }, ca { };
		int         fd   { -1 };                  /* file download, -1: into 'text' */
		uint64_t    size { 0 };                   /* expected size of the file */
		uint64_t    have { 0 };
		std::string text { };
		bool        disk_full { false }, too_large { false }, started { false }, restarted { false };
		CURL       *curl { nullptr };
		void       *ctx  { nullptr };
		void      (*progress)(void *, uint64_t have, uint64_t size) { nullptr };
	};

	static size_t receive(char *data, size_t s, size_t n, void *p)
	{
		Job &j = *static_cast<Job *>(p);
		size_t const len = s * n;
		long http = 0; curl_easy_getinfo(j.curl, CURLINFO_RESPONSE_CODE, &http);
		if (http >= 400) return len;             /* the error page is of no use */
		if (j.fd < 0) {
			if (j.text.size() + len > 16*1024) { j.too_large = true; return 0; }
			j.text.append(data, len); return len;
		}
		/* asked to continue, but the server sends the whole file: start over */
		if (!j.started) {
			j.started = true;
			if (j.have && http != 206) { j.have = 0; j.restarted = true; if (ftruncate(j.fd, 0)) { } }
			lseek(j.fd, off_t(j.have), SEEK_SET);
		}
		if (j.have + len > j.size) { j.too_large = true; return 0; }
		for (size_t done = 0; done < len; ) {
			ssize_t const w = write(j.fd, data + done, len - done);
			if (w <= 0) { j.disk_full = true; return 0; }
			done += size_t(w);
		}
		j.have += len;
		if (j.progress) j.progress(j.ctx, j.have, j.size);
		return len;
	}

	/* ok, no_network, bad_certificate, not_found, too_large, disk_full, interrupted */
	static inline char const *run(Job &j)
	{
		CURL *c = curl_easy_init();
		if (!c) return "no_network";
		j.curl = c; j.started = false; j.text.clear();
		curl_easy_setopt(c, CURLOPT_URL, j.url.c_str());
		curl_easy_setopt(c, CURLOPT_USERAGENT, "HermOS-Update/1.0");
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR,       "https");
		curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
		curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(c, CURLOPT_MAXREDIRS,      5L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
		if (!j.ca.empty()) curl_easy_setopt(c, CURLOPT_CAINFO, j.ca.c_str());
		curl_easy_setopt(c, CURLOPT_NOPROXY, "*");
		curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
		/* no limit for the whole download, but give up when almost nothing arrives for a minute */
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 200L);
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME,  60L);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
		curl_easy_setopt(c, CURLOPT_WRITEDATA, &j);
		if (j.fd >= 0 && j.have) curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, curl_off_t(j.have));

		CURLcode const res = curl_easy_perform(c);
		long http = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
		curl_easy_cleanup(c); j.curl = nullptr;

		/* asked to continue, and the server cannot: from the beginning */
		if (res == CURLE_RANGE_ERROR && j.fd >= 0) { j.have = 0; if (ftruncate(j.fd, 0)) { } return "interrupted"; }
		if (j.too_large) return "too_large";
		if (j.disk_full) return "disk_full";
		if (res == CURLE_PEER_FAILED_VERIFICATION) return "bad_certificate";
		if (http >= 400) return "not_found";
		if (res == CURLE_OK) return j.fd < 0 || j.have == j.size ? "ok" : "interrupted";
		if (res == CURLE_COULDNT_RESOLVE_HOST || res == CURLE_COULDNT_CONNECT) return "no_network";
		return "interrupted";
	}

	/* the file as far as it is there already; a larger one is not ours */
	static inline int open_part(char const *path, uint64_t size, uint64_t &have)
	{
		int const fd = open(path, O_RDWR | O_CREAT, 0600);
		if (fd < 0) return fd;
		struct stat st { };
		have = fstat(fd, &st) ? 0 : uint64_t(st.st_size);
		if (have > size) { have = 0; if (ftruncate(fd, 0)) { } }
		return fd;
	}
}

#endif /* _UPDATE_FETCH__DOWNLOAD_H_ */
