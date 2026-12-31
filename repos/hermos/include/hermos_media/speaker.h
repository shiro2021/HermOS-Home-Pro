/*
 * \brief  Sends the sound of a program to the mixer, ahead of time
 * \author HermOS
 * \date   2026-12-30
 *
 * Genode's 'schedule_and_enqueue' guesses the time windows from the moments of the calls. A program
 * that is late for a moment and then catches up gets windows of a wrong length: the sound came
 * distorted and with gaps from the N97 laptop (V11.15, V11.17), and the first second always ran too
 * fast. Here every window is exactly as long as its sound, and the next LEAD_US are always handed
 * over already, so the program may be late by nearly that much.
 *
 * SOURCE: fill(float *l, float *r, unsigned n), playing
 */
#ifndef _HERMOS_MEDIA__SPEAKER_H_
#define _HERMOS_MEDIA__SPEAKER_H_

#include <base/entrypoint.h>
#include <play_session/connection.h>
#include <timer_session/connection.h>
#include <util/reconstructible.h>

namespace Hermos_media { template <typename SOURCE> struct Speaker; }

template <typename SOURCE>
struct Hermos_media::Speaker
{
	enum { PERIOD_US = 10*1000, FRAMES = 480 /* 48 kHz */, LEAD_US = 100*1000 };

	Genode::Entrypoint  _ep;
	Timer::Connection   _timer;
	SOURCE             &_source;
	Genode::Constructible<Play::Connection> _left { }, _right { };

	volatile unsigned late = 0; /* how often the whole reserve was used up: a gap */
	bool     _running = false;
	unsigned _offset  = 0;      /* mixer's clock minus ours; both count microseconds and wrap around */
	unsigned _next    = 0;      /* start of the next window, mixer's clock */
	Genode::uint64_t _start, _done = 0;
	Genode::uint64_t _stopped_at = 0;      /* the mixer's clock wraps every 4 s: old windows would sound again */
	float    _l[FRAMES] { }, _r[FRAMES] { };

	Genode::Signal_handler<Speaker> _handler { _ep, *this, &Speaker::_handle };

	Speaker(Genode::Env &env, SOURCE &source, bool device)
	:
		_ep(env, 16*1024*sizeof(long)/2, "sound", Genode::Affinity::Location()), _timer(env, "sound"),
		_source(source), _start(_timer.elapsed_us())
	{
		if (device) { _left.construct(env, "left"); _right.construct(env, "right"); }
		_timer.sigh(_handler);
		_timer.trigger_periodic(PERIOD_US);
	}

	bool _fill()        /* false: silence, and nothing is playing */
	{
		_source.fill(_l, _r, FRAMES);
		if (_source.playing) return true;
		for (unsigned i = 0; i < FRAMES; i++) if (_l[i] != 0 || _r[i] != 0) return true;
		return false;
	}

	void _send()
	{
		Play::Time_window const w { _next, _next + PERIOD_US };
		_left ->enqueue(w, [&] (auto &submit) { for (float v : _l) submit(v); });
		_right->enqueue(w, [&] (auto &submit) { for (float v : _r) submit(v); });
		_next += PERIOD_US;
	}

	void _handle()
	{
		Genode::uint64_t const now = _timer.elapsed_us();

		if (!_running) {
			if (_stopped_at && now > _stopped_at + 300*1000) {
				for (unsigned i = 0; i < Play::Session::Shared_buffer::NUM_SLOTS; i++) {
					_left->enqueue({ }, [&] (auto &) { }); _right->enqueue({ }, [&] (auto &) { }); }
				_left->stop(); _right->stop();
				_stopped_at = 0;
			}
			/* the source counts the time also while it is silent */
			Genode::uint64_t const due = (now - _start)/PERIOD_US;
			if (due > _done + 8) _done = due - 1;
			for (; _done < due; _done++) {
				if (!_fill() || !_left.constructed()) continue;

				/* one sample only: it is never played, the answer tells the mixer's clock */
				Play::Time_window const w = _left->schedule_and_enqueue({ }, { PERIOD_US }, [&] (auto &submit) { submit(0); });
				_offset  = w.start - unsigned(now);
				_next    = w.start + LEAD_US;
				_running = true; _stopped_at = 0;
				_send();
				break;
			}
			return;
		}

		unsigned const t = unsigned(now) + _offset;
		if (int(t - _next) > int(PERIOD_US)) { _next = t; late = late + 1; }       /* later than the whole reserve: a gap as short as possible, then on */

		while (int(t + LEAD_US - _next) > 0) {
			if (!_fill()) {
				_left->stop(); _right->stop();
				_running = false; _stopped_at = now; _done = (now - _start)/PERIOD_US;
				return;
			}
			_send();
		}
	}
};

#endif /* _HERMOS_MEDIA__SPEAKER_H_ */
