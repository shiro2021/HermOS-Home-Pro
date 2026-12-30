/*
 * \brief  HermOS log tap: a LOG server that passes every line on to its own LOG and keeps
 *         the last lines of each client in a report ('driver_log'), so the desktop can show
 *         a driver's messages (System > Network shows the Wi-Fi driver's) on a machine
 *         without a serial console.
 *
 * Lines that look important (errors, firmware, probe, PCI, stops) are kept in their own ring,
 * so periodic chatter (wpa_supplicant scans) does not push them out. The driver of the built-in Wi-Fi
 * chip has a place of its own, its first and its last lines: on the N97 the messages of a USB Wi-Fi
 * stick had pushed out why the built-in chip did not come up (V11.15).
 */

#include <base/component.h>
#include <base/heap.h>
#include <base/log.h>
#include <base/session_label.h>
#include <root/component.h>
#include <log_session/log_session.h>
#include <os/reporter.h>
#include <timer_session/connection.h>
#include <util/string.h>

namespace Log_tap {
	using namespace Genode;
	struct Main;
	struct Session_component;
	struct Root;
}


struct Log_tap::Main
{
	enum { LINE = 150, KEEP = 40, RECENT = 16, FIRST = 24, LAST = 16 };

	struct Line { char text[LINE]; };

	Env &_env;

	Line     _keep[KEEP]     { };   /* important lines, ring */
	unsigned _keep_next      { 0 };
	unsigned _keep_count     { 0 };
	Line     _recent[RECENT] { };   /* every line, ring */
	unsigned _recent_next    { 0 };
	unsigned _recent_count   { 0 };
	Line     _first[FIRST]   { };   /* the first lines of "wifi" that look important */
	unsigned _first_count    { 0 };
	Line     _last[LAST]     { };   /* and its last ones, ring */
	unsigned _last_next      { 0 };
	unsigned _last_count     { 0 };
	enum : unsigned { AUDIO = 60, AUDIO_HEAD = 45 };
	Line     _audio[AUDIO]   { };   /* the sound driver: the start, then the newest in the last quarter */
	unsigned _audio_count    { 0 }, _audio_next { 0 };
	bool     _dirty          { false };

	Reporter _report { _env, "driver_log", "driver_log", 60 * 1024 };

	Timer::Connection    _timer { _env };
	Signal_handler<Main> _timer_sigh { _env.ep(), *this, &Main::_handle_timer };

	static bool _contains(char const *s, char const *w)
	{
		size_t const n = strlen(w);
		for (; *s; ++s) if (!strcmp(s, w, n)) return true;
		return false;
	}

	static bool _important(char const *s)
	{
		static char const *words[] = {
			"rtw", "rtl", "iwl", "ath", "firmware", "Firmware", "rror", "arning", "fail", "Fail",
			"unknown", "probe", "pci", "PCI", "trace", "stop", "nitcall", "irq", "IRQ", "dma", "DMA",
			"wlan", "mac80211", "phy", "not supported", "denied", "missing",
			/* input (real hardware without serial console) */
			"ps2", "PS/2", "keyboard", "Keyboard", "mouse", "Mouse", "touchpad", "i8042",
			"usb", "USB", "hid", "HID", "xhci", "XHCI", "input", "acpi", "ACPI", "device" };
		for (char const *w : words) if (_contains(s, w)) return true;
		return false;
	}

	void add(char const *label, char const *text)
	{
		Line l { };
		String<LINE> const t(label, ": ", Cstring(text));
		copy_cstring(l.text, t.string(), sizeof l.text);

		_recent[_recent_next] = l;
		_recent_next = (_recent_next + 1) % RECENT;
		if (_recent_count < RECENT) ++_recent_count;

		/* everything from the input path counts, whatever the wording */
		bool const input_label = _contains(label, "ps2") || _contains(label, "usb")
		                      || _contains(label, "acpi") || _contains(label, "event_filter")
		                      || _contains(label, "platform");
		if (!strcmp(label, "audio")) {
			if (_audio_count < AUDIO) _audio[_audio_count++] = l;
			else { _audio[AUDIO_HEAD + _audio_next] = l; _audio_next = (_audio_next + 1) % 15u; }
		}
		else if (!strcmp(label, "wifi") && _important(text)) {
			if (_first_count < FIRST) _first[_first_count++] = l;
			else {
				_last[_last_next] = l;
				_last_next = (_last_next + 1) % LAST;
				if (_last_count < LAST) ++_last_count;
			}
		}
		else if (input_label || _important(text)) {
			_keep[_keep_next] = l;
			_keep_next = (_keep_next + 1) % KEEP;
			if (_keep_count < KEEP) ++_keep_count;
		}
		_dirty = true;
	}

	void _handle_timer()
	{
		if (!_dirty) return;
		_dirty = false;
		(void)_report.generate([&] (Generator &g) {
			for (unsigned i = 0; i < _keep_count; ++i) {
				Line const &l = _keep[(_keep_next + KEEP - _keep_count + i) % KEEP];
				g.node("important", [&] { g.attribute("text", (char const *)l.text); });
			}
			for (unsigned i = 0; i < _first_count; ++i)
				g.node("wifi", [&] { g.attribute("text", (char const *)_first[i].text); });
			for (unsigned i = 0; i < _last_count; ++i) {
				Line const &l = _last[(_last_next + LAST - _last_count + i) % LAST];
				g.node("wifi", [&] { g.attribute("text", (char const *)l.text); });
			}
			for (unsigned i = 0; i < _audio_count; ++i)
				g.node("audio", [&] { g.attribute("text", (char const *)_audio[i].text); });
			for (unsigned i = 0; i < _recent_count; ++i) {
				Line const &l = _recent[(_recent_next + RECENT - _recent_count + i) % RECENT];
				g.node("recent", [&] { g.attribute("text", (char const *)l.text); });
			}
		});
	}

	Main(Env &env);
};


struct Log_tap::Session_component : Rpc_object<Log_session>
{
	Main         &_main;
	Genode::String<32> _label;

	Session_component(Main &main, Session_label const &label)
	:
		_main(main), _label(Genode::String<32>(label.last_element()))
	{ }

	void write(String const &s) override
	{
		if (!s.valid_string()) return;
		char const *str = s.string();

		/* one call may carry several lines */
		char line[Main::LINE] { };
		size_t o = 0;
		auto flush = [&] {
			line[o] = 0;
			if (o) {
				Genode::log("[", _label, "] ", Cstring(line));
				_main.add(_label.string(), line);
			}
			o = 0;
		};
		for (size_t i = 0; str[i]; ++i) {
			char const c = str[i];
			if (c == '\n') { flush(); continue; }
			if (o + 1 < sizeof line) line[o++] = (c < 0x20 && c != '\t') ? '?' : c;
		}
		flush();
	}
};


struct Log_tap::Root : Root_component<Session_component>
{
	Main &_main;

	Root(Env &env, Allocator &alloc, Main &main)
	: Root_component<Session_component>(env.ep(), alloc), _main(main) { }

	Create_result _create_session(char const *args) override
	{
		return *new (md_alloc()) Session_component(_main, session_label_from_args(args));
	}
};


Log_tap::Main::Main(Env &env) : _env(env)
{
	static Sliced_heap heap { env.ram(), env.rm() };
	static Root root { env, heap, *this };

	_report.enabled(true);
	_timer.sigh(_timer_sigh);
	_timer.trigger_periodic(1000 * 1000);
	env.parent().announce(env.ep().manage(root));
}


void Component::construct(Genode::Env &env) { static Log_tap::Main main(env); }
