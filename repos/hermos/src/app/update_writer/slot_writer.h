/*
 * \brief  Writes a downloaded HermOS system into the system area that is not in use
 *
 * POSIX only, so the host test (src/test/update_host) runs the same code, with a power cut after
 * every write. Order:
 *
 *   1. the whole file is read and its SHA-256 compared: nothing is written for a damaged download
 *   2. the first 64 KiB of the area are cleared: from here on GRUB finds no system in it
 *   3. everything after the first 64 KiB is written
 *   4. the first 64 KiB are written
 *   5. the area is read back and its SHA-256 compared
 *
 * With a small update (change.h) step 1 is: the change file is compared with its own SHA-256, then the
 * new system is composed once without writing it and compared ("other_system" if it is not right).
 *
 * The running system is in the other area: never writeable from here, and readable only for a small
 * update. Whoever starts the writer
 * switches GRUB over only after "ok".
 */

#ifndef _UPDATE_WRITER__SLOT_WRITER_H_
#define _UPDATE_WRITER__SLOT_WRITER_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include "change.h"

namespace Update {

	struct Sha256
	{
		uint32_t h[8] { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
		uint8_t  buf[64] { };
		uint64_t total { 0 };

		static uint32_t _r(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

		void _block(uint8_t const *p)
		{
			static uint32_t const k[64] = {
			0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
			0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
			0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
			0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
			0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
			0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
			0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
			0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
			uint32_t w[64];
			for (int i = 0; i < 16; ++i)
				w[i] = uint32_t(p[4*i]) << 24 | uint32_t(p[4*i+1]) << 16 | uint32_t(p[4*i+2]) << 8 | p[4*i+3];
			for (int i = 16; i < 64; ++i)
				w[i] = w[i-16] + (_r(w[i-15], 7) ^ _r(w[i-15], 18) ^ (w[i-15] >> 3))
				     + w[i-7]  + (_r(w[i-2], 17) ^ _r(w[i-2], 19) ^ (w[i-2] >> 10));
			uint32_t v[8]; memcpy(v, h, sizeof v);
			for (int i = 0; i < 64; ++i) {
				uint32_t const t1 = v[7] + (_r(v[4], 6) ^ _r(v[4], 11) ^ _r(v[4], 25))
				                  + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
				uint32_t const t2 = (_r(v[0], 2) ^ _r(v[0], 13) ^ _r(v[0], 22))
				                  + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
				v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1;
				v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
			}
			for (int i = 0; i < 8; ++i) h[i] += v[i];
		}

		void add(uint8_t const *p, size_t n)
		{
			size_t have = size_t(total % 64); total += n;
			if (have) {
				size_t const m = n < 64 - have ? n : 64 - have;
				memcpy(buf + have, p, m); p += m; n -= m; have += m;
				if (have < 64) return;
				_block(buf);
			}
			for (; n >= 64; p += 64, n -= 64) _block(p);
			memcpy(buf, p, n);
		}

		/* 64 hex digits and a zero */
		void hex(char out[65])
		{
			uint64_t const bits = total * 8;
			uint8_t const one = 0x80, zero = 0;
			add(&one, 1);
			while (total % 64 != 56) add(&zero, 1);
			uint8_t len[8]; for (int i = 0; i < 8; ++i) len[i] = uint8_t(bits >> (56 - 8 * i));
			add(len, 8);
			for (int i = 0; i < 64; ++i) out[i] = "0123456789abcdef"[(h[i / 8] >> (28 - 4 * (i % 8))) & 15];
			out[64] = 0;
		}
	};

	enum { HEAD = 64*1024, CHUNK = 1024*1024 };

	struct Io
	{
		int   file, area;                                 /* descriptors: the download, the free area */
		void *ctx;
		void (*progress)(void *ctx, char const *step, unsigned percent);
		ssize_t (*write_at)(int fd, void const *, size_t, off_t);
		ssize_t (*read_at) (int fd, void *,       size_t, off_t);
		Change *change { nullptr };                       /* small update: 'file' is a change file */
	};

	/* bytes of the new system, from the complete file or composed */
	static inline bool read_all(Io const &io, int fd, uint8_t *p, size_t n, uint64_t off);
	static inline bool read_new(Io const &io, uint8_t *p, size_t n, uint64_t off)
	{
		return io.change ? io.change->read(p, n, off) : read_all(io, io.file, p, n, off);
	}

	static inline bool read_all(Io const &io, int fd, uint8_t *p, size_t n, uint64_t off)
	{
		while (n) {
			ssize_t const r = io.read_at(fd, p, n, off_t(off));
			if (r <= 0) return false;
			p += r; n -= size_t(r); off += uint64_t(r);
		}
		return true;
	}

	static inline bool write_all(Io const &io, uint8_t const *p, size_t n, uint64_t off)
	{
		while (n) {
			ssize_t const r = io.write_at(io.area, p, n, off_t(off));
			if (r <= 0) return false;
			p += r; n -= size_t(r); off += uint64_t(r);
		}
		return true;
	}

	static inline bool hash_is(Io const &io, int fd, uint64_t size, char const *want, uint8_t *buf, char const *step, bool &readable, bool composed = false)
	{
		Sha256 s { };
		readable = true;
		for (uint64_t off = 0; off < size; ) {
			size_t const n = size - off < CHUNK ? size_t(size - off) : size_t(CHUNK);
			if (composed ? !read_new(io, buf, n, off) : !read_all(io, fd, buf, n, off)) { readable = false; return false; }
			s.add(buf, n); off += n;
			io.progress(io.ctx, step, unsigned(off * 100 / size));
		}
		char hex[65]; s.hex(hex);
		return !strncmp(hex, want, 64) && strlen(want) == 64;
	}

	struct Small { uint64_t size { 0 }; char const *sha256 { "" }; int old { -1 }; };      /* the change file, the running area */

	/* "ok" or the reason; buf: CHUNK bytes; change and small: only for a small update */
	static inline char const *write_system(Io io, uint64_t size, uint64_t area_size, char const *sha256, uint8_t *buf,
	                                       Change *change = nullptr, Small const &small = Small())
	{
		io.change = nullptr;
		if (size <= HEAD || size % 512)  return "bad_size";
		if (size > area_size)            return "too_large";

		bool readable = false;
		if (change) {
			if (!hash_is(io, io.file, small.size, small.sha256, buf, "check", readable)) return readable ? "damaged_file" : "file_unreadable";
			if (!change->open(io.file, small.size, small.old, area_size, size, io.read_at)) return "other_system";
			io.change = change;
			if (!hash_is(io, -1, size, sha256, buf, "compose", readable, true)) return "other_system";
		}
		else if (!hash_is(io, io.file, size, sha256, buf, "check", readable)) return readable ? "damaged_file" : "file_unreadable";

		memset(buf, 0, HEAD);
		if (!write_all(io, buf, HEAD, 0)) return "write_failed";
		fsync(io.area);

		for (uint64_t off = HEAD; off < size; ) {
			size_t const n = size - off < CHUNK ? size_t(size - off) : size_t(CHUNK);
			if (!read_new(io, buf, n, off)) return "file_unreadable";
			if (!write_all(io, buf, n, off))         return "write_failed";
			off += n;
			io.progress(io.ctx, "write", unsigned(off * 100 / size));
		}
		fsync(io.area);
		if (!read_new(io, buf, HEAD, 0)) return "file_unreadable";
		if (!write_all(io, buf, HEAD, 0))         return "write_failed";
		fsync(io.area);

		if (!hash_is(io, io.area, size, sha256, buf, "verify", readable)) {
			memset(buf, 0, HEAD);                 /* never leave a wrong system that could start */
			(void)write_all(io, buf, HEAD, 0); fsync(io.area);
			return "verify_failed";
		}
		return "ok";
	}
}

#endif /* _UPDATE_WRITER__SLOT_WRITER_H_ */
