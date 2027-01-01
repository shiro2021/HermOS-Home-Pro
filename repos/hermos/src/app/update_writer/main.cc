/*
 * \brief  Installs a downloaded HermOS into the free system area
 *
 * Has the download (read-only) and the one partition that the running system does not use, nothing
 * else: no network, no GUI, no other partition. Config: size, area, sha256. For a small update also
 * change_size and change_sha256, and /dev/old, the running system area, read-only. Started a second time
 * with "switch: a|b" or "menu: yes", it has only the boot partition: it makes GRUB start that area next time,
 * or brings the start menu up to date (menu.h). Answers with the report
 * "state": "<step> <percent>\n" while it works, "done ok\n" or "done <reason>\n" at the end.
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <report_session/connection.h>
#include <util/string.h>
#include <fcntl.h>
#include <unistd.h>
#include "slot_writer.h"
#include "grub_env.h"
#include "menu.h"

extern char const _binary_esp_grub_cfg_start[], _binary_esp_grub_cfg_end[];

namespace {
	struct State
	{
		Report::Connection         report;
		Genode::Attached_dataspace ds;
		unsigned run { 0 };
		char     last_step[16] { };
		unsigned last_pct { 1000 };

		State(Genode::Env &env) : report(env, "state", 4096), ds(env.rm(), report.dataspace()) { }

		void submit(char const *a, char const *b)
		{
			Genode::String<80> const s(run, " ", a, " ", b, "\n");
			Genode::memcpy(ds.local_addr<char>(), s.string(), s.length());
			report.submit(s.length());
		}

		static void progress(void *ctx, char const *step, unsigned pct)
		{
			State &s = *static_cast<State *>(ctx);
			if (s.last_pct == pct && !strcmp(s.last_step, step)) return;
			if (strcmp(s.last_step, step)) Genode::log("update_writer: ", step);
			s.last_pct = pct; Genode::copy_cstring(s.last_step, step, sizeof s.last_step);
			s.submit(step, Genode::String<8>(pct).string());
		}
	};

	/* the next start, and only that one, takes the new area; its desktop makes it permanent */
	char const *switch_to(char area)
	{
		int const fd = open("/dev/boot", O_RDWR);
		if (fd < 0) return "no_env";
		static uint8_t buf[64*1024 + Installer::ENV_SIZE];
		char const *result = "no_env";
		off_t at = -1;
		for (off_t off = 0; at < 0 && off < off_t(256) << 20; off += 64*1024) {
			ssize_t const n = pread(fd, buf, sizeof buf, off);
			if (n < Installer::ENV_SIZE) break;
			for (ssize_t i = 0; i < 64*1024 && i + Installer::ENV_SIZE <= n; i += 512)
				if (Installer::is_grubenv(buf + i)) { at = off + i; break; }
		}
		uint8_t old[Installer::ENV_SIZE], want[Installer::ENV_SIZE], got[Installer::ENV_SIZE];
		Installer::Grub_env env { };
		if (at >= 0 && pread(fd, old, sizeof old, at) == ssize_t(sizeof old) && env.read_from(old)
		 && (area == 'a' ? env.a : env.b) && env.booted != area) {
			env.trying = env.pending = area;
			env.write_to(want);
			result = pwrite(fd, want, sizeof want, at) == ssize_t(sizeof want) && !fsync(fd)
			      && pread(fd, got, sizeof got, at) == ssize_t(sizeof got) && !memcmp(want, got, sizeof got)
			       ? "ok" : "write_failed";
		}
		close(fd);
		return result;
	}
}

void Libc::Component::construct(Libc::Env &env)
{
	static State state { env };
	Genode::Attached_rom_dataspace config { env, "config" };
	uint64_t const size = config.node().attribute_value("size", (Genode::uint64_t)0);
	uint64_t const area = config.node().attribute_value("area", (Genode::uint64_t)0);
	Genode::String<65> const sha = config.node().attribute_value("sha256", Genode::String<65>());

	uint64_t const change_size = config.node().attribute_value("change_size", (Genode::uint64_t)0);
	Genode::String<65> const change_sha = config.node().attribute_value("change_sha256", Genode::String<65>());

	state.run = config.node().attribute_value("run", 0u);
	Genode::String<4> const area_name = config.node().attribute_value("switch", Genode::String<4>());

	Libc::with_libc([&] {
		if (config.node().attribute_value("menu", false)) {
			int const fd = open("/dev/boot", O_RDWR);
			char const *r = fd < 0 ? "no_menu" : Update::replace_menu(_binary_esp_grub_cfg_start, size_t(_binary_esp_grub_cfg_end - _binary_esp_grub_cfg_start),
				[&] (void *p, size_t n, uint64_t at) { return long(pread(fd, p, n, off_t(at))); },
				[&] (void const *p, size_t n, uint64_t at) { return long(pwrite(fd, p, n, off_t(at))); },
				[&] { return fsync(fd); });
			if (fd >= 0) close(fd);
			Genode::log("update_writer: start menu: ", r);
			state.submit("done", r);
			return;
		}
		if (area_name == "a" || area_name == "b") {
			char const *r = switch_to(area_name.string()[0]);
			Genode::log("update_writer: next start from area ", area_name, ": ", r);
			state.submit("done", r);
			return;
		}
		static uint8_t buf[Update::CHUNK];
		char const *result = "no_file";
		int const f = open("/updates/system.part", O_RDONLY);
		int const a = f < 0 ? -1 : open("/dev/area", O_RDWR);
		if (f >= 0 && a < 0) result = "no_area";
		if (f >= 0 && a >= 0) {
			Update::Io const io { f, a, &state, State::progress, pwrite, pread };
			if (change_size) {
				static Update::Change change { };
				int const old = open("/dev/old", O_RDONLY);
				if (old < 0) result = "other_system";
				else {
					Update::Small const small { change_size, change_sha.string(), old };
					result = Update::write_system(io, size, area, sha.string(), buf, &change, small);
					close(old);
				}
			} else
				result = Update::write_system(io, size, area, sha.string(), buf);
		}
		if (f >= 0) close(f);
		if (a >= 0) close(a);
		Genode::log("update_writer: ", result);
		state.submit("done", result);
	});
}
