/*
 * \brief  Types and clicks for the test of the small apps (run/hermos_app.run)
 *
 * Config: '+ type | text: ...', '+ click | x: | y: | mouse: yes | right: yes', '+ key | code: 28 | ctrl: no', '+ hold | ms:' (keys), '+ wait | ms:', in order.
 * '+ drag | x: | y: | to_x: | to_y:' moves with the button held.
 * In a text, '~' presses Enter.
 */
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <event_session/connection.h>
#include <input/keycodes.h>
#include <timer_session/connection.h>

namespace Robot { using namespace Genode; struct Main; }

struct Robot::Main
{
	Env &_env;
	Attached_rom_dataspace _config { _env, "config" };
	Event::Connection      _event  { _env };
	Timer::Connection      _timer  { _env };

	unsigned _hold_ms = 0;      /* how long a key is held, like a person does */

	void _press(Input::Keycode key, unsigned cp)
	{
		_event.with_batch([&] (Event::Session_client::Batch &b) {
			b.submit(Input::Press_char { key, Codepoint { cp } });
			if (!_hold_ms) b.submit(Input::Release { key }); });
		if (_hold_ms) {
			_timer.msleep(_hold_ms);
			_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Release { key }); });
		}
		_timer.msleep(25);
	}

	void _move(int dx, int dy)
	{
		while (dx || dy) {
			int const sx = max(-20, min(20, dx)), sy = max(-20, min(20, dy));
			_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Relative_motion { sx, sy }); });
			dx -= sx; dy -= sy; _timer.msleep(4);
		}
	}

	Main(Env &env) : _env(env)
	{
		_config.node().for_each_sub_node([&] (Node const &n) {
			if (n.has_type("hold")) _hold_ms = n.attribute_value("ms", 100u);
			if (n.has_type("wait")) _timer.msleep(n.attribute_value("ms", 1000u));
			if (n.has_type("say"))  log("robot: ", n.attribute_value("text", String<64>()));
			if (n.has_type("click")) {
				Input::Keycode const button = n.attribute_value("right", false) ? Input::BTN_RIGHT : Input::BTN_LEFT;
				int const x = n.attribute_value("x", 0), y = n.attribute_value("y", 0);
				if (n.attribute_value("mouse", false)) {
					/* a mouse only knows steps: into the corner first, then to the place */
					_move(-4000, -4000); _move(x, y);
				} else
					_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Absolute_motion { x, y }); });
				_timer.msleep(60);
				_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Press { button }); });
				_timer.msleep(60);
				_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Release { button }); });
				_timer.msleep(100);
			}
			if (n.has_type("drag")) {
				int x = n.attribute_value("x", 0), y = n.attribute_value("y", 0);
				int const tx = n.attribute_value("to_x", 0), ty = n.attribute_value("to_y", 0);
				_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Absolute_motion { x, y }); b.submit(Input::Press { Input::BTN_LEFT }); });
				for (int i = 1; i <= 20; i++) {
					_timer.msleep(20);
					_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Absolute_motion { x + (tx - x)*i/20, y + (ty - y)*i/20 }); });
				}
				_event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Release { Input::BTN_LEFT }); });
				_timer.msleep(100);
			}
			if (n.has_type("key")) {
				bool const ctrl = n.attribute_value("ctrl", false);
				Input::Keycode const k = Input::Keycode(n.attribute_value("code", 0u));
				if (ctrl) _event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Press { Input::KEY_LEFTCTRL }); });
				_press(k, n.attribute_value("cp", unsigned(Codepoint::INVALID)));
				if (ctrl) _event.with_batch([&] (Event::Session_client::Batch &b) { b.submit(Input::Release { Input::KEY_LEFTCTRL }); });
			}
			if (n.has_type("type")) {
				String<512> const t = n.attribute_value("text", String<512>());
				for (Utf8_ptr p(t.string()); p.complete(); p = p.next())
					if (p.codepoint().value == '~') _press(Input::KEY_ENTER, 10);
					else _press(Input::KEY_X, p.codepoint().value);
			}
		});
		log("robot: finished");
	}
};

void Component::construct(Genode::Env &env) { static Robot::Main main(env); }
