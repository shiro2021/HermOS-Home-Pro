/*
 * \brief  Plays a tone through the mixer, records it again and counts the faults (run/speaker.run)
 *
 * mode "old": schedule_and_enqueue with catching up, as Lira did until V11.18; "new": Hermos_media::Speaker.
 * "guess" and "steady" (V11.21): a sound chip that asks for two blocks at once and then for none, as on the N97
 * laptop; the mixer guesses the time of each block, or the driver counts it (dde_bsd steady.h).
 * The program is late now and then (config "late_ms"), as on a busy computer.
 */
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <hermos_media/speaker.h>
#include <record_session/connection.h>
#include <steady.h>

using namespace Genode;

struct Tone_source
{
	Timer::Connection timer;
	unsigned late_ms, calls = 0;
	volatile bool playing = true;
	double s0 = 0, s1 = 0.5*0.6087614290;                     /* 5 kHz at 48 kHz: 0.5 sin(2 pi 5/48) */
	Tone_source(Env &env, unsigned late_ms) : timer(env, "tone"), late_ms(late_ms) { }
	void fill(float *l, float *r, unsigned n)
	{
		if (++calls % 37 == 0 && late_ms) timer.msleep(late_ms);
		for (unsigned i = 0; i < n; i++) {
			l[i] = r[i] = float(s0);
			double const s2 = 2*0.7933533403*s1 - s0; s0 = s1; s1 = s2; }
	}
};

struct Old
{
	Entrypoint _ep; Timer::Connection _timer; Tone_source &_tone;
	Play::Connection _left, _right; Play::Time_window _window { };
	uint64_t _start, _done = 0; float _l[480] { }, _r[480] { };
	Signal_handler<Old> _handler { _ep, *this, &Old::_handle };
	Old(Env &env, Tone_source &tone)
	: _ep(env, 65536, "old", Affinity::Location()), _timer(env, "sound"), _tone(tone), _left(env, "left"), _right(env, "right"), _start(_timer.elapsed_us())
	{ _timer.sigh(_handler); _timer.trigger_periodic(10*1000); }
	void _handle()
	{
		uint64_t const due = (_timer.elapsed_us() - _start)/10000;
		if (due > _done + 8) _done = due - 1;
		for (; _done < due; _done++) {
			_tone.fill(_l, _r, 480);
			_window = _left.schedule_and_enqueue(_window, { 10000 }, [&] (auto &submit) { for (float v : _l) submit(v); });
			_right.enqueue(_window, [&] (auto &submit) { for (float v : _r) submit(v); });
		}
	}
};

struct Main
{
	Env &_env;
	Attached_rom_dataspace _config { _env, "config" };
	String<8> const _mode { _config.node().attribute_value("mode", String<8>()) };
	bool const _new { _mode != "old" }, _steady { _mode == "steady" }, _chip { _mode == "guess" || _steady };
	Tone_source _tone { _env, _config.node().attribute_value("late_ms", 0u) };
	Constructible<Old> _old { };
	Constructible<Hermos_media::Speaker<Tone_source>> _speaker { };
	Record::Connection _record { _env, "left" };
	Timer::Connection _timer { _env, "recorder" };
	float _a = 0, _b = 0;
	float _pos = 0, _len_min = 1e9, _len_max = 0; double _err = 0, _pow = 0;      /* length of each wave, rest without the tone */
	unsigned _rounds = 0, _seconds = 0, _silent = 0, _jumps = 0, _all = 0, _cross = 0;
	Signal_handler<Main> _handler { _env.ep(), *this, &Main::_handle };

	Tone::Steady _blocks { 10000 };
	unsigned _offset = 0, _ticks = 0;
	bool _known = false;
	double _chip_err = 0, _chip_pow = 0;

	/* two blocks of 10 ms at every second tick */
	void _handle_chip()
	{
		if (++_ticks % 2) return;
		auto take = [&] (Record::Connection::Samples_ptr const &s) {
			for (unsigned i = 0; i < 480; i++) {
				float const c = s.start[i]; double const e = double(c) - 2*0.7933533403*_b + _a;     /* 0 for 5 kHz at 48 kHz */
				if (_all++ > 48000) { _chip_err += e*e; _chip_pow += double(c)*c; }
				if (c == 0 && _b == 0) _silent++;
				_a = _b; _b = c; } };
		if (_steady && !_known) {
			_known = true;
			_record.record({ 480 }, [&] (Record::Time_window tw, auto const &) { _offset = tw.end - unsigned(_timer.elapsed_us()); }, [&] { }); }
		for (unsigned k = 0; k < 2; k++) {
			if (_steady) { auto const b = _blocks.next(unsigned(_timer.elapsed_us()) + _offset); _record.record_at({ b.start, b.end }, { 480 }, take); }
			else _record.record({ 480 }, [&] (Record::Time_window, Record::Connection::Samples_ptr const &s) { take(s); }, [&] { });
		}
		if (_ticks % 100 == 0) {
			_seconds++;
			log(_mode, " second ", _seconds, ": rest ", _chip_pow > 0 ? float(_chip_err/_chip_pow*1e6) : 0.0f, " ppm, ", _silent, " silent");
			_chip_err = _chip_pow = 0; _silent = 0;
			if (_seconds == 9) { _tone.playing = false; log("--- ", _mode, " done ---"); _timer.sigh(Signal_context_capability()); }
		}
	}

	void _handle()
	{
		if (_chip) { _handle_chip(); return; }
		_record.record({ 512 }, [&] (Record::Time_window, Record::Connection::Samples_ptr const &s) {
			for (unsigned i = 0; i < 512; i++) {
				float const c = s.start[i], bend = c - 2*0.75680883f*_b + _a;      /* 0 for the clean tone at 44.1 kHz */
				if (bend > 0.05f || bend < -0.05f) _jumps++;
				float const e = c - 2*0.75680883f*_b + _a;              /* cos(2 pi 5000/44100): 0 for the pure tone */
				_err += double(e)*e; _pow += double(c)*c;
				_pos += 1;
				if (_b <= 0 && c > 0) { float const f = -_b/(c - _b), len = _pos - 1 + f; _pos = 1 - f;
					if (_silent == 0 && _all > 100) { if (len < _len_min) _len_min = len; if (len > _len_max) _len_max = len; } }
				if (c == 0 && _b == 0) _silent++;
				if ((c > 0) != (_b > 0)) _cross++;
				_a = _b; _b = c; _all++;
			} }, [&] { _silent += 512; _all += 512; });
		if (++_rounds % 86 == 0) {
			_seconds++;
			log(_new ? "new" : "old", " second ", _seconds, ": ", _cross/2, " Hz, ", _jumps, " jumps, ", _silent, " silent of ", _all, ", wave ", _len_min, " to ", _len_max, " (8.82), rest ", _pow > 0 ? float(_err/_pow*1e6) : 0.0f, " ppm");
			_len_min = 1e9; _len_max = 0; _err = _pow = 0;
			_jumps = _silent = _all = _cross = 0;
			if (_seconds == 9) _tone.playing = false;
			if (_seconds == 12) { log("--- ", _new ? "new" : "old", " done ---"); _timer.sigh(Signal_context_capability()); }
		}
	}

	Main(Env &env) : _env(env)
	{
		if (_new) _speaker.construct(env, _tone, true); else _old.construct(env, _tone);
		_timer.sigh(_handler); _timer.trigger_periodic(_chip ? 10000 : 11610);
	}
};

void Component::construct(Env &env) { static Main main(env); }
