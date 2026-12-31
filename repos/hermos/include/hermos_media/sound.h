/*
 * \brief  Takes the sound from the stream at the pace of the loudspeaker; this is also the clock of the film
 * \author HermOS
 * \date   2026-12-26
 *
 * Runs in a thread of its own, so a busy window does not make the sound stutter. Plain code, tested on
 * the host.
 */
#ifndef _HERMOS_MEDIA__SOUND_H_
#define _HERMOS_MEDIA__SOUND_H_

#include <hermos_media/protocol.h>

namespace Hermos_media { struct Sound; }

struct Hermos_media::Sound
{
	Control      *volatile control = nullptr;
	Stream const *volatile stream  = nullptr;
	volatile bool  playing = false;
	volatile float volume  = 0.8f;
	volatile u32   serial  = 0;            /* of the run the numbers below belong to */
	volatile u64   passed  = 0;            /* frames since its start, silent ones included */
	volatile float peak    = 0;            /* the loudest sample sent to the loudspeaker */
	volatile u32   gaps    = 0;            /* how often the store ran empty since the start */
	float _gain = 0;

	/*
	 * The sound starts when there is a store of it, not with the first piece: the first time a file is
	 * played it comes from the disk, and the disk can be late (N97, V11.21: cuts at the first play of a
	 * file, none at the second). When the store has run empty it is filled again first: one short pause
	 * instead of a series of cuts.
	 */
	enum { STORE = RATE*7/10, PATIENCE = 300 };      /* 0.7 s; after 3 s it goes on with what there is */
	bool     _filling = true;
	unsigned _waited  = 0;

	bool _store_ready(Stream const &s, u32 avail)
	{
		if (!_filling) return true;
		if (avail < STORE && !s.audio_done && s.status != ENDED && (!avail || ++_waited < PATIENCE)) return false;
		_filling = false; _waited = 0; _gain = 0;
		return true;
	}

	/*
	 * From here to the ear: what the loudspeaker thread hands over ahead (100 ms), the mixer (10 ms) and
	 * the blocks waiting at the sound chip (60 to 70 ms). The picture waits for the sound that is heard.
	 */
	enum { DELAY_MS = 175 };

	bool _ready(Control const &c, Stream const &s) const
	{
		if (s.magic != STREAM_MAGIC || s.serial != c.serial || s.status == STARTING || s.status > ENDED) return false;
		return s.has_video != 1 || s.made_pictures || s.status == ENDED;     /* sound waits for the first picture */
	}

	/* where the film is, in ms */
	s64 position() const
	{
		Control const *c = control; Stream const *s = stream;
		if (!c) return 0;
		if (!s || serial != c->serial || s->serial != c->serial) return c->start_ms;
		s64 const b = s->audio_start_ms, base = b >= 0 && b < (1ll << 40) ? b : 0;
		s64 const heard = base + s64(passed*1000/RATE) - DELAY_MS;
		return heard > c->start_ms ? heard : c->start_ms;
	}

	/* the next 'n' frames */
	void fill(float *l, float *r, unsigned n)
	{
		for (unsigned i = 0; i < n; i++) l[i] = r[i] = 0;
		Control *c = control; Stream const *s = stream;
		if (!c || !s) return;
		observe();
		if (serial != c->serial) { passed = 0; serial = c->serial; _filling = true; _waited = 0; gaps = 0; }
		if (!_ready(*c, *s)) return;

		float const want = playing ? volume : 0;
		if (!playing && _gain < 0.001f) return;

		u32 const at = c->used_audio; u32 avail = s->made_audio - at;
		if (avail > AUDIO_FRAMES) avail = 0;                              /* nonsense from the Cell */
		if (playing && !_store_ready(*s, avail)) return;
		u32 const take = avail < n ? avail : n;
		for (u32 i = 0; i < take; i++) {
			_gain += (want - _gain)*0.004f;                               /* no clicks at pause and play */
			float a = s->audio[((at + i) % AUDIO_FRAMES)*2], b = s->audio[((at + i) % AUDIO_FRAMES)*2 + 1];
			if (!(a > -4 && a < 4)) a = 0;
			if (!(b > -4 && b < 4)) b = 0;
			a *= _gain; b *= _gain;
			if (a > peak) peak = a;
			l[i] = a > 1 ? 1 : a < -1 ? -1 : a; r[i] = b > 1 ? 1 : b < -1 ? -1 : b;
		}
		publish(); c->used_audio = at + take;
		u32 step = take;
		if (take < n && s->audio_done && playing) step = n;               /* a film without sound, or with less of it */
		passed = passed + step;
		if (!playing && take < n) _gain = 0;
		if (playing && take < n && !s->audio_done && s->status != ENDED) { _filling = true; gaps = gaps + 1; }
		c->clock_ms = position(); publish();
	}
};

#endif /* _HERMOS_MEDIA__SOUND_H_ */
