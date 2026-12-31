/*
 * \brief  A small update: the new system = pieces of the running system + what is really new
 *
 * File: "HERMOSC1", u64 size of the new system, u32 number of pieces, u32 0,
 *       pieces { u64 from, u32 length } (from: place in the running system, NEW: next bytes of the
 *       data), data. All numbers little endian. Made by tools/small-update/mkchange.cc.
 *
 * POSIX only, host-tested in src/test/update_host. The running system is only read. The file comes
 * from the network: every number is checked before it is used, and the composed system counts only
 * with the SHA-256 of the complete one.
 */
#ifndef _UPDATE_WRITER__CHANGE_H_
#define _UPDATE_WRITER__CHANGE_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>

namespace Update {

	struct Change
	{
		static constexpr uint64_t NEW = ~0ull;
		enum { HEADER = 24, PIECE = 12, MAX_PIECES = 65536 };

		typedef ssize_t (*Read_at)(int, void *, size_t, off_t);

		int file { -1 }, old { -1 };
		Read_at read_at { nullptr };
		uint64_t size { 0 };
		uint32_t count { 0 };
		uint8_t  table[MAX_PIECES * PIECE];

		/* position of the reader */
		uint64_t _pos { 0 }, _start { 0 }, _data { 0 };       /* in the new system; start of piece _i; its place in the data */
		uint32_t _i { 0 };

		uint64_t _from(uint32_t i) const { uint64_t v; memcpy(&v, table + size_t(i) * PIECE, 8);     return v; }
		uint32_t _len (uint32_t i) const { uint32_t v; memcpy(&v, table + size_t(i) * PIECE + 8, 4); return v; }

		bool _get(int fd, uint8_t *p, size_t n, uint64_t off) const
		{
			while (n) {
				ssize_t const r = read_at(fd, p, n, off_t(off));
				if (r <= 0) return false;
				p += r; n -= size_t(r); off += uint64_t(r);
			}
			return true;
		}

		void _rewind() { _pos = _start = 0; _i = 0; _data = HEADER + uint64_t(count) * PIECE; }

		/* false: not a change file for a system of this size, or one that reaches outside */
		bool open(int file_, uint64_t file_size, int old_, uint64_t old_size, uint64_t new_size, Read_at r)
		{
			file = file_; old = old_; read_at = r; count = 0;
			uint8_t h[HEADER];
			if (file_size < HEADER || !_get(file, h, HEADER, 0) || memcmp(h, "HERMOSC1", 8)) return false;
			uint32_t n; memcpy(&size, h + 8, 8); memcpy(&n, h + 16, 4);
			if (size != new_size || !n || n > MAX_PIECES || file_size < HEADER + uint64_t(n) * PIECE) return false;
			if (!_get(file, table, size_t(n) * PIECE, HEADER)) return false;
			uint64_t sum = 0, data = HEADER + uint64_t(n) * PIECE;
			for (uint32_t i = 0; i < n; ++i) {
				uint64_t const f = _from(i), l = _len(i);
				if (!l) return false;
				if (f == NEW) data += l;
				else if (f >= old_size || l > old_size - f) return false;
				sum += l;
			}
			if (sum != size || data != file_size) return false;
			count = n; _rewind();
			return true;
		}

		/* bytes of the new system */
		bool read(uint8_t *p, size_t n, uint64_t off)
		{
			if (!count || off > size || n > size - off) return false;
			if (off < _pos) _rewind();
			_pos = off;
			while (n) {
				while (_start + _len(_i) <= _pos) {
					if (_from(_i) == NEW) _data += _len(_i);
					_start += _len(_i);
					if (++_i >= count) return false;
				}
				uint64_t const in = _pos - _start, left = _len(_i) - in;
				size_t   const m  = left < n ? size_t(left) : n;
				if (_from(_i) == NEW ? !_get(file, p, m, _data + in) : !_get(old, p, m, _from(_i) + in)) return false;
				p += m; n -= m; _pos += m;
			}
			return true;
		}
	};
}

#endif /* _UPDATE_WRITER__CHANGE_H_ */
