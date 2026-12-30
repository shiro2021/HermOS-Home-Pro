/*
 * Small differences between Genode releases that HermOS code has to bridge.
 *
 * Root_directory(env, alloc, config) exists in every release; the two-argument form only in newer ones.
 * Always passing a (here empty) config node builds on both.
 */
#pragma once
#include <base/node.h>
#include <os/vfs.h>

namespace Hermos {

	static inline Genode::Node const &empty_vfs_config()
	{
		/* HID: Genode 26.11 parses configuration nodes only as HID, no longer as XML */
		static char const text[] = "vfs\n";
		static Genode::Node node(Genode::Const_byte_range_ptr(text, sizeof(text) - 1));
		return node;
	}

	/* Genode 26.11 passes the modification time of a new file or directory ({ } = unknown, as fs_tool does) */
	template <typename DIR>
	static inline Genode::New_file new_file(DIR &dir, Genode::Directory::Path const &path)
	{
		if constexpr (requires { Genode::New_file(dir, path, { }); }) return Genode::New_file(dir, path, { });
		else                                                          return Genode::New_file(dir, path);
	}

	template <typename DIR>
	static inline Genode::Append_file append_file(DIR &dir, Genode::Directory::Path const &path)
	{
		if constexpr (requires { Genode::Append_file(dir, path, { }); }) return Genode::Append_file(dir, path, { });
		else                                                             return Genode::Append_file(dir, path);
	}

	template <typename DIR>
	static inline void create_directory(DIR &dir, Genode::Directory::Path const &path)
	{
		if constexpr (requires { dir.create_sub_directory(path, { }); }) dir.create_sub_directory(path, { });
		else                                                             dir.create_sub_directory(path);
	}

	/* opening a file for appending and closing it again writes everything to the disk */
	template <typename DIR>
	static inline void sync_file(DIR &dir, Genode::Directory::Path const &path)
	{
		if constexpr (requires { Genode::Append_file(dir, path, { }); }) Genode::Append_file { dir, path, { } };
		else                                                             Genode::Append_file { dir, path };
	}
}
