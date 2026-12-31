/* host stand-ins for the few Genode calls of mykee_router */
#pragma once
namespace Libc { struct Env { }; struct Component { static void construct(Env &); };
	template <typename F> void with_libc(F const &f) { f(); } }
