/*
 * \brief  Starts threads on all its processors and touches fresh memory, as a program does while it opens (run/freeze.run)
 */
#include <base/attached_ram_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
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

struct Main
{
	Env &_env; Heap _heap { _env.ram(), _env.rm() };
	Timer::Connection _timer { _env };
	Main(Env &env) : _env(env)
	{
		Affinity::Space const space = env.cpu().affinity_space();
		for (unsigned i = 0; i < space.total(); i++) new (_heap) Worker(env, space.location_of_index(int(i)));
	}
};
void Component::construct(Env &env) { static Main main(env); }
