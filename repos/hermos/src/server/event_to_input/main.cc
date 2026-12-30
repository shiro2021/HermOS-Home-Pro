/*
 * HermOS input distributor
 *
 * Genode's PC device stack publishes filtered key and pointer events through
 * Event sessions (drivers/event_filter). Nitpicker and GUI clients consume
 * Input sessions. This component is the single place where the two meet.
 *
 * It serves *several* Input clients at once, each with its own event queue,
 * and mirrors every event into all of them:
 *
 *   drivers (usb_hid, ps2) --Event--> distributor --Input--> nitpicker
 *                                                \--Input--> hermes_shell
 *
 * Nitpicker needs the stream to implement its click-to-focus policy; the shell
 * keeps a direct session because it draws its own pointer and text field. Any
 * further client - an application window - is served without changing this
 * component.
 */

#include <timer_session/connection.h>
#include <base/component.h>
#include <base/attached_rom_dataspace.h>
#include <base/heap.h>
#include <base/attached_ram_dataspace.h>
#include <base/rpc_server.h>
#include <base/session_object.h>
#include <event_session/event_session.h>
#include <input/component.h>
#include <input/root.h>
#include <os/reporter.h>
#include <root/component.h>
#include <util/misc_math.h>
#include <util/reconstructible.h>

#include <hermos_keyboard/layout.h>

using namespace Genode;

namespace Hermos::Event_to_input {

struct Distributor;

/**
 * One Input client (nitpicker, the shell, or an application)
 */
struct Input_session : Session_object<Input::Session>
{
	Input::Session_component _component;

	Input_session(Env &env, Resources const &resources, Label const &label,
	              Input::Session_component::Action &action)
	:
		Session_object<Input::Session>(env.ep(), resources, label),
		_component(env.ep(), env.ram(), env.rm(), action)
	{
		/* a client that never enabled its queue would silently lose events */
		_component.event_queue().enabled(true);
		log("HermOS input client connected: '", label.string(), "'");
	}

	Dataspace_capability dataspace() override { return _component.dataspace(); }
	bool pending() const override             { return _component.pending(); }
	int  flush() override                     { return _component.flush(); }
	void sigh(Signal_context_capability s) override { _component.sigh(s); }
	void exclusive(bool enabled) override     { _component.exclusive(enabled); }

	void submit(Input::Event const &event) { _component.submit(event); }
};


/**
 * Fan-out of one event stream to every connected Input client
 */
struct Distributor
{
	enum { MAX_CLIENTS = 8 };

	Input_session *_client[MAX_CLIENTS] { };

	unsigned num_clients() const
	{
		unsigned n = 0;
		for (Input_session *c : _client) if (c) n++;
		return n;
	}

	void add(Input_session &session)
	{
		for (Input_session *&c : _client)
			if (!c) { c = &session; return; }

		warning("input distributor is full; client dropped");
	}

	void remove(Input_session &session)
	{
		for (Input_session *&c : _client)
			if (c == &session) { c = nullptr; return; }
	}

	void submit(Input::Event const &event)
	{
		for (Input_session *c : _client)
			if (c) c->submit(event);
	}
};


/**
 * A held key types again and again (config "repeat: yes")
 *
 * Only here the time between press and release is right: a program may get the release late while the
 * desktop is busy. The clients see further presses of the same key without a release in between.
 */
struct Key_repeat
{
	enum { DELAY_US = 450*1000, PERIOD_US = 33*1000 };

	Distributor      &_distributor;
	Timer::Connection _timer;
	Input::Keycode    _key { Input::KEY_UNKNOWN };
	Codepoint         _cp  { Codepoint::INVALID };
	bool              _command = false;      /* Ctrl, Alt, or Meta is held: shortcuts do not repeat */
	Signal_handler<Key_repeat> _handler;

	static bool _wanted(Input::Keycode key, Codepoint cp)
	{
		using namespace Input;
		switch (key) {
		case KEY_ENTER: case KEY_KPENTER: case KEY_TAB: case KEY_ESC: return false;
		case KEY_BACKSPACE: case KEY_DELETE: case KEY_LEFT: case KEY_RIGHT: case KEY_UP: case KEY_DOWN:
		case KEY_PAGEUP: case KEY_PAGEDOWN: return true;
		default: return cp.valid() && cp.value >= 32 && cp.value != 127;
		}
	}

	static bool _is_command(Input::Keycode key)
	{
		using namespace Input;
		return key == KEY_LEFTCTRL || key == KEY_RIGHTCTRL || key == KEY_LEFTALT || key == KEY_LEFTMETA || key == KEY_RIGHTMETA;
	}

	void _handle()
	{
		if (_key == Input::KEY_UNKNOWN) return;
		_distributor.submit(Input::Event(Input::Press_char { _key, _cp }));
		_timer.trigger_once(PERIOD_US);
	}

	void press(Input::Keycode key, Codepoint cp)
	{
		if (_is_command(key)) _command = true;
		_key = Input::KEY_UNKNOWN;
		if (_command || !_wanted(key, cp)) return;
		_key = key; _cp = cp;
		_timer.trigger_once(DELAY_US);
	}

	void release(Input::Keycode key)
	{
		if (_is_command(key)) _command = false;
		if (key == _key) _key = Input::KEY_UNKNOWN;
	}

	Key_repeat(Env &env, Distributor &distributor)
	: _distributor(distributor), _timer(env), _handler(env.ep(), *this, &Key_repeat::_handle) { _timer.sigh(_handler); }
};


/**
 * Ctrl+Alt+Del restarts the computer, also when the desktop hangs (config "system: yes")
 *
 * The keys pass here before they reach the desktop. What the desktop itself asks for (restart, switch
 * off) arrives as ROM "system_request" and is passed on.
 */
struct Rescue
{
	Attached_rom_dataspace _request;
	Reporter               _system;
	bool _ctrl = false, _alt = false, _done = false;
	Signal_handler<Rescue> _handler;

	void _power(String<16> const &state)
	{
		if (_done) return;
		_done = true;
		log("HermOS power: ", state);
		(void)_system.generate([&] (Generator &g) { g.attribute("state", state); });
	}

	void _handle()
	{
		_request.update();
		if (!_request.valid()) return;
		String<16> const state = _request.node().attribute_value("state", String<16>());
		if (state == "reset" || state == "poweroff") _power(state);
	}

	void key(Input::Keycode k, bool pressed)
	{
		if (k == Input::KEY_LEFTCTRL || k == Input::KEY_RIGHTCTRL) _ctrl = pressed;
		if (k == Input::KEY_LEFTALT)                               _alt  = pressed;
		if (pressed && _ctrl && _alt && (k == Input::KEY_DELETE || k == Input::KEY_KPDOT)) {
			log("HermOS: Ctrl+Alt+Del");
			_power("reset");
		}
	}

	Rescue(Env &env)
	: _request(env, "system_request"), _system(env, "system", "system", 4096), _handler(env.ep(), *this, &Rescue::_handle)
	{
		_system.enabled(true);
		_request.sigh(_handler);
		_handle();
	}
};


struct Event_session : Session_object<Event::Session, Event_session>
{
	Constructible<Rescue>     rescue { };
	Constructible<Key_repeat> repeat { };

	Attached_ram_dataspace _events;
	Distributor           &_distributor;
	bool _keyboard_seen { false };
	bool _pointer_seen  { false };

	/*
	 * The PC drivers emit key codes without characters. The layout chosen by the user (ROM
	 * "keyboard") decides which character a key types.
	 */
	Hermos::Keyboard::Modifiers _mod { };
	unsigned                    _layout { 0 };

	void layout(unsigned l) { _layout = l; }

	void _modifier(Input::Keycode key, bool pressed)
	{
		if (key == Input::KEY_LEFTSHIFT || key == Input::KEY_RIGHTSHIFT) _mod.shift = pressed;
		if (key == Input::KEY_RIGHTALT)                                  _mod.altgr = pressed;
		if (key == Input::KEY_CAPSLOCK && pressed)                       _mod.caps  = !_mod.caps;
	}

	Codepoint _codepoint_for(Input::Keycode key) const
	{
		unsigned const c = Hermos::Keyboard::character(_layout, key, _mod);
		return Codepoint { c ? c : unsigned(Codepoint::INVALID) };
	}

	Event_session(Env &env, Distributor &distributor)
	:
		Session_object(env.ep(),
		               { .ram_quota = Ram_quota { 128 * 1024 },
		                 .cap_quota = Cap_quota { 8 } },
		               Label()),
		_events(env.ram(), env.rm(), 4096), _distributor(distributor) { }

	Dataspace_capability dataspace() { return _events.cap(); }

	void submit_batch(unsigned count)
	{
		Input::Event const *events = _events.local_addr<Input::Event const>();
		unsigned const capacity = unsigned(_events.size() / sizeof(Input::Event));
		for (unsigned i = 0; i < min(count, capacity); ++i) {

			Input::Event ev = events[i];

			/* track the modifiers before translating */
			ev.handle_press([&] (Input::Keycode key, Input::Codepoint) { _modifier(key, true); if (rescue.constructed()) rescue->key(key, true); });
			ev.handle_release([&] (Input::Keycode key) { _modifier(key, false); if (rescue.constructed()) rescue->key(key, false); });

			/* fill in the missing codepoint for keyboard presses */
			ev.handle_press([&] (Input::Keycode key, Input::Codepoint cp) {
				if (!cp.valid())
					ev = Input::Event(Input::Press_char { key, _codepoint_for(key) });
			});

			ev.handle_press([&] (Input::Keycode key, Input::Codepoint) {
				bool const pointer = key == Input::BTN_LEFT || key == Input::BTN_RIGHT ||
				                     key == Input::BTN_MIDDLE || key == Input::BTN_SIDE ||
				                     key == Input::BTN_EXTRA || key == Input::BTN_TOUCH;
				if (pointer && !_pointer_seen) {
					_pointer_seen = true;
					log("HermOS input bridge received pointer event");
				}
				if (!pointer && !_keyboard_seen) {
					_keyboard_seen = true;
					log("HermOS input bridge received keyboard event");
				}
			});

			ev.handle_release([&] (Input::Keycode key) {
				bool const pointer = key == Input::BTN_LEFT || key == Input::BTN_RIGHT ||
				                     key == Input::BTN_MIDDLE || key == Input::BTN_SIDE ||
				                     key == Input::BTN_EXTRA || key == Input::BTN_TOUCH;
				if (pointer && !_pointer_seen) {
					_pointer_seen = true;
					log("HermOS input bridge received pointer event");
				}
				if (!pointer && !_keyboard_seen) {
					_keyboard_seen = true;
					log("HermOS input bridge received keyboard event");
				}
			});

			ev.handle_absolute_motion([&] (int, int) {
				if (!_pointer_seen) {
					_pointer_seen = true;
					log("HermOS input bridge received pointer event; clients=",
					    _distributor.num_clients());
				}
			});

			_distributor.submit(ev);

			if (repeat.constructed()) {
				ev.handle_press([&] (Input::Keycode key, Input::Codepoint cp) { repeat->press(key, cp); });
				ev.handle_release([&] (Input::Keycode key) { repeat->release(key); });
			}
		}
	}
};

struct Event_root : Static_root<Event::Session>
{
	Event_root(Event_session &session)
	: Static_root<Event::Session>(session.cap()) { }
};


struct Input_root : Root_component<Input_session>
{
	Env                              &_env;
	Distributor                      &_distributor;
	Input::Session_component::Action &_action;

	Input_root(Env &env, Allocator &alloc, Distributor &distributor,
	           Input::Session_component::Action &action)
	:
		Root_component<Input_session>(env.ep(), alloc), _env(env),
		_distributor(distributor), _action(action) { }

	Create_result _create_session(char const *args) override
	{
		Input_session &session = *new (md_alloc()) Input_session {
			_env, session_resources_from_args(args),
			session_label_from_args(args), _action };

		_distributor.add(session);
		return session;
	}

	void _destroy_session(Input_session &session) override
	{
		_distributor.remove(session);
		Root_component<Input_session>::_destroy_session(session);
	}
};


struct Main : Input::Session_component::Action
{
	Env &_env;

	Distributor _distributor { };

	Sliced_heap _heap { _env.ram(), _env.rm() };

	Input_root    _input_root    { _env, _heap, _distributor, *this };
	Event_session _event_session { _env, _distributor };
	Event_root    _event_root    { _event_session };

	void exclusive_input_requested(bool) override { }

	/* only with config "keyboard_rom: yes", as not every scenario provides the ROM */
	Attached_rom_dataspace                _config       { _env, "config" };
	Constructible<Attached_rom_dataspace> _keyboard_rom { };
	Signal_handler<Main>                  _keyboard_handler { _env.ep(), *this, &Main::_handle_keyboard };

	void _handle_keyboard()
	{
		_keyboard_rom->update();
		if (!_keyboard_rom->valid()) return;
		String<8> const id = _keyboard_rom->node().attribute_value("layout", String<8>("us"));
		unsigned const l = Hermos::Keyboard::index_of(id.string());
		_event_session.layout(l);
		log("HermOS keyboard layout: ", Hermos::Keyboard::layouts[l].title);
	}

	Main(Env &env) : _env(env)
	{
		if (_config.node().attribute_value("keyboard_rom", false)) {
			_keyboard_rom.construct(_env, "keyboard");
			_keyboard_rom->sigh(_keyboard_handler);
			_handle_keyboard();
		}
		if (_config.node().attribute_value("system", false))
			_event_session.rescue.construct(_env);
		if (_config.node().attribute_value("repeat", false))
			_event_session.repeat.construct(_env, _distributor);
		_env.parent().announce(_env.ep().manage(_input_root));
		_env.parent().announce(_env.ep().manage(_event_root));
		log("HermOS keyboard and pointer event bridge READY");
	}
};

} /* namespace Hermos::Event_to_input */

void Component::construct(Genode::Env &env)
{
	static Hermos::Event_to_input::Main main(env);
}
