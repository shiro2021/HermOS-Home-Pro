/*
 * \brief  Creates the folders of the apps on the data partition
 * \author HermOS
 * \date   2026-12-26
 *
 * The file system server gives every app only its own folders and refuses a session to a folder that
 * does not exist. This component creates them first. It announces the ROM "ready" afterwards, and
 * init keeps an app that asks for this ROM waiting until then.
 */

#include <base/attached_ram_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
#include <base/log.h>
#include <base/rpc_server.h>
#include <os/vfs.h>
#include <rom_session/rom_session.h>
#include <os/static_root.h>
#include <util/reconstructible.h>
#include <hermos_compat/vfs.h>

namespace Hermos_folders { using namespace Genode; struct Ready; struct Main; }


struct Hermos_folders::Ready : Rpc_object<Rom_session>
{
	Attached_ram_dataspace _ds;

	Ready(Env &env) : _ds(env.ram(), env.rm(), 4096) { copy_cstring(_ds.local_addr<char>(), "ready\n-\n", 9); }

	Rom_dataspace_capability dataspace() override { return static_cap_cast<Rom_dataspace>(static_cap_cast<Dataspace>(_ds.cap())); }
	void sigh(Signal_context_capability) override { }
};


struct Hermos_folders::Main
{
	Env                   &_env;
	Heap                   _heap   { _env.ram(), _env.rm() };
	Attached_rom_dataspace _config { _env, "config" };
	Constructible<Root_directory> _vfs { };
	Ready                  _ready  { _env };
	Static_root<Rom_session> _root { _env.ep().manage(_ready) };

	Main(Env &env) : _env(env)
	{
		_config.node().with_optional_sub_node("vfs", [&] (Node const &vfs) { _vfs.construct(_env, _heap, vfs); });
		if (!_vfs.constructed()) { error("hermos_folders: no file system configured"); return; }

		_config.node().for_each_sub_node("folder", [&] (Node const &node) {
			Directory::Path const name = node.attribute_value("name", Directory::Path());
			if (name.length() <= 1 || _vfs->directory_exists(name)) return;
			Hermos::create_directory(*_vfs, name);
			if (_vfs->directory_exists(name)) log("hermos_folders: created ", name);
			else                             error("hermos_folders: cannot create ", name);
		});

		_env.parent().announce(_env.ep().manage(_root));
	}
};


void Component::construct(Genode::Env &env) { static Hermos_folders::Main main(env); }
