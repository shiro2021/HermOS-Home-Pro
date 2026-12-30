/*
 * \brief  Starts threads on all its processors and touches fresh memory, as a program does while it opens (run/freeze.run)
 */
#include <base/attached_ram_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
#include <base/entrypoint.h>
#include <base/rpc_server.h>
#include <base/rpc_client.h>
#include <base/log.h>
#include <timer_session/connection.h>
using namespace Genode;

struct Worker : Thread
{
	Env &_env;
	Worker(Env &env, Affinity::Location l) : Thread(env, "worker", Stack_size { 16*1024 }, l), _env(env) { start(); }
	void entry() override
	{
		for (unsigned round = 0; ; round++) {
			Attached_ram_dataspace ds(_env.ram(), _env.rm(), 256*1024);
			for (size_t i = 0; i < ds.size(); i += 4096) ds.local_addr<char>()[i] = char(round);
		}
	}
};

/* calls between the threads of the program itself, across processors: it gets killed in the middle of them */
struct Echo : Interface
{
	virtual int echo(int) = 0;
	GENODE_RPC(Rpc_echo, int, echo, int);
	GENODE_RPC_INTERFACE(Rpc_echo);
};

struct Echo_component : Rpc_object<Echo>
{
	Env &_env;
	Echo_component(Env &env) : _env(env) { }
	int echo(int v) override
	{
		/* page faults inside the call: the pager may be gone already when the program is being removed */
		Attached_ram_dataspace ds(_env.ram(), _env.rm(), 16*4096);
		for (size_t i = 0; i < ds.size(); i += 4096) ds.local_addr<char>()[i] = char(v);
		return v + ds.local_addr<char>()[4096];
	}
};

struct Caller : Thread
{
	Capability<Echo> _cap;
	Caller(Env &env, Affinity::Location l, Capability<Echo> cap) : Thread(env, "caller", Stack_size { 16*1024 }, l), _cap(cap) { start(); }
	void entry() override { for (int i = 0; ; i++) { _cap.call<Echo::Rpc_echo>(i); if (i == 3) log("calling across processors"); } }
};

struct Main
{
	Env &_env; Heap _heap { _env.ram(), _env.rm() };
	Timer::Connection _timer { _env };
	Main(Env &env) : _env(env)
	{
		Affinity::Space const space = env.cpu().affinity_space();
		log("started");
		/* FREEZE_IDLE: only start and end, no load */
		Attached_rom_dataspace config(env, "config");
		if (config.node().attribute_value("idle", false)) return;
		for (unsigned i = 0; i < space.total(); i++) new (_heap) Worker(env, space.location_of_index(int(i)));
		for (unsigned i = 0; i < space.total() && i < 4; i++) {
			auto &ep = *new (_heap) Entrypoint(env, 16*1024, "echo", space.location_of_index(int(i)));
			Capability<Echo> const cap = ep.manage(*new (_heap) Echo_component(env));
			for (unsigned j = 0; j < space.total() && j < 4; j++)
				if (j != i) new (_heap) Caller(env, space.location_of_index(int(j)), cap);
		}
	}
};
void Component::construct(Env &env) { static Main main(env); }
