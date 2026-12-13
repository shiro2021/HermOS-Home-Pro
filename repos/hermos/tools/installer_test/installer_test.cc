/*
 * Host test of the installer core (src/app/desktop_builder/installer_disk.h).
 *
 *   g++ -O2 -std=c++17 -I src/app/desktop_builder tools/installer_test/installer_test.cc -o installer_test
 *   truncate -s 8G disk.img
 *   ./installer_test system.img disk.img <data-partition-GiB>
 *   sgdisk -v disk.img ; e2fsck -fn <data partition>
 *
 *   ./installer_test x disk.img 0 scan                  what the planner sees
 *   ./installer_test system.img disk.img 20 alongside   install into the largest free gap
 *   ./installer_test system.img disk.img 20 replace N   install over GPT entry N
 *   ./installer_test system.img disk.img 0 update       rewrite an installed HermOS's boot + system
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>
#include "installer_disk.h"

static bool wr(void *c, uint64_t off, void const *b, size_t n) { return pwrite(*(int *)c, b, n, (off_t)off) == (ssize_t)n; }
static bool rd(void *c, uint64_t off, void *b, size_t n)       { return pread (*(int *)c, b, n, (off_t)off) == (ssize_t)n; }

int main(int argc, char **argv)
{
	if (argc < 4) { fprintf(stderr, "usage: %s payload disk data-GiB\n", argv[0]); return 2; }
	FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
	fseek(f, 0, SEEK_END); size_t psz = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
	std::vector<uint8_t> payload(psz); if (fread(payload.data(), 1, psz, f) != psz) return 1; fclose(f);
	int fd = open(argv[2], O_RDWR); if (fd < 0) { perror(argv[2]); return 1; }
	struct stat st; fstat(fd, &st);

	Installer::Io io { &fd, wr, rd };
	if (argc > 4 && !strcmp(argv[4], "find")) {       /* ./installer_test x disk 0 find */
		Installer::PartInfo pi;
		bool const gpt = Installer::find_partition(io, "HERMOS-DATA", pi);
		printf("gpt=%d found=%d number=%u first=%llu last=%llu (%llu MiB)\n", gpt, pi.found, pi.number,
		       (unsigned long long)pi.first, (unsigned long long)pi.last, (unsigned long long)(pi.bytes() >> 20));
		return pi.found ? 0 : 1;
	}
	uint64_t const sectors = (uint64_t)st.st_size / 512;
	Installer::Disk_layout lay;
	if (!Installer::scan_disk(io, sectors, lay)) { fprintf(stderr, "scan: read error\n"); return 1; }
	if (argc > 4 && !strcmp(argv[4], "scan")) {
		printf("gpt=%d alongside_ok=%d anything=%d entries_crc=%08x\n", lay.gpt, lay.usable_for_alongside, lay.anything, lay.entries_crc);
		for (unsigned i = 0; i < lay.part_count; ++i) {
			auto const &q = lay.parts[i];
			printf("part %u %llu..%llu %llu MiB '%s'%s%s%s%s\n", q.entry, (unsigned long long)q.first, (unsigned long long)q.last,
			       (unsigned long long)(q.bytes() >> 20), q.name, q.esp ? " ESP" : "", q.msr ? " MSR" : "",
			       q.windows_basic ? " BASIC" : "", q.hermos ? " HERMOS" : "");
		}
		for (unsigned i = 0; i < lay.gap_count; ++i)
			printf("gap %llu..%llu %llu MiB\n", (unsigned long long)lay.gaps[i].first, (unsigned long long)lay.gaps[i].last,
			       (unsigned long long)(lay.gaps[i].bytes() >> 20));
		return 0;
	}
	Installer::Params p { payload.data(), psz, sectors, (uint64_t)(atof(argv[3]) * 1024.0 * 1024 * 1024),
	                      (uint64_t)time(nullptr) ^ ((uint64_t)getpid() << 20), (uint32_t)time(nullptr) };
	if (argc > 4 && !strcmp(argv[4], "alongside")) {
		if (!lay.gpt || !lay.gap_count) { fprintf(stderr, "no GPT or no free gap\n"); return 1; }
		p.mode = Installer::Params::Mode::ALONGSIDE;
		p.region_first = lay.gaps[0].first; p.region_last = lay.gaps[0].last;
		p.expect_entries_crc = lay.entries_crc;
	}
	if (argc > 4 && !strcmp(argv[4], "update")) {
		p.mode = Installer::Params::Mode::UPDATE;
		p.expect_entries_crc = lay.entries_crc;
	}
	if (argc > 5 && !strcmp(argv[4], "replace")) {
		unsigned const want = (unsigned)atoi(argv[5]);
		bool ok = false;
		for (unsigned i = 0; i < lay.part_count; ++i) if (lay.parts[i].entry == want) {
			p.mode = Installer::Params::Mode::ALONGSIDE; p.replace_entry = want;
			p.region_first = lay.parts[i].first; p.region_last = lay.parts[i].last; ok = true;
		}
		if (!ok) { fprintf(stderr, "no entry %u\n", want); return 1; }
		p.expect_entries_crc = lay.entries_crc;
	}
	static Installer::Job job(io, p);
	if (!job.start()) { fprintf(stderr, "start failed: %s\n", job.error()); return 1; }
	printf("boot sectors %llu, data LBA %llu..%llu\n", (unsigned long long)job.boot_sectors(),
	       (unsigned long long)job.data_first_lba(), (unsigned long long)job.data_last_lba());
	unsigned last = 101;
	while (job.step()) { if (job.percent() != last) { last = job.percent(); if (last % 10 == 0) printf("%u%%\n", last); } }
	if (job.phase() != Installer::Phase::DONE) { fprintf(stderr, "FAILED: %s\n", job.error()); return 1; }
	printf("DONE\n");
	return 0;
}
