/*
 * \brief  Test for hold_cpu: counts in memory and with a second thread; a hold must stop both
 */
#include <base/component.h>
#include <base/log.h>
#include <base/thread.h>
#include <timer_session/connection.h>

using namespace Genode;

struct Spinner : Thread
{
	unsigned long volatile rounds { 0 };
	Spinner(Env &env) : Thread(env, "spinner", Stack_size { 16*1024 }) { start(); }
	void entry() override { for (;;) rounds = rounds + 1; }     /* never blocks: only a real pause stops it */
};

struct Main
{
	Env &_env; Timer::Connection _timer { _env }; Spinner _spinner { _env };
	unsigned _count { 0 };
	Signal_handler<Main> _sigh { _env.ep(), *this, &Main::_tick };
	void _tick() { log("tick ", ++_count, " spinner ", (unsigned long)_spinner.rounds); }
	Main(Env &env) : _env(env) { _timer.sigh(_sigh); _timer.trigger_periodic(500*1000); }
};
void Component::construct(Env &env) { static Main main(env); }
