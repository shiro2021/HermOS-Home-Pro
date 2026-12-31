/*
 * \brief  CPU service that can put a component on hold
 *
 * Sits between core and the components whose CPU session is routed here. Every session is passed on
 * to core unchanged (quota included); the only addition is a list of the threads in it. As long as
 * the configuration names a component, all its threads are paused: it keeps its memory, windows and
 * sessions and continues where it stopped.
 *
 *   config
 *   + hold | label: apps -> clock0
 *
 * On Genode's own kernel (base-hw) it also sorts the programs into the kernel's scheduling groups, so
 * that many busy programs do not slow down the system or a film (see 'group').
 *
 * A label covers the component and everything below it. Core's thread capabilities go to the clients
 * directly, so nothing is slower while nothing is on hold.
 */

#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
#include <base/id_space.h>
#include <base/log.h>
#include <base/registry.h>
#include <base/rpc_server.h>
#include <base/session_label.h>
#include <cpu_session/client.h>
#include <cpu_thread/client.h>
#include <root/component.h>
#include <util/arg_string.h>

namespace Hold {
	using namespace Genode;
	struct Session;
	struct Root;
	struct Main;
}


/*
 * Priority for the scheduling group of a component, as base-hw's platform_thread.h reads it after the
 * init around us has halved it (prio_levels: 2, hold_cpu itself at priority: -1).
 *
 * The first level of a label is an init that starts and ends programs: it must not queue behind them.
 * NOVA has strict priorities, the upper ones would starve the lower ones: there all stay equal.
 */
namespace Hold {

	enum { PARENTS = 0, MULTIMEDIA = 0x4000, PROGRAMS = 0x6000, BACKGROUND = 0x8000 };

	static unsigned group(Session_label const &label)
	{
		char const *name = nullptr;
		for (char const *c = label.string(); *c; c++)
			if (!strcmp(c, " -> ", 4)) { name = c + 4; break; }
		if (!name) return PARENTS;
		auto starts = [&] (char const *s) { return !strcmp(name, s, strlen(s)); };
		if (starts("shiro_brain") || starts("wbload"))                    return BACKGROUND;
		if (starts("lyra") || starts("mixer") || starts("waveform_player")) return MULTIMEDIA;
		return PROGRAMS;
	}

	struct Args
	{
		char string[512];
		Args(char const *args, bool groups)
		{
			copy_cstring(string, args, sizeof(string));
			if (groups)
				Arg_string::set_arg(string, sizeof(string), "priority",
				                    String<16>(group(session_label_from_args(args))).string());
		}
	};
}


struct Hold::Session : Rpc_object<Cpu_session>
{
	struct Thread_entry
	{
		Registry<Thread_entry>::Element _elem;
		Thread_capability const cap;
		Thread_entry(Registry<Thread_entry> &r, Thread_capability cap) : _elem(r, *this), cap(cap) { }
	};

	Env                     &_env;
	Allocator               &_alloc;
	Parent::Client           _parent_client { };
	Id_space<Parent::Client>::Element const _id { _parent_client, _env.id_space() };
	Cpu_session_client       _cpu;
	Session_label      const _label;
	Registry<Thread_entry>   _threads { };
	bool                     _held { false };

	Registry<Session>::Element _elem;

	Session(Env &env, Allocator &alloc, Registry<Session> &sessions, char const *args, Affinity const &affinity,
	        bool groups)
	:
		_env(env), _alloc(alloc),
		_cpu(env.session<Cpu_session>(_id.id(), Parent::Session_args(Args(args, groups).string), affinity)),
		_label(session_label_from_args(args)), _elem(sessions, *this)
	{ }

	~Session()
	{
		_threads.for_each([&] (Thread_entry &t) { destroy(_alloc, &t); });
		_env.close(_id.id());
	}

	using Label = String<160>;

	bool _below(Label const &label) const
	{
		String<176> const parent { label, " -> " };
		return label.length() > 1
		    && (_label == label || !strcmp(_label.string(), parent.string(), parent.length() - 1));
	}

	void apply(Node const &config)
	{
		bool hold = false;
		config.for_each_sub_node("hold", [&] (Node const &node) {
			hold |= _below(node.attribute_value("label", Label())); });
		if (hold == _held) return;
		_held = hold;
		unsigned count = 0;
		_threads.for_each([&] (Thread_entry &t) {
			Cpu_thread_client thread(t.cap);
			if (_held) thread.pause(); else thread.resume();
			++count; });
		log(_label, _held ? ": on hold (" : ": continues (", count, " threads)");
	}

	void upgrade(char const *args) { _env.upgrade(_id.id(), args); }


	/***************************
	 ** CPU session interface **
	 ***************************/

	Create_thread_result create_thread(Capability<Pd_session> pd, Name const &name,
	                                   Affinity::Location location, addr_t utcb) override
	{
		Create_thread_result const result = _cpu.create_thread(pd, name, location, utcb);
		result.with_result(
			[&] (Thread_capability cap) { new (_alloc) Thread_entry(_threads, cap); },
			[&] (Create_thread_error) { });
		return result;
	}

	void kill_thread(Thread_capability cap) override
	{
		_threads.for_each([&] (Thread_entry &t) { if (t.cap == cap) destroy(_alloc, &t); });
		_cpu.kill_thread(cap);
	}

	void exception_sigh(Signal_context_capability sigh) override { _cpu.exception_sigh(sigh); }
	Affinity::Space affinity_space() const override { return _cpu.affinity_space(); }
	Dataspace_capability trace_control() override { return _cpu.trace_control(); }
	Capability<Native_cpu> native_cpu() override { return _cpu.native_cpu(); }
};


struct Hold::Root : Rpc_object<Typed_root<Cpu_session>>
{
	Env              &_env;
	Allocator        &_alloc;
	Attached_rom_dataspace const &_config;
	Registry<Session> sessions { };

	bool const _groups = _own_kernel();

	bool _own_kernel()
	{
		bool result = false;
		try {
			Attached_rom_dataspace info { _env, "platform_info" };
			info.node().with_optional_sub_node("kernel", [&] (Node const &n) {
				result = n.attribute_value("name", String<16>()) == "hw"; });
		} catch (...) { }
		if (result) log("programs are sorted into the kernel's scheduling groups");
		return result;
	}

	Root(Env &env, Allocator &alloc, Attached_rom_dataspace const &config)
	: _env(env), _alloc(alloc), _config(config) { }

	void _with_session(Session_capability const cap, auto const &fn)
	{
		if (cap.valid())
			sessions.for_each([&] (Session &s) { if (s.cap() == cap) fn(s); });
	}

	Result session(Session_args const &args, Affinity const &affinity) override
	{
		if (!args.valid_string()) return Session_error::DENIED;
		try {
			Session &s = *new (_alloc) Session(_env, _alloc, sessions, args.string(), affinity, _groups);
			_env.ep().manage(s);
			s.apply(_config.node());
			return Session_capability { s.cap() };
		}
		catch (Insufficient_ram_quota) { return Session_error::INSUFFICIENT_RAM;  }
		catch (Insufficient_cap_quota) { return Session_error::INSUFFICIENT_CAPS; }
		catch (Out_of_ram)             { return Session_error::INSUFFICIENT_RAM;  }
		catch (Out_of_caps)            { return Session_error::INSUFFICIENT_CAPS; }
		catch (...)                    { return Session_error::DENIED; }
	}

	void upgrade(Session_capability const cap, Upgrade_args const &args) override
	{
		if (args.valid_string()) _with_session(cap, [&] (Session &s) { s.upgrade(args.string()); });
	}

	void close(Session_capability const cap) override
	{
		_with_session(cap, [&] (Session &s) { _env.ep().dissolve(s); destroy(_alloc, &s); });
	}
};


struct Hold::Main
{
	Env                   &_env;
	Heap                   _heap   { _env.ram(), _env.rm() };
	Attached_rom_dataspace _config { _env, "config" };
	Root                   _root   { _env, _heap, _config };
	Signal_handler<Main>   _config_handler { _env.ep(), *this, &Main::_handle_config };

	void _handle_config()
	{
		_config.update();
		_root.sessions.for_each([&] (Session &s) { s.apply(_config.node()); });
	}

	Main(Env &env) : _env(env)
	{
		_config.sigh(_config_handler);
		_env.parent().announce(_env.ep().manage(_root));
	}
};


void Component::construct(Genode::Env &env) { static Hold::Main main(env); }
