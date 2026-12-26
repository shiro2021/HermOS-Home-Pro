/*
 * HermOS disk installer core — freestanding, no Genode dependency.
 *
 * Installation = copy the boot partitions of the payload image byte for byte
 * (they were produced by Genode's own image tooling and are what has been
 * booted and tested), add one data partition formatted as an empty ext2
 * filesystem, then write the GUID partition table.
 *
 * Safety order: the old partition table is destroyed first, the GPT is
 * written last, and the whole result is read back and compared. A power loss
 * leaves a disk without a partition table, never a half-valid one.
 *
 * The code is driven in small steps (step()) so a UI can show progress, and
 * it only talks to the disk through the Io callbacks, so the same file is
 * tested on the host against e2fsck/sgdisk (tools/installer_test).
 */

#ifndef _HERMOS_INSTALLER_DISK_H_
#define _HERMOS_INSTALLER_DISK_H_

#include <stddef.h>
#include <stdint.h>

namespace Installer {

static constexpr uint32_t SECTOR = 512;

/* ----------------------------------------------------------------- helpers */

static inline void put16(uint8_t *p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
static inline void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }
static inline void put64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = uint8_t(v >> (8 * i)); }
static inline uint32_t get32(uint8_t const *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline uint64_t get64(uint8_t const *p) { return get32(p) | ((uint64_t)get32(p + 4) << 32); }

static inline void zero(void *p, size_t n) { uint8_t *b = (uint8_t *)p; while (n--) *b++ = 0; }
static inline void copy(void *d, void const *s, size_t n) { uint8_t *a = (uint8_t *)d; uint8_t const *b = (uint8_t const *)s; while (n--) *a++ = *b++; }
static inline bool same(void const *a, void const *b, size_t n)
{ uint8_t const *x = (uint8_t const *)a, *y = (uint8_t const *)b; while (n--) if (*x++ != *y++) return false; return true; }

static inline uint32_t crc32(uint8_t const *p, size_t n)
{
	uint32_t c = 0xffffffffu;
	for (size_t i = 0; i < n; ++i) {
		c ^= p[i];
		for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
	}
	return ~c;
}

static inline uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

/* Space reserved for HermOS's system partition (GENODE) on a new install, so that later
 * versions (larger models, the browser) can be written over it by an update (V10.7). The
 * partition's file system is only as large as the payload's; the rest is room to grow. */
static constexpr uint64_t SYS_RESERVE = 3ull << 30;

/* GPT type of the BIOS boot partition ("Hah!IdontNeedEFI"): GRUB's legacy-BIOS core image.
 * Not copied when installing alongside other systems (UEFI only there). */
static uint8_t const BIOS_BOOT_TYPE[16] = { 'H','a','h','!','I','d','o','n','t','N','e','e','d','E','F','I' };

/* the GPT entry's name (UTF-16LE) equals the ASCII string */
static inline bool gpt_name_is(uint8_t const *e, char const *name)
{
	int i = 0;
	for (; name[i] && i < 36; ++i)
		if (e[56 + 2 * i] != (uint8_t)name[i] || e[57 + 2 * i] != 0) return false;
	return i < 36 ? (e[56 + 2 * i] == 0 && e[57 + 2 * i] == 0) : true;
}

/* The disk, as seen by the installer. Offsets and lengths are in bytes and
 * multiples of SECTOR. */
struct Io
{
	void *ctx;
	bool (*write)(void *ctx, uint64_t off, void const *buf, size_t len);
	bool (*read) (void *ctx, uint64_t off, void *buf, size_t len);
};

/* ------------------------------------------------------------------ job */

enum class Phase { WIPE, BOOT, DATA, GPT, VERIFY, DONE, FAILED };

struct Params
{
	uint8_t const *payload;       /* system image (a GPT disk image) */
	size_t         payload_size;
	uint64_t       disk_sectors;  /* 512-byte sectors of the target */
	uint64_t       data_bytes;    /* wanted size of the data partition */
	uint64_t       seed;          /* entropy for GUIDs (time etc.) */
	uint32_t       now;           /* unix time for the filesystem stamps (0 = unknown) */

	/* ALONGSIDE: install into one region of a disk that keeps its other partitions.
	 * The region is a free gap or the range of the one partition to replace; nothing
	 * outside it is written except the GPT (primary and backup), whose existing entries
	 * are kept (the replaced one is removed). The protective MBR is left alone. */
	enum class Mode { ERASE, ALONGSIDE, UPDATE };   /* UPDATE: rewrite an installed HermOS's boot
	                                                * and system partitions; the GPT and the data
	                                                * partition are not written */
	Mode           mode { Mode::ERASE };
	uint64_t       region_first { 0 }, region_last { 0 };   /* LBAs, inclusive */
	uint32_t       replace_entry { 0 };                     /* 1-based GPT entry to remove, 0 = none */
	uint32_t       expect_entries_crc { 0 };                /* the planner's view of the GPT; 0 = no check */
};

class Job
{
	public:

		/* Per-request transfer size. Controllers limit a request (the NVMe maximum
		 * data transfer size is as low as 512 KiB in QEMU, and Genode's NVMe
		 * driver reported success for a larger request while dropping the tail),
		 * so stay at 128 KiB, which every SATA and NVMe controller accepts. */
		static constexpr size_t CHUNK = 128u << 10;
		static constexpr uint32_t ALIGN = 2048;           /* 1 MiB in sectors */

	private:

		Io      &_io;
		Params   _p;
		Phase    _phase { Phase::WIPE };
		char const *_error { "" };

		/* payload layout */
		uint64_t _boot_sectors { 0 };                    /* sectors to copy: up to the end of its last partition */
		uint64_t _data_first   { 0 }, _data_last { 0 };  /* new data partition, LBA */

		/* the copy of the payload's partitions: sectors [src_lo, src_hi) to dst_lo.
		 * ERASE: 34.._boot_sectors in place. ALONGSIDE: from the first partition that is not
		 * the BIOS boot partition to the end of the last one, into the region. */
		uint64_t _src_lo { 34 }, _src_hi { 0 }, _dst_lo { 34 };

		/* what BOOT copies and VERIFY compares: up to 3 segments (payload sectors
		 * [src_lo, src_hi) to dst_lo). ERASE/ALONGSIDE: one; UPDATE: ESP, GENODE (+ BIOS boot). */
		struct Seg { uint64_t src_lo, src_hi, dst_lo; uint64_t len() const { return src_hi - src_lo; } };
		Seg      _seg[3] { };
		unsigned _segs { 0 };
		uint64_t _copy_total { 0 };                       /* sectors */

		/* the payload's named partitions (LBA ranges; hi = 0: absent) */
		uint64_t _pl_esp_lo { 0 }, _pl_esp_hi { 0 }, _pl_sys_lo { 0 }, _pl_sys_hi { 0 }, _pl_bios_lo { 0 }, _pl_bios_hi { 0 };
		uint64_t _sys_dst_lo { 0 };                       /* where the GENODE partition starts on the target */

		/* the second system area (GENODE-B, V11.15), 0: none. An online update writes the area
		 * that is not in use. Numbers are GPT entries, as GRUB counts them (gptN). */
		uint64_t _sys_b_lo { 0 };
		uint32_t _nr_a { 0 }, _nr_b { 0 };
		uint64_t _esp_dst_lo { 0 };
		bool     _write_grubenv();

		bool _update() const { return _p.mode == Params::Mode::UPDATE; }
		bool _start_update();

		/* ALONGSIDE: the disk's GPT as read immediately before writing */
		uint8_t  _old_hdr[SECTOR];
		uint8_t  _old_entries[128 * 128];
		bool     _read_existing_gpt();
		bool     _alongside() const { return _p.mode == Params::Mode::ALONGSIDE; }

		/* progress cursor */
		uint64_t _cursor { 0 };
		uint8_t  _buf[CHUNK];

		uint64_t _rng { 0x9e3779b97f4a7c15ull };
		uint64_t _next()
		{
			_rng ^= _rng << 13; _rng ^= _rng >> 7; _rng ^= _rng << 17;
			return _rng;
		}
		void _guid(uint8_t *g)
		{
			for (int i = 0; i < 16; i += 8) put64(g + i, _next());
			g[7] = (g[7] & 0x0f) | 0x40;      /* version 4 */
			g[8] = (g[8] & 0x3f) | 0x80;      /* RFC 4122 variant */
		}

		/* generated metadata that must be identical when verifying */
		uint8_t _gpt[SECTOR * 33];        /* header sector + 32 sectors of entries (primary) */
		uint8_t _disk_guid[16];
		uint8_t _data_guid[16];
		uint8_t _fs_uuid[16];

		bool _fail(char const *why) { _error = why; _phase = Phase::FAILED; return false; }

		bool _w(uint64_t off, void const *b, size_t n) { return _io.write(_io.ctx, off, b, n) ? true : _fail("disk write failed"); }
		bool _r(uint64_t off, void *b, size_t n)       { return _io.read(_io.ctx, off, b, n)  ? true : _fail("disk read failed"); }

		bool _parse_payload();
		bool _write_gpt();
		bool _data_step();
		bool _build_ext2();       /* layout + the pieces that depend on it */

		/* ext2 layout (empty filesystem, 4 KiB blocks, 128-byte inodes) */
		struct Fs
		{
			uint64_t start_byte, bytes;
			uint32_t blocks, groups, bpg, ipg, itable_blocks, gdt_blocks;
			uint32_t free_blocks, free_inodes;
			uint32_t lpf_blocks;                  /* blocks of lost+found */
			uint32_t gd_free_blocks0;
		} _fs { };
		static constexpr uint32_t BS = 4096, INODE_SIZE = 128, LPF_BLOCKS = 4;
		static bool _has_backup(uint32_t g)
		{
			if (g <= 1) return true;
			static uint32_t const bases[3] = { 3, 5, 7 };
			for (int i = 0; i < 3; ++i) {
				uint64_t p = bases[i];
				while (p < g) p *= bases[i];
				if (p == g) return true;
			}
			return false;
		}
		uint32_t _group_overhead(uint32_t g) const
		{ return (_has_backup(g) ? 1 + _fs.gdt_blocks : 0) + 2 + _fs.itable_blocks; }
		uint32_t _group_first_block(uint32_t g) const { return g * _fs.bpg; }
		uint32_t _group_blocks(uint32_t g) const
		{ return (g + 1 < _fs.groups) ? _fs.bpg : _fs.blocks - g * _fs.bpg; }

		void _superblock(uint8_t *sb, uint32_t group_nr);
		void _group_desc(uint8_t *gd, uint32_t g);
		bool _write_group(uint32_t g);

	public:

		Job(Io &io, Params const &p) : _io(io), _p(p) { _rng ^= p.seed * 0xd6e8feb86659fd93ull | 1; }

		Phase       phase() const { return _phase; }
		char const *error() const { return _error; }

		/* 0..100 */
		unsigned percent() const;

		/* Prepare layout. Returns false (with error()) if the payload or the disk do not fit. */
		bool start();

		/* Do one bounded unit of work. Returns false once finished or failed. */
		bool step();

		uint64_t data_first_lba() const { return _data_first; }
		uint64_t data_last_lba()  const { return _data_last; }
		uint64_t boot_sectors()   const { return _boot_sectors; }
};

/* ------------------------------------------------------- payload + layout */

inline bool Job::_parse_payload()
{
	if (_p.payload_size < 34 * SECTOR + SECTOR) return _fail("payload too small");
	uint8_t const *hdr = _p.payload + SECTOR;
	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (!same(hdr, sig, 8)) return _fail("payload has no GPT");

	uint32_t const hsize = get32(hdr + 12);
	uint8_t tmp[92];
	if (hsize != 92) return _fail("unexpected GPT header size");
	copy(tmp, hdr, 92); put32(tmp + 16, 0);
	if (crc32(tmp, 92) != get32(hdr + 16)) return _fail("payload GPT header CRC mismatch");

	uint64_t const entries_lba = get64(hdr + 72);
	uint32_t const n = get32(hdr + 80), esz = get32(hdr + 84);
	if (esz != 128 || n == 0 || n > 128) return _fail("unexpected GPT entry layout");
	if ((entries_lba + (uint64_t)n * esz / SECTOR) * SECTOR > _p.payload_size) return _fail("payload GPT truncated");
	if (crc32(_p.payload + entries_lba * SECTOR, (size_t)n * esz) != get32(hdr + 88)) return _fail("payload GPT entries CRC mismatch");

	uint64_t last = 0, first_nonbios = ~0ull; bool efi = false;
	for (uint32_t i = 0; i < n; ++i) {
		uint8_t const *e = _p.payload + entries_lba * SECTOR + i * esz;
		bool used = false; for (int k = 0; k < 16; ++k) if (e[k]) used = true;
		if (!used) continue;
		uint64_t const lo = get64(e + 32), hi = get64(e + 40);
		if (hi < lo) return _fail("bad partition in payload");
		if (hi > last) last = hi;
		if (!same(e, BIOS_BOOT_TYPE, 16) && lo < first_nonbios) first_nonbios = lo;
		if (same(e, BIOS_BOOT_TYPE, 16)) { _pl_bios_lo = lo; _pl_bios_hi = hi; }
		if (gpt_name_is(e, "GRUB2"))  { _pl_esp_lo = lo; _pl_esp_hi = hi; }
		if (gpt_name_is(e, "GENODE")) { _pl_sys_lo = lo; _pl_sys_hi = hi; }
		static uint8_t const esp[16] = { 0x28,0x73,0x2a,0xc1, 0x1f,0xf8, 0xd2,0x11, 0xba,0x4b, 0x00,0xa0, 0xc9,0x3e, 0xc9,0x3b };
		if (same(e, esp, 16)) efi = true;
	}
	if (!efi) return _fail("payload has no EFI system partition");
	if (!_pl_esp_hi || !_pl_sys_hi) return _fail("payload lacks the GRUB2 or GENODE partition");
	if ((last + 1) * SECTOR > _p.payload_size) return _fail("payload is shorter than its partitions");
	_boot_sectors = last + 1;
	_src_hi = _boot_sectors;
	_src_lo = _alongside() ? first_nonbios : 34;
	return true;
}

/* ALONGSIDE: read and check the target's GPT immediately before anything is written.
 * Refuse anything unusual rather than guess: a valid primary GPT with 128 entries of 128
 * bytes right after the header, its backup at the last sector, the region inside the
 * usable area and overlapping no partition except the one to replace, and (when the
 * planner gave one) the same entry array the plan was made from. */
inline bool Job::_read_existing_gpt()
{
	uint8_t *h = _old_hdr;
	if (!_r(SECTOR, h, SECTOR)) return false;
	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (!same(h, sig, 8)) return _fail("the disk has no GPT partition table");
	if (get32(h + 12) != 92) return _fail("unusual GPT header");
	uint8_t tmp[92]; copy(tmp, h, 92); put32(tmp + 16, 0);
	if (crc32(tmp, 92) != get32(h + 16)) return _fail("the disk's GPT header is damaged");
	if (get64(h + 72) != 2 || get32(h + 80) != 128 || get32(h + 84) != 128)
		return _fail("unusual GPT layout (entries)");
	if (get64(h + 32) != _p.disk_sectors - 1) return _fail("unusual GPT layout (backup not at the end)");
	if (!_r(2 * SECTOR, _old_entries, sizeof _old_entries)) return false;
	uint32_t const crc = crc32(_old_entries, sizeof _old_entries);
	if (crc != get32(h + 88)) return _fail("the disk's GPT entries are damaged");
	if (_p.expect_entries_crc && crc != _p.expect_entries_crc)
		return _fail("the disk's partitions changed since the plan was made");

	uint64_t const first_usable = get64(h + 40), last_usable = get64(h + 48);
	if (_p.region_first < first_usable || _p.region_last > last_usable || _p.region_last < _p.region_first)
		return _fail("the install region is outside the disk's usable area");
	for (uint32_t i = 0; i < 128; ++i) {
		uint8_t const *e = _old_entries + i * 128;
		bool used = false; for (int k = 0; k < 16; ++k) if (e[k]) used = true;
		if (!used) continue;
		uint64_t const lo = get64(e + 32), hi = get64(e + 40);
		if (i + 1 == _p.replace_entry) {
			if (lo != _p.region_first || hi != _p.region_last)
				return _fail("the partition to replace is not where the plan says");
			continue;
		}
		if (!(hi < _p.region_first || lo > _p.region_last))
			return _fail("the install region overlaps another partition");
	}
	if (_p.replace_entry) {
		uint8_t const *e = _old_entries + (_p.replace_entry - 1) * 128;
		bool used = false; for (int k = 0; k < 16; ++k) if (e[k]) used = true;
		if (!used || _p.replace_entry > 128) return _fail("the partition to replace does not exist");
	}
	return true;
}

inline bool Job::start()
{
	if (!_parse_payload()) return false;
	if (_update()) return _start_update();

	/* data partition: 1 MiB aligned after the boot partitions and the system reserve,
	 * backup GPT at the end */
	uint64_t last_usable = _p.disk_sectors - 34;
	if (_alongside()) {
		if (!_read_existing_gpt()) return false;
		_dst_lo = align_up(_p.region_first, ALIGN);
		last_usable = _p.region_last;
	} else
		_dst_lo = _src_lo;
	_seg[0] = Seg { _src_lo, _src_hi, _dst_lo }; _segs = 1; _copy_total = _src_hi - _src_lo;
	_sys_dst_lo = _pl_sys_lo - _src_lo + _dst_lo;
	uint64_t const sys_len = _pl_sys_hi + 1 - _pl_sys_lo;
	uint64_t const sys_end = _sys_dst_lo + (sys_len > SYS_RESERVE / SECTOR ? sys_len : SYS_RESERVE / SECTOR);
	uint64_t const copy_end = _dst_lo + (_src_hi - _src_lo);
	_data_first = align_up(sys_end > copy_end ? sys_end : copy_end, ALIGN);
	_esp_dst_lo = _pl_esp_lo - _src_lo + _dst_lo;
	/* a second system area if at least 4 GiB stay for the files */
	uint64_t const b_len = SYS_RESERVE / SECTOR;
	if (_data_first + b_len + (4ull << 30) / SECTOR <= last_usable + 1) {
		_sys_b_lo = _data_first; _data_first = align_up(_sys_b_lo + b_len, ALIGN); }
	if (_data_first > last_usable) return _fail("the install region is too small");
	uint64_t want = _p.data_bytes / SECTOR;
	if (_data_first + want - 1 > last_usable)
		want = (last_usable + 1 > _data_first) ? (last_usable + 1 - _data_first) : 0;
	want = want / ALIGN * ALIGN;
	if (want * SECTOR < 64ull * 1024 * 1024) return _fail("disk too small");
	_data_last = _data_first + want - 1;

	_guid(_disk_guid); _guid(_data_guid); _guid(_fs_uuid);
	if (!_build_ext2()) return false;

	_phase = Phase::WIPE; _cursor = 0;
	return true;
}

/* UPDATE: find the installed HermOS's GRUB2, GENODE and HERMOS-DATA partitions on the target,
 * check that the payload's boot and system partitions fit into them, and copy only those.
 * The GPT, the data partition and every other partition are not written. */
inline bool Job::_start_update()
{
	uint8_t *h = _old_hdr;
	if (!_r(SECTOR, h, SECTOR)) return false;
	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (!same(h, sig, 8) || get32(h + 12) != 92) return _fail("the disk has no GPT partition table");
	uint8_t tmp[92]; copy(tmp, h, 92); put32(tmp + 16, 0);
	if (crc32(tmp, 92) != get32(h + 16)) return _fail("the disk's GPT header is damaged");
	if (get64(h + 72) != 2 || get32(h + 80) != 128 || get32(h + 84) != 128) return _fail("unusual GPT layout (entries)");
	if (!_r(2 * SECTOR, _old_entries, sizeof _old_entries)) return false;
	uint32_t const crc = crc32(_old_entries, sizeof _old_entries);
	if (crc != get32(h + 88)) return _fail("the disk's GPT entries are damaged");
	if (_p.expect_entries_crc && crc != _p.expect_entries_crc)
		return _fail("the disk's partitions changed since the plan was made");

	uint64_t esp_lo = 0, esp_hi = 0, sys_lo = 0, sys_hi = 0, bios_lo = 0, bios_hi = 0; bool data = false;
	unsigned n_sys = 0;
	for (uint32_t i = 0; i < 128; ++i) {
		uint8_t const *e = _old_entries + i * 128;
		if (gpt_name_is(e, "GRUB2"))       { esp_lo = get64(e + 32); esp_hi = get64(e + 40); }
		if (gpt_name_is(e, "GENODE"))      { sys_lo = get64(e + 32); sys_hi = get64(e + 40); ++n_sys; _nr_a = i + 1; }
		if (gpt_name_is(e, "GENODE-B"))    _nr_b = i + 1;
		if (gpt_name_is(e, "HERMOS-DATA")) data = true;
		if (same(e, BIOS_BOOT_TYPE, 16))   { bios_lo = get64(e + 32); bios_hi = get64(e + 40); }
	}
	if (!esp_hi || !sys_hi || !data) return _fail("no installed HermOS on this disk");
	if (n_sys > 1) return _fail("more than one HermOS on this disk: not updating either");
	if (_pl_esp_hi - _pl_esp_lo > esp_hi - esp_lo) return _fail("the installed boot partition is too small for this version");
	if (_pl_sys_hi - _pl_sys_lo > sys_hi - sys_lo)
		return _fail("the installed system partition is too small for this version (installed before V10.7): install once more");

	_esp_dst_lo = esp_lo;
	_segs = 0;
	_seg[_segs++] = Seg { _pl_esp_lo, _pl_esp_hi + 1, esp_lo };
	_seg[_segs++] = Seg { _pl_sys_lo, _pl_sys_hi + 1, sys_lo };
	/* legacy BIOS boot code only where it was put by a whole-disk install (same place) */
	if (_pl_bios_hi && bios_hi && bios_lo == _pl_bios_lo && bios_hi >= _pl_bios_hi)
		_seg[_segs++] = Seg { _pl_bios_lo, _pl_bios_hi + 1, bios_lo };
	_copy_total = 0;
	for (unsigned i = 0; i < _segs; ++i) _copy_total += _seg[i].len();
	_phase = Phase::BOOT; _cursor = 0;
	return true;
}

inline unsigned Job::percent() const
{
	switch (_phase) {
	case Phase::WIPE:   return 1;
	case Phase::BOOT:   return 2 + (unsigned)(_cursor * (_update() ? 80 : 38) / (_copy_total ? _copy_total : 1));
	case Phase::DATA:   return 40 + (unsigned)(_cursor * 40 / (_fs.groups ? _fs.groups : 1));
	case Phase::GPT:    return 82;
	case Phase::VERIFY: return 84 + (unsigned)(_cursor * 15 / (_copy_total * SECTOR / CHUNK + _segs + 2));
	case Phase::DONE:   return 100;
	default:            return 0;
	}
}

/* ------------------------------------------------------------------- GPT */

inline bool Job::_write_gpt()
{
	/* entries: the payload's, with fresh unique GUIDs, plus the data partition */
	uint8_t const *src_hdr = _p.payload + SECTOR;
	uint64_t const src_entries = get64(src_hdr + 72);
	uint32_t const n = get32(src_hdr + 80);

	uint8_t *entries = _gpt + SECTOR;
	zero(_gpt, sizeof _gpt);
	int free_slot = -1;
	auto is_used = [] (uint8_t const *e) { for (int k = 0; k < 16; ++k) if (e[k]) return true; return false; };
	if (_alongside()) {
		/* the disk's own entries stay exactly as they are (the replaced one is removed);
		 * HermOS's partitions go into free slots, moved into the region */
		copy(entries, _old_entries, 128 * 128);
		if (_p.replace_entry) zero(entries + (_p.replace_entry - 1) * 128, 128);
		int64_t const delta = (int64_t)_dst_lo - (int64_t)_src_lo;
		for (uint32_t i = 0; i < n; ++i) {
			uint8_t const *src = _p.payload + src_entries * SECTOR + i * 128;
			if (!is_used(src) || same(src, BIOS_BOOT_TYPE, 16)) continue;
			int slot = -1;
			for (uint32_t k = 0; k < 128; ++k) if (!is_used(entries + k * 128)) { slot = (int)k; break; }
			if (slot < 0) return _fail("no free GPT entry");
			uint8_t *e = entries + slot * 128;
			copy(e, src, 128);
			_guid(e + 16);
			put64(e + 32, (uint64_t)((int64_t)get64(src + 32) + delta));
			put64(e + 40, (uint64_t)((int64_t)get64(src + 40) + delta));
		}
		for (uint32_t k = 0; k < 128; ++k) if (!is_used(entries + k * 128)) { free_slot = (int)k; break; }
	} else {
		for (uint32_t i = 0; i < 128; ++i) {
			uint8_t *e = entries + i * 128;
			if (i < n) copy(e, _p.payload + src_entries * SECTOR + i * 128, 128);
			if (is_used(e)) _guid(e + 16);
			else if (free_slot < 0) free_slot = (int)i;
		}
	}
	if (free_slot < 0) return _fail("no free GPT entry");

	/* HermOS's system partition gets the whole reserve (room for later versions, V10.7) */
	for (uint32_t k = 0; k < 128; ++k) {
		uint8_t *e = entries + k * 128;
		if (!gpt_name_is(e, "GENODE") || get64(e + 32) != _sys_dst_lo) continue;
		uint64_t const want_last = _sys_dst_lo + SYS_RESERVE / SECTOR - 1;
		if (want_last > get64(e + 40) && want_last < _data_first) put64(e + 40, want_last);
	}

	/* the numbers of both system areas; the second one gets the entry after the data partition's */
	for (uint32_t k = 0; k < 128; ++k)
		if (gpt_name_is(entries + k * 128, "GENODE") && get64(entries + k * 128 + 32) == _sys_dst_lo) _nr_a = k + 1;
	uint8_t *d = entries + free_slot * 128;
	static uint8_t const linux_fs[16] = { 0xaf,0x3d,0xc6,0x0f, 0x83,0x84, 0x72,0x47, 0x8e,0x79, 0x3d,0x69, 0xd8,0x47, 0x7d,0xe4 };
	copy(d, linux_fs, 16); copy(d + 16, _data_guid, 16);
	put64(d + 32, _data_first); put64(d + 40, _data_last);
	static char const name[] = "HERMOS-DATA";
	for (int i = 0; name[i]; ++i) d[56 + 2 * i] = (uint8_t)name[i];

	if (_sys_b_lo) {
		int k = 0; while (k < 128 && is_used(entries + k * 128)) ++k;
		if (k == 128) return _fail("no free GPT entry");
		uint8_t *b = entries + k * 128;
		zero(b, 128);
		copy(b, linux_fs, 16); _guid(b + 16);
		put64(b + 32, _sys_b_lo); put64(b + 40, _sys_b_lo + SYS_RESERVE / SECTOR - 1);
		static char const bname[] = "GENODE-B";
		for (int i = 0; bname[i]; ++i) b[56 + 2 * i] = (uint8_t)bname[i];
		_nr_b = (uint32_t)k + 1;
	}

	uint32_t const ecrc = crc32(entries, 128 * 128);
	uint64_t const total = _p.disk_sectors;

	auto header = [&] (uint8_t *h, uint64_t cur, uint64_t other, uint64_t entries_lba)
	{
		zero(h, SECTOR);
		static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
		copy(h, sig, 8);
		put32(h + 8, 0x00010000); put32(h + 12, 92);
		put64(h + 24, cur); put64(h + 32, other);
		if (_alongside()) {   /* keep the disk's usable range and GUID */
			put64(h + 40, get64(_old_hdr + 40)); put64(h + 48, get64(_old_hdr + 48));
			copy(h + 56, _old_hdr + 56, 16);
		} else {
			put64(h + 40, 34); put64(h + 48, total - 34);
			copy(h + 56, _disk_guid, 16);
		}
		put64(h + 72, entries_lba); put32(h + 80, 128); put32(h + 84, 128);
		put32(h + 88, ecrc);
		put32(h + 16, crc32(h, 92));
	};

	/* protective MBR: the payload's sector 0 (its boot code) with the size fixed up */
	uint8_t mbr[SECTOR];
	copy(mbr, _p.payload, SECTOR);
	put32(mbr + 454, 1);
	put32(mbr + 458, (uint32_t)((total - 1) > 0xffffffffull ? 0xffffffffull : total - 1));

	uint8_t primary[SECTOR];
	header(primary, 1, total - 1, 2);
	uint8_t backup[SECTOR];
	header(backup, total - 1, 1, total - 33);

	copy(_gpt, primary, SECTOR);        /* remember the primary header for verification */

	/* alongside: the existing protective MBR stays (it already covers the whole disk) */
	return (_alongside() || _w(0, mbr, SECTOR))
	    && _w(1 * SECTOR, primary, SECTOR)
	    && _w(2 * SECTOR, entries, 128 * 128)
	    && _w((total - 33) * SECTOR, entries, 128 * 128)
	    && _w((total - 1) * SECTOR, backup, SECTOR);
}

/* ------------------------------------------------------------------ ext2 */

inline bool Job::_build_ext2()
{
	Fs &f = _fs;
	f.start_byte = _data_first * SECTOR;
	f.bytes      = (_data_last - _data_first + 1) * SECTOR;
	uint64_t const blocks = f.bytes / BS;
	if (blocks > 0xfffffff0ull) return _fail("data partition too large");
	f.blocks = (uint32_t)blocks;
	f.bpg    = BS * 8;                                   /* one bitmap block per group */
	f.groups = (f.blocks + f.bpg - 1) / f.bpg;
	f.ipg    = f.bpg / 64;                               /* one inode per 256 KiB (2M files on 500 GB);
	                                                      * a quarter of the inode tables to write */
	f.itable_blocks = f.ipg * INODE_SIZE / BS;
	f.gdt_blocks = (f.groups * 32 + BS - 1) / BS;

	/* a last group too small for its own metadata is dropped */
	uint32_t const last_blocks = f.blocks - (f.groups - 1) * f.bpg;
	if (f.groups > 1 && last_blocks < _group_overhead(f.groups - 1) + 50) {
		f.blocks -= last_blocks; --f.groups;
		f.gdt_blocks = (f.groups * 32 + BS - 1) / BS;
	}
	if (f.groups == 0) return _fail("data partition too small");

	f.lpf_blocks = LPF_BLOCKS;
	uint32_t overhead_total = 0;
	for (uint32_t g = 0; g < f.groups; ++g) overhead_total += _group_overhead(g);
	uint32_t const used = overhead_total + 1 /* root */ + f.lpf_blocks;
	if (used >= f.blocks) return _fail("data partition too small");
	f.free_blocks = f.blocks - used;
	f.free_inodes = f.groups * f.ipg - 11;               /* inodes 1..10 reserved, 11 = lost+found */
	return true;
}

inline void Job::_superblock(uint8_t *sb, uint32_t group_nr)
{
	Fs const &f = _fs;
	zero(sb, 1024);
	put32(sb + 0,  f.groups * f.ipg);                    /* inodes count */
	put32(sb + 4,  f.blocks);
	put32(sb + 8,  0);                                   /* reserved blocks */
	put32(sb + 12, f.free_blocks);
	put32(sb + 16, f.free_inodes);
	put32(sb + 20, 0);                                   /* first data block (4 KiB blocks) */
	put32(sb + 24, 2);                                   /* log block size: 1024 << 2 */
	put32(sb + 28, 2);                                   /* log cluster size */
	put32(sb + 32, f.bpg);
	put32(sb + 36, f.bpg);                               /* clusters per group */
	put32(sb + 40, f.ipg);
	put32(sb + 44, 0);                                   /* mount time */
	put32(sb + 48, _p.now);                              /* write time */
	put16(sb + 52, 0);                                   /* mount count */
	put16(sb + 54, 0xffff);                              /* max mount count: never */
	put16(sb + 56, 0xef53);
	put16(sb + 58, 1);                                   /* state: clean */
	put16(sb + 60, 1);                                   /* errors: continue */
	put16(sb + 62, 0);
	put32(sb + 64, _p.now);                              /* last check */
	put32(sb + 68, 0);                                   /* check interval */
	put32(sb + 72, 0);                                   /* creator OS: Linux */
	put32(sb + 76, 1);                                   /* revision 1 */
	put16(sb + 80, 0); put16(sb + 82, 0);                /* reserved uid/gid */
	put32(sb + 84, 11);                                  /* first inode */
	put16(sb + 88, INODE_SIZE);
	put16(sb + 90, (uint16_t)group_nr);
	put32(sb + 92, 0);                                   /* compat features */
	put32(sb + 96, 0x2);                                 /* incompat: filetype */
	put32(sb + 100, 0x1);                                /* ro_compat: sparse_super */
	copy(sb + 104, _fs_uuid, 16);
	static char const label[] = "HERMOS-DATA";
	for (int i = 0; label[i]; ++i) sb[120 + i] = (uint8_t)label[i];
	put32(sb + 0xfc, 1);                                 /* default hash version: half-md4 (unused) */
}

inline void Job::_group_desc(uint8_t *gd, uint32_t g)
{
	Fs const &f = _fs;
	uint32_t const first = _group_first_block(g);
	uint32_t const base  = first + (_has_backup(g) ? 1 + f.gdt_blocks : 0);
	uint32_t free_b = _group_blocks(g) - _group_overhead(g);
	uint32_t free_i = f.ipg;
	uint32_t dirs = 0;
	if (g == 0) { free_b -= 1 + f.lpf_blocks; free_i -= 11; dirs = 2; }
	zero(gd, 32);
	put32(gd + 0, base);                                 /* block bitmap */
	put32(gd + 4, base + 1);                             /* inode bitmap */
	put32(gd + 8, base + 2);                             /* inode table */
	put16(gd + 12, (uint16_t)free_b);
	put16(gd + 14, (uint16_t)free_i);
	put16(gd + 16, (uint16_t)dirs);
}

/* write the metadata of one group (and, for group 0, the root and lost+found) */
inline bool Job::_write_group(uint32_t g)
{
	Fs const &f = _fs;
	uint64_t const gbase = f.start_byte + (uint64_t)_group_first_block(g) * BS;
	uint32_t const meta  = _group_overhead(g);
	uint32_t const mb    = _has_backup(g) ? 1 + f.gdt_blocks : 0;

	/* backup superblock + group descriptor table */
	if (mb) {
		static uint8_t blk[BS * 1];   /* superblock block */
		if (g == 0) {
			/* block 0: 1 KiB boot area + the superblock at byte 1024 */
			zero(blk, BS);
			_superblock(blk + 1024, 0);
		} else {
			zero(blk, BS);
			_superblock(blk, g);
		}
		if (!_w(gbase, blk, BS)) return false;

		/* group descriptor table (all groups), identical in every copy */
		for (uint32_t b = 0; b < f.gdt_blocks; ++b) {
			static uint8_t gdt[BS];
			zero(gdt, BS);
			for (uint32_t i = 0; i < BS / 32; ++i) {
				uint32_t const gi = b * (BS / 32) + i;
				if (gi < f.groups) _group_desc(gdt + i * 32, gi);
			}
			if (!_w(gbase + (uint64_t)(1 + b) * BS, gdt, BS)) return false;
		}
	}

	/* block bitmap, inode bitmap and inode table are contiguous: built in _buf and written
	 * in a few large requests instead of one 4 KiB request per block (V10.5 on the N97: about
	 * 250,000 small writes for a 470 GB partition made the install take 15 minutes) */
	uint32_t const run_blocks = 2 + f.itable_blocks;
	if (run_blocks * BS > CHUNK) return _fail("inode table larger than the write buffer");
	uint8_t *const bm  = _buf;
	uint8_t *const ibm = _buf + BS;
	uint8_t *const itb = _buf + 2 * BS;
	zero(_buf, run_blocks * BS);

	/* block bitmap */
	uint32_t used = meta + (g == 0 ? 1 + f.lpf_blocks : 0);
	for (uint32_t i = 0; i < used; ++i) bm[i / 8] |= uint8_t(1u << (i % 8));
	for (uint32_t i = _group_blocks(g); i < f.bpg; ++i) bm[i / 8] |= uint8_t(1u << (i % 8));  /* padding */

	/* inode bitmap: inodes 1..11 used in group 0; the tail up to the block end is padding */
	if (g == 0) for (uint32_t i = 0; i < 11; ++i) ibm[i / 8] |= uint8_t(1u << (i % 8));
	for (uint32_t i = f.ipg; i < BS * 8; ++i) ibm[i / 8] |= uint8_t(1u << (i % 8));

	/* inode table: all zero except, in group 0, inode 2 (root) and inode 11 (lost+found),
	 * which live in the first itable block (128-byte inodes: inode n at byte (n-1)*128) */
	if (g == 0) {
		uint32_t const data0 = meta;                       /* first data block of group 0 */
		auto dir_inode = [&] (uint8_t *ino, uint32_t first_blk, uint32_t nblk, uint32_t links)
		{
			put16(ino + 0, 0x41ed);                         /* drwxr-xr-x */
			put32(ino + 4, nblk * BS);
			put32(ino + 8, _p.now); put32(ino + 12, _p.now); put32(ino + 16, _p.now);
			put16(ino + 26, (uint16_t)links);
			put32(ino + 28, nblk * (BS / 512));
			for (uint32_t k = 0; k < nblk; ++k) put32(ino + 40 + 4 * k, first_blk + k);
		};
		dir_inode(itb + 1 * 128, data0, 1, 3);              /* root: ".", "..", lost+found's ".." */
		dir_inode(itb + 10 * 128, data0 + 1, f.lpf_blocks, 2);
	}
	if (!_w(gbase + (uint64_t)mb * BS, _buf, run_blocks * BS)) return false;

	/* root directory block and lost+found (group 0 only) */
	if (g == 0) {
		uint32_t const data0 = meta;
		static uint8_t d[BS];
		zero(d, BS);
		put32(d + 0, 2);  put16(d + 4, 12); d[6] = 1; d[7] = 2; d[8] = '.';
		put32(d + 12, 2); put16(d + 16, 12); d[18] = 2; d[19] = 2; d[20] = '.'; d[21] = '.';
		put32(d + 24, 11); put16(d + 28, BS - 24); d[30] = 10; d[31] = 2;
		static char const lf[] = "lost+found";
		for (int i = 0; lf[i]; ++i) d[32 + i] = (uint8_t)lf[i];
		if (!_w(gbase + (uint64_t)data0 * BS, d, BS)) return false;

		for (uint32_t k = 0; k < f.lpf_blocks; ++k) {
			zero(d, BS);
			if (k == 0) {
				put32(d + 0, 11); put16(d + 4, 12); d[6] = 1; d[7] = 2; d[8] = '.';
				put32(d + 12, 2); put16(d + 16, BS - 12); d[18] = 2; d[19] = 2; d[20] = '.'; d[21] = '.';
			} else {
				put32(d + 0, 0); put16(d + 4, BS);
			}
			if (!_w(gbase + (uint64_t)(data0 + 1 + k) * BS, d, BS)) return false;
		}
	}
	return true;
}

/* ------------------------------------------------------------ the stepper */

inline bool Job::step()
{
	switch (_phase) {

	case Phase::WIPE: {
		/* alongside: the disk's partition table stays valid throughout; HermOS's entries
		 * appear only at the end (GPT phase), so an interrupted install leaves the old
		 * table and every old partition as they were */
		if (_alongside() || _update()) { _phase = Phase::BOOT; _cursor = 0; return true; }
		/* destroy the old partition tables before anything else is touched */
		static uint8_t z[SECTOR * 34];
		zero(z, sizeof z);
		if (!_w(0, z, sizeof z)) return false;
		if (!_w((_p.disk_sectors - 33) * SECTOR, z, SECTOR * 33)) return false;
		_phase = Phase::BOOT; _cursor = 0;
		return true;
	}

	case Phase::BOOT: {
		/* the payload's boot partitions, byte for byte (sectors 34.. : the GPT area is rewritten later) */
		/* _cursor counts sectors copied over all segments */
		uint64_t off = _cursor; unsigned i = 0;
		while (i < _segs && off >= _seg[i].len()) { off -= _seg[i].len(); ++i; }
		if (i < _segs) {
			Seg const &g = _seg[i];
			uint64_t const todo = g.len() - off;
			size_t   const n    = (size_t)((todo * SECTOR > CHUNK) ? CHUNK : todo * SECTOR);
			if (!_w((g.dst_lo + off) * SECTOR, _p.payload + (g.src_lo + off) * SECTOR, n)) return false;
			_cursor += n / SECTOR;
		}
		if (_cursor >= _copy_total) { _phase = _update() ? Phase::VERIFY : Phase::DATA; _cursor = 0; }
		return true;
	}

	case Phase::DATA:
		if (!_write_group((uint32_t)_cursor)) return false;
		if (++_cursor >= _fs.groups) { _phase = Phase::GPT; _cursor = 0; }
		return true;

	case Phase::GPT:
		if (!_write_gpt()) return false;
		_phase = Phase::VERIFY; _cursor = 0;
		return true;

	case Phase::VERIFY: {
		/* 1. the boot area equals the payload; 2. the GPT reads back with valid CRCs;
		 * 3. the ext2 superblock and group 0 metadata are what was written. */
		uint64_t boot_chunks = 0;
		for (unsigned i = 0; i < _segs; ++i) boot_chunks += (_seg[i].len() * SECTOR + CHUNK - 1) / CHUNK;
		if (_cursor < boot_chunks) {
			uint64_t c = _cursor; unsigned i = 0;
			for (; i < _segs; ++i) {
				uint64_t const ch = (_seg[i].len() * SECTOR + CHUNK - 1) / CHUNK;
				if (c < ch) break;
				c -= ch;
			}
			Seg const &g = _seg[i];
			uint64_t const bytes = g.len() * SECTOR, off = c * CHUNK;
			size_t   const len = (size_t)((off + CHUNK < bytes) ? CHUNK : bytes - off);
			if (!_r(g.dst_lo * SECTOR + off, _buf, len)) return false;
			if (!same(_buf, _p.payload + g.src_lo * SECTOR + off, len)) return _fail("verify: boot area differs");
			++_cursor; return true;
		}
		if (_update()) { if (!_write_grubenv()) return false; _phase = Phase::DONE; return false; }   /* GPT and data partition were not written */
		if (_cursor == boot_chunks) {
			uint8_t h[SECTOR], h2[SECTOR], e[128 * 128];
			if (!_r(SECTOR, h, SECTOR) || !_r(2 * SECTOR, e, sizeof e)) return false;
			if (!same(h, _gpt, SECTOR)) return _fail("verify: GPT header differs");
			if (crc32(e, sizeof e) != get32(h + 88)) return _fail("verify: GPT entries CRC");
			if (!same(e, _gpt + SECTOR, sizeof e)) return _fail("verify: GPT entries differ");
			if (!_r((_p.disk_sectors - 1) * SECTOR, h2, SECTOR)) return false;
			if (get64(h2 + 24) != _p.disk_sectors - 1) return _fail("verify: backup GPT");
			++_cursor; return true;
		}
		{
			static uint8_t sb[BS], want[BS];
			if (!_r(_fs.start_byte, sb, BS)) return false;
			zero(want, BS); _superblock(want + 1024, 0);
			if (!same(sb, want, BS)) return _fail("verify: filesystem superblock differs");
			if (!_write_grubenv()) return false;
			_phase = Phase::DONE;
			return false;
		}
	}

	default: return false;
	}
}

/* ------------------------------------------------ GRUB's environment block (V11.15) */

enum { ENV_SIZE = 1024 };

static inline bool is_grubenv(uint8_t const *p)
{
	static char const sig[] = "# GRUB Environment Block\n";
	for (int i = 0; sig[i]; ++i) if (p[i] != (uint8_t)sig[i]) return false;
	return true;
}

struct Grub_env
{
	char     active { 'a' };      /* the area that starts: 'a' or 'b' */
	char     trying { 0 };        /* the area for the next start only, 0: none */
	uint32_t a { 0 }, b { 0 };    /* GPT entry numbers, 0: unknown */

	void write_to(uint8_t *p) const
	{
		uint32_t n = 0;
		auto put = [&] (char const *s) { while (*s) p[n++] = (uint8_t)*s++; };
		auto num = [&] (uint32_t v) { char t[12]; int k = 0; do t[k++] = char('0' + v % 10); while (v /= 10); while (k) p[n++] = (uint8_t)t[--k]; };
		put("# GRUB Environment Block\nactive="); p[n++] = (uint8_t)active; put("\n");
		if (trying) { put("try="); p[n++] = (uint8_t)trying; put("\n"); }
		if (a) { put("a="); num(a); put("\n"); }
		if (b) { put("b="); num(b); put("\n"); }
		while (n < ENV_SIZE) p[n++] = '#';
	}

	/* false: no environment block */
	bool read_from(uint8_t const *p)
	{
		*this = Grub_env();
		if (!is_grubenv(p)) return false;
		uint32_t i = 0;
		while (i < ENV_SIZE && p[i] != '\n') ++i;
		for (++i; i < ENV_SIZE && p[i] != '#'; ) {
			uint32_t e = i; while (e < ENV_SIZE && p[e] != '\n') ++e;
			auto is = [&] (char const *k) { uint32_t j = 0; for (; k[j]; ++j) if (i + j >= e || p[i + j] != (uint8_t)k[j]) return 0u; return j; };
			auto num = [&] (uint32_t from) { uint32_t v = 0; for (uint32_t j = from; j < e && p[j] >= '0' && p[j] <= '9' && v < 1000; ++j) v = v * 10 + (p[j] - '0'); return v; };
			if (uint32_t k = is("active=")) active = i + k < e && p[i + k] == 'b' ? 'b' : 'a';
			else if (uint32_t t = is("try=")) trying = i + t < e && (p[i + t] == 'a' || p[i + t] == 'b') ? char(p[i + t]) : char(0);
			else if (uint32_t x = is("a=")) a = num(i + x);
			else if (uint32_t y = is("b=")) b = num(i + y);
			i = e + 1;
		}
		return true;
	}
};

/* after everything else was verified: tell GRUB where the two system areas are */
inline bool Job::_write_grubenv()
{
	/* the payload's block, at the same place within the boot partition */
	uint64_t at = 0;
	for (uint64_t s = _pl_esp_lo; s + 1 <= _pl_esp_hi && !at; ++s)
		if (is_grubenv(_p.payload + s * SECTOR)) at = s;
	if (!at) return true;                 /* a payload without it: GRUB looks for the system itself */
	Grub_env env { };
	env.a = _nr_a; env.b = _nr_b;
	uint8_t want[ENV_SIZE], got[ENV_SIZE];
	env.write_to(want);
	uint64_t const off = (_esp_dst_lo + at - _pl_esp_lo) * SECTOR;
	if (!_w(off, want, ENV_SIZE) || !_r(off, got, ENV_SIZE)) return false;
	return same(want, got, ENV_SIZE) ? true : _fail("verify: boot environment differs");
}

/* ------------------------------------------------ finding the data partition */

struct PartInfo
{
	bool     found { false };
	uint32_t number { 0 };           /* 1-based GPT entry number */
	uint64_t first { 0 }, last { 0 };
	uint64_t bytes() const { return (last - first + 1) * SECTOR; }
};

/* Look for a partition by its GPT name (ASCII, as the installer writes it).
 * Validates the header and entry-array CRCs; returns false if the disk has no
 * valid GPT. `found` tells whether the named partition is on it. */
static inline bool find_partition(Io &io, char const *name, PartInfo &out)
{
	static uint8_t hdr[SECTOR];
	static uint8_t entries[128 * 128];
	out = PartInfo();
	if (!io.read(io.ctx, SECTOR, hdr, SECTOR)) return false;
	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (!same(hdr, sig, 8) || get32(hdr + 12) != 92) return false;
	uint8_t tmp[92]; copy(tmp, hdr, 92); put32(tmp + 16, 0);
	if (crc32(tmp, 92) != get32(hdr + 16)) return false;
	uint32_t const n = get32(hdr + 80), esz = get32(hdr + 84);
	if (esz != 128 || n == 0 || n > 128) return false;
	if (!io.read(io.ctx, get64(hdr + 72) * SECTOR, entries, (size_t)n * esz)) return false;
	if (crc32(entries, (size_t)n * esz) != get32(hdr + 88)) return false;

	for (uint32_t i = 0; i < n; ++i) {
		uint8_t const *e = entries + i * 128;
		bool used = false; for (int k = 0; k < 16; ++k) if (e[k]) used = true;
		if (!used) continue;
		/* names are UTF-16LE; compare as ASCII */
		bool eq = true; int k = 0;
		for (; name[k] && eq; ++k) eq = e[56 + 2 * k] == (uint8_t)name[k] && e[57 + 2 * k] == 0;
		if (eq && e[56 + 2 * k] == 0 && e[57 + 2 * k] == 0) {
			out.found = true; out.number = i + 1; out.first = get64(e + 32); out.last = get64(e + 40);
			return true;
		}
	}
	return true;
}

/*
 * What is on a disk already, so the installer can say what it would erase:
 * the number of partitions (GPT, or else a classic MBR) and the names of the
 * first GPT partitions ("EFI system partition, ubuntu, ..."; MBR has no names).
 * Returns false only when the disk could not be read.
 */
struct Existing
{
	enum Table { NONE, GPT, MBR } table = NONE;
	unsigned count = 0;
	char     names[64] { };    /* ASCII, comma separated, truncated with "..." */
};

static inline bool existing_partitions(Io &io, Existing &out)
{
	static uint8_t sec[SECTOR];
	static uint8_t entries[128 * 128];
	out = Existing();
	if (!io.read(io.ctx, SECTOR, sec, SECTOR)) return false;
	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (same(sec, sig, 8) && get32(sec + 12) == 92) {
		uint32_t const n = get32(sec + 80), esz = get32(sec + 84);
		if (esz == 128 && n > 0 && n <= 128
		 && io.read(io.ctx, get64(sec + 72) * SECTOR, entries, (size_t)n * esz)) {
			out.table = Existing::GPT;
			size_t pos = 0;
			bool   full = false;               /* names no longer fit: ", ..." written */
			for (uint32_t i = 0; i < n; ++i) {
				uint8_t const *e = entries + i * 128;
				bool used = false; for (int k = 0; k < 16; ++k) if (e[k]) used = true;
				if (!used) continue;
				out.count++;
				/* append the name (UTF-16LE -> ASCII, non-ASCII as '?') */
				char name[37]; int len = 0;
				for (int k = 0; k < 36; ++k) {
					uint16_t const c = (uint16_t)(e[56 + 2 * k] | (e[57 + 2 * k] << 8));
					if (!c) break;
					name[len++] = (c >= 32 && c < 127) ? (char)c : '?';
				}
				name[len] = 0;
				if (!len || full) continue;
				size_t const need = (pos ? 2 : 0) + (size_t)len;
				/* keep room for ", ..." (5) and the terminating zero */
				if (pos + need + 6 > sizeof(out.names)) {
					char const *more = pos ? ", ..." : "...";
					for (int k = 0; more[k]; ++k) out.names[pos++] = more[k];
					out.names[pos] = 0;
					full = true;
					continue;
				}
				if (pos) { out.names[pos++] = ','; out.names[pos++] = ' '; }
				for (int k = 0; k < len; ++k) out.names[pos++] = name[k];
				out.names[pos] = 0;
			}
			return true;
		}
	}
	/* no GPT: a classic MBR with partition entries? */
	if (!io.read(io.ctx, 0, sec, SECTOR)) return false;
	if (sec[510] == 0x55 && sec[511] == 0xaa) {
		for (int i = 0; i < 4; ++i) {
			uint8_t const *p = sec + 446 + 16 * i;
			if (p[4] != 0 && p[4] != 0xee && get32(p + 12) != 0) out.count++;
		}
		if (out.count) out.table = Existing::MBR;
	}
	return true;
}


/* ------------------------------------------------------- the planner's view */

/* What is on a disk, for the installation planner (reads only, never writes). */
struct Disk_layout
{
	enum { MAX_PARTS = 16, MAX_GAPS = 8 };

	struct Part
	{
		uint32_t entry;                 /* 1-based GPT entry number */
		uint64_t first, last;           /* LBAs */
		char     name[37];              /* ASCII part of the GPT name */
		bool     esp, msr, windows_basic, hermos;
		uint64_t bytes() const { return (last - first + 1) * SECTOR; }
	};
	struct Gap { uint64_t first, last; uint64_t bytes() const { return (last - first + 1) * SECTOR; } };

	bool     gpt { false };             /* a valid GPT was found */
	bool     usable_for_alongside { false };   /* the layout Job::_read_existing_gpt accepts */
	bool     anything { false };        /* any partition table or partition at all */
	uint32_t entries_crc { 0 };
	unsigned part_count { 0 }, gap_count { 0 };
	Part     parts[MAX_PARTS];
	Gap      gaps[MAX_GAPS];            /* free space of at least 1 GiB, largest first */
};

static inline bool scan_disk(Io &io, uint64_t disk_sectors, Disk_layout &out)
{
	static uint8_t hdr[SECTOR], mbr[SECTOR];
	static uint8_t entries[128 * 128];
	out = Disk_layout();
	if (!io.read(io.ctx, 0, mbr, SECTOR) || !io.read(io.ctx, SECTOR, hdr, SECTOR)) return false;
	if (mbr[510] == 0x55 && mbr[511] == 0xaa) out.anything = true;

	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (!same(hdr, sig, 8) || get32(hdr + 12) != 92) return true;
	uint8_t tmp[92]; copy(tmp, hdr, 92); put32(tmp + 16, 0);
	if (crc32(tmp, 92) != get32(hdr + 16)) return true;
	uint64_t const elba = get64(hdr + 72);
	uint32_t const n = get32(hdr + 80), esz = get32(hdr + 84);
	if (elba != 2 || n != 128 || esz != 128) { out.anything = true; return true; }
	if (!io.read(io.ctx, 2 * SECTOR, entries, sizeof entries)) return false;
	if (crc32(entries, sizeof entries) != get32(hdr + 88)) return true;
	out.gpt = true; out.anything = true;
	out.entries_crc = get32(hdr + 88);
	out.usable_for_alongside = get64(hdr + 32) == disk_sectors - 1;

	static uint8_t const esp[16]  = { 0x28,0x73,0x2a,0xc1, 0x1f,0xf8, 0xd2,0x11, 0xba,0x4b, 0x00,0xa0, 0xc9,0x3e, 0xc9,0x3b };
	static uint8_t const msr[16]  = { 0x16,0xe3,0xc9,0xe3, 0x5c,0x0b, 0xb8,0x4d, 0x81,0x7d, 0xf9,0x2d, 0xf0,0x02, 0x15,0xae };
	static uint8_t const basic[16]= { 0xa2,0xa0,0xd0,0xeb, 0xe5,0xb9, 0x33,0x44, 0x87,0xc0, 0x68,0xb6, 0xb7,0x26, 0x99,0xc7 };

	for (uint32_t i = 0; i < 128 && out.part_count < Disk_layout::MAX_PARTS; ++i) {
		uint8_t const *e = entries + i * 128;
		bool used = false; for (int k = 0; k < 16; ++k) if (e[k]) used = true;
		if (!used) continue;
		Disk_layout::Part &p = out.parts[out.part_count++];
		p.entry = i + 1; p.first = get64(e + 32); p.last = get64(e + 40);
		int k = 0;
		for (; k < 36; ++k) { uint8_t const c = e[56 + 2 * k]; if (!c && !e[57 + 2 * k]) break; p.name[k] = (c >= 0x20 && c < 0x7f && !e[57 + 2 * k]) ? char(c) : '?'; }
		p.name[k] = 0;
		p.esp = same(e, esp, 16); p.msr = same(e, msr, 16); p.windows_basic = same(e, basic, 16);
		static char const hn[] = "GENODE";
		bool h = true; for (int j = 0; hn[j]; ++j) if (p.name[j] != hn[j]) h = false;
		p.hermos = h && p.name[6] == 0;
	}

	/* free gaps between the used ranges (sorted by start), within the usable area */
	uint64_t const first_usable = get64(hdr + 40), last_usable = get64(hdr + 48);
	uint64_t cur = first_usable;
	for (;;) {
		uint64_t next = ~0ull, next_last = 0;
		for (unsigned i = 0; i < out.part_count; ++i)
			if (out.parts[i].first >= cur && out.parts[i].first < next) { next = out.parts[i].first; next_last = out.parts[i].last; }
		/* a partition that starts before cur but reaches past it pushes cur on */
		for (unsigned i = 0; i < out.part_count; ++i)
			if (out.parts[i].first < cur && out.parts[i].last >= cur) { next = cur; next_last = out.parts[i].last; }
		uint64_t const gap_last = (next == ~0ull ? last_usable + 1 : next) - 1;
		if (gap_last >= cur && gap_last + 1 - cur >= (1ull << 30) / SECTOR && out.gap_count < Disk_layout::MAX_GAPS)
			out.gaps[out.gap_count++] = Disk_layout::Gap { cur, gap_last };
		if (next == ~0ull) break;
		cur = next_last + 1;
		if (cur > last_usable) break;
	}
	/* largest first */
	for (unsigned i = 0; i < out.gap_count; ++i)
		for (unsigned j = i + 1; j < out.gap_count; ++j)
			if (out.gaps[j].bytes() > out.gaps[i].bytes()) { Disk_layout::Gap t = out.gaps[i]; out.gaps[i] = out.gaps[j]; out.gaps[j] = t; }
	return true;
}


/* the size in sectors of the payload's partition with this GPT name (0: none) */
static inline uint64_t payload_part_sectors(uint8_t const *payload, size_t size, char const *name)
{
	if (size < 34 * SECTOR) return 0;
	uint8_t const *h = payload + SECTOR;
	static char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
	if (!same(h, sig, 8)) return 0;
	uint64_t const elba = get64(h + 72); uint32_t const n = get32(h + 80), esz = get32(h + 84);
	if (esz != 128 || n > 128 || (elba * SECTOR + (uint64_t)n * esz) > size) return 0;
	for (uint32_t i = 0; i < n; ++i) {
		uint8_t const *e = payload + elba * SECTOR + i * esz;
		if (gpt_name_is(e, name)) return get64(e + 40) - get64(e + 32) + 1;
	}
	return 0;
}

} /* namespace Installer */

#endif /* _HERMOS_INSTALLER_DISK_H_ */
