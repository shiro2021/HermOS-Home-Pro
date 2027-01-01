/*
 * \brief  Decodes a media file with FFmpeg into the shared stream; plain C++, tested on the host
 * \author HermOS
 * \date   2026-12-26
 */
#ifndef _HERMOS_MEDIA__ENGINE_H_
#define _HERMOS_MEDIA__ENGINE_H_

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#include <string.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <hermos_media/protocol.h>

namespace Hermos_media { struct Engine; }

struct Hermos_media::Engine
{
	Control const &_c;
	Stream        &_o;
	int const      _threads;

	AVFormatContext *_f  = nullptr;
	AVIOContext     *_io = nullptr;      /* only for a file that is still being loaded */
	int              _fd = -1;
	s64              _at = 0;
	AVCodecContext  *_vc = nullptr, *_ac = nullptr;
	int              _vi = -1, _ai = -1;
	SwsContext      *_sws = nullptr;
	SwrContext      *_swr = nullptr;
	AVPacket        *_pkt = nullptr;
	AVFrame         *_vf = nullptr, *_af = nullptr;
	bool             _have_v = false, _have_a = false;     /* a decoded frame waits for space */
	bool             _eof = false, _v_done = false, _a_done = false, _cover = false, _audio_begun = false;
	int              _v_flush = 0, _errors = 0;
	u32              _serial = 0;
	s64              _start = 0, _last_v = 0;
	char             _path[sizeof(Control::path)] { };

	/* packets of the stream that has no space yet */
	struct Queue
	{
		enum { MAX = 1024 };
		AVPacket *p[MAX] { }; unsigned head = 0, n = 0; size_t bytes = 0;
		bool push(AVPacket *x) { if (n == MAX) return false; AVPacket *c = av_packet_alloc(); if (!c) return false; av_packet_move_ref(c, x); p[(head + n++) % MAX] = c; bytes += size_t(c->size); return true; }
		AVPacket *front() { return n ? p[head] : nullptr; }
		void pop() { if (!n) return; bytes -= size_t(p[head]->size); av_packet_free(&p[head]); head = (head + 1) % MAX; n--; }
		void clear() { while (n) pop(); }
	} _vq, _aq;
	enum { QUEUE_BYTES = 24*1024*1024, AHEAD_BYTES = 8*1024*1024 };

	Engine(Control const &c, Stream &o, int threads) : _c(c), _o(o), _threads(threads)
	{
		av_log_set_level(AV_LOG_QUIET);
		_pkt = av_packet_alloc(); _vf = av_frame_alloc(); _af = av_frame_alloc();
		_o.magic = STREAM_MAGIC;
	}
	~Engine() { _close(); av_packet_free(&_pkt); av_frame_free(&_vf); av_frame_free(&_af); }

	void _close()
	{
		_vq.clear(); _aq.clear(); avcodec_free_context(&_vc); avcodec_free_context(&_ac);
		sws_freeContext(_sws); _sws = nullptr; swr_free(&_swr); avformat_close_input(&_f); if (_io) { av_freep(&_io->buffer); avio_context_free(&_io); } if (_fd >= 0) { ::close(_fd); _fd = -1; }
		av_frame_unref(_vf); av_frame_unref(_af); _have_v = _have_a = false; _vi = _ai = -1; _path[0] = 0;
	}

	static void _text(char *to, size_t cap, AVDictionary *a, AVDictionary *b, char const *key)
	{
		AVDictionaryEntry *e = av_dict_get(a, key, nullptr, 0); if (!e) e = av_dict_get(b, key, nullptr, 0);
		size_t n = 0; if (e) while (e->value[n] && n + 1 < cap) { to[n] = e->value[n]; n++; } to[n] = 0;
	}

	AVCodecContext *_decoder(int index, int threads)
	{
		AVCodecParameters *par = _f->streams[index]->codecpar;
		AVCodec const *codec = avcodec_find_decoder(par->codec_id); if (!codec) return nullptr;
		AVCodecContext *c = avcodec_alloc_context3(codec); if (!c) return nullptr;
		if (avcodec_parameters_to_context(c, par) >= 0) {
			c->pkt_timebase = _f->streams[index]->time_base; c->thread_count = threads; c->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
			c->max_pixels = 8192ll*4352;
			if (avcodec_open2(c, codec, nullptr) >= 0) return c;
		}
		avcodec_free_context(&c); return nullptr;
	}

	/* ---- a film from the internet grows while it is seen: at the end of what is there, wait ---- */
	static int _grow_read(void *p, uint8_t *to, int n)
	{
		Engine &e = *static_cast<Engine *>(p);
		for (;;) {
			bool const more = e._c.growing; observe();
			ssize_t const r = lseek(e._fd, off_t(e._at), SEEK_SET) < 0 ? -1 : ::read(e._fd, to, size_t(n));
			if (r > 0) { e._at += r; return int(r); }
			if (r < 0) return AVERROR(EIO);
			if (!more) return AVERROR_EOF;
			if (e._c.serial != e._begun) return AVERROR_EXIT;      /* Lira wants something else meanwhile */
			struct timespec const ts { 0, 60*1000*1000 }; nanosleep(&ts, nullptr);
		}
	}
	static int64_t _grow_seek(void *p, int64_t to, int whence)
	{
		Engine &e = *static_cast<Engine *>(p); s64 const there = lseek(e._fd, 0, SEEK_END), all = e._c.growing && e._c.size > there ? s64(e._c.size) : there;
		whence &= ~AVSEEK_FORCE; if (whence == AVSEEK_SIZE) return all;
		s64 const at = whence == SEEK_CUR ? e._at + to : whence == SEEK_END ? all + to : to; if (at < 0) return AVERROR(EINVAL);
		return e._at = at;
	}
	u32 _begun = 0;
	bool _grows(char const *path)
	{
		if (!strstr(path, "/.lo-film")) return false;
		_fd = ::open(path, O_RDONLY); _at = 0; if (_fd < 0) return false;
		enum { N = 64*1024 }; uint8_t *b = (uint8_t *)av_malloc(N); _io = b ? avio_alloc_context(b, N, 0, this, _grow_read, nullptr, _grow_seek) : nullptr;
		if (!_io) { av_free(b); ::close(_fd); _fd = -1; return false; }
		_f = avformat_alloc_context(); if (!_f) return false;
		_f->pb = _io; return true;
	}

	u32 _open(char const *path)
	{
		_close(); bool const grows = _grows(path);
		AVDictionary *opt = nullptr; av_dict_set(&opt, "protocol_whitelist", "file", 0); av_dict_set(&opt, "enable_drefs", "0", 0);
		int const err = avformat_open_input(&_f, grows ? nullptr : path, nullptr, &opt); av_dict_free(&opt);
		if (err < 0) { _f = nullptr; return err == AVERROR(ENOENT) ? NO_FILE : NOT_MEDIA; }
		_f->max_analyze_duration = 4*AV_TIME_BASE; _f->probesize = 6*1024*1024;
		if (avformat_find_stream_info(_f, nullptr) < 0) return NOT_MEDIA;
		_vi = av_find_best_stream(_f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0); _ai = av_find_best_stream(_f, AVMEDIA_TYPE_AUDIO, -1, _vi, nullptr, 0);
		if (_vi < 0 && _ai < 0) return NOT_MEDIA;
		if (_vi >= 0 && !(_vc = _decoder(_vi, _threads))) _vi = -1;
		if (_ai >= 0 && !(_ac = _decoder(_ai, 1))) _ai = -1;
		if (_vi < 0 && _ai < 0) return NO_DECODER;
		_cover = _vi >= 0 && (_f->streams[_vi]->disposition & AV_DISPOSITION_ATTACHED_PIC);
		for (unsigned i = 0; i < _f->nb_streams; i++) if (int(i) != _vi && int(i) != _ai) _f->streams[i]->discard = AVDISCARD_ALL;
		size_t n = 0; while (path[n] && n + 1 < sizeof _path) { _path[n] = path[n]; n++; } _path[n] = 0;
		return PLAYING;
	}

	/* a new serial: another file, or another place in the same one */
	void _begin()
	{
		char path[sizeof(Control::path)]; for (size_t i = 0; i < sizeof path; i++) path[i] = _c.path[i]; path[sizeof path - 1] = 0;
		u32 const serial = _c.serial; _begun = serial; _start = _c.start_ms > 0 ? _c.start_ms : 0;
		u32 st = PLAYING; bool const same = _f && !strcmp(path, _path);
		if (!same) st = _open(path);
		_o.status = st;
		if (st == PLAYING) {
			AVStream *vs = _vi >= 0 ? _f->streams[_vi] : nullptr, *as = _ai >= 0 ? _f->streams[_ai] : nullptr; AVDictionary *sm = as ? as->metadata : vs->metadata;
			_text(_o.title, sizeof _o.title, _f->metadata, sm, "title"); _text(_o.artist, sizeof _o.artist, _f->metadata, sm, "artist");
			_o.codec[0] = 0; if (_vc && !_cover) av_strlcat_(_o.codec, avcodec_get_name(_vc->codec_id)); if (_ac) { if (_o.codec[0]) av_strlcat_(_o.codec, ", "); av_strlcat_(_o.codec, avcodec_get_name(_ac->codec_id)); }
			_o.duration_ms = _f->duration > 0 ? _f->duration/1000 : 0; _o.has_audio = _ai >= 0; _o.has_video = _vi < 0 ? 0 : _cover ? 2 : 1;
			_o.video_w = _vc ? u32(_vc->width) : 0; _o.video_h = _vc ? u32(_vc->height) : 0;
			if (_io) { _io->error = 0; _io->eof_reached = 0; }      /* a wait was broken off */
			if (same || _start) {
				s64 const base = _f->start_time != AV_NOPTS_VALUE ? _f->start_time : 0;
				avformat_seek_file(_f, -1, INT64_MIN, base + _start*1000, base + _start*1000, 0);
				if (_vc) avcodec_flush_buffers(_vc);
				if (_ac) avcodec_flush_buffers(_ac);
				_vq.clear(); _aq.clear(); av_frame_unref(_vf); av_frame_unref(_af);
			}
			swr_free(&_swr);
		}
		_have_v = _have_a = _eof = _audio_begun = false; _v_done = _vi < 0; _a_done = _ai < 0; _v_flush = 0; _errors = 0; _last_v = _start; _vsent = _asent = false;
		_o.made_pictures = 0; _o.made_audio = 0; _o.dropped = 0; _o.audio_start_ms = _start; _o.audio_done = _ai < 0; publish();
		_serial = serial; _o.serial = serial; publish();
	}
	static void av_strlcat_(char *to, char const *s) { size_t n = strlen(to); while (*s && n + 1 < sizeof(Stream::codec)) to[n++] = *s++; to[n] = 0; }
	bool _vsent = false, _asent = false;     /* the end was sent to the decoder */

	s64 _ms(AVFrame const *f, int index) const
	{
		s64 const t = f->best_effort_timestamp; if (t == AV_NOPTS_VALUE) return -1;
		s64 const base = _f->start_time != AV_NOPTS_VALUE ? _f->start_time/1000 : 0;
		return av_rescale_q(t, _f->streams[index]->time_base, AVRational { 1, 1000 }) - base;
	}

	int _skipped = 0;

	/* returns whether the frame is gone */
	bool _put_picture()
	{
		s64 ms = _cover ? _start : _ms(_vf, _vi);
		if (ms < 0) { AVRational const r = _f->streams[_vi]->avg_frame_rate; ms = _last_v + (r.num > 0 ? 1000ll*r.den/r.num : 40); }
		if (!_cover && ms + 1 < _start) { _last_v = ms; return true; }        /* before the place jumped to */
		observe();
		if (!_cover) {
			/* too slow for this film: skip pictures that are over already, and tell the decoder to do less */
			s64 const late = _c.clock_ms - ms;
			_vc->skip_frame = late > 250 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT; _vc->skip_loop_filter = late > 120 ? AVDISCARD_ALL : AVDISCARD_DEFAULT;
			if (late > 60 && _o.made_pictures && ++_skipped < 8) { _last_v = ms; _o.dropped = _o.dropped + 1; return true; }
		}
		if (_o.made_pictures - _c.used_pictures >= SLOTS) return false;
		_skipped = 0;

		int const sw = _vf->width, sh = _vf->height; if (sw < 1 || sh < 1) return true;
		AVRational const sar = _vf->sample_aspect_ratio; double const px = sar.num > 0 && sar.den > 0 ? double(sar.num)/sar.den : 1;
		double const mw = _c.max_w >= 64 && _c.max_w <= MAX_W ? _c.max_w : MAX_W, mh = _c.max_h >= 64 && _c.max_h <= MAX_H ? _c.max_h : MAX_H;
		double w = sw*px, h = sh; if (!(w >= 1 && w < 1e6)) w = sw;
		double const k = mw/w < mh/h ? mw/w : mh/h;          /* as large as the window allows */
		int const dw = av_clip(int(w*k + 0.5), 2, MAX_W) & ~1, dh = av_clip(int(h*k + 0.5), 2, MAX_H) & ~1;
		bool const same = dw == sw && dh == sh;
		_sws = sws_getCachedContext(_sws, sw, sh, AVPixelFormat(_vf->format), dw, dh, AV_PIX_FMT_BGR0, same ? SWS_POINT : SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
		if (!_sws) return true;
		int const cs = _vf->colorspace == AVCOL_SPC_UNSPECIFIED ? (sh >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601) : int(_vf->colorspace);
		sws_setColorspaceDetails(_sws, sws_getCoefficients(cs), _vf->color_range == AVCOL_RANGE_JPEG, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);

		u32 const slot = _o.made_pictures % SLOTS; u8 *dst[4] = { _o.pixels(slot), nullptr, nullptr, nullptr }; int stride[4] = { dw*4, 0, 0, 0 };
		sws_scale(_sws, _vf->data, _vf->linesize, 0, sh, dst, stride);
		_o.picture[slot].w = u32(dw); _o.picture[slot].h = u32(dh); _o.picture[slot].pts_ms = ms; _last_v = ms; publish();
		_o.made_pictures = _o.made_pictures + 1; publish();
		return true;
	}

	bool _put_audio()
	{
		if (_af->sample_rate < 1000 || _af->ch_layout.nb_channels < 1) return true;
		if (!_swr) {
			AVChannelLayout out = AV_CHANNEL_LAYOUT_STEREO; _in_rate = _af->sample_rate; _in_ch = _af->ch_layout.nb_channels; _in_fmt = _af->format;
			if (swr_alloc_set_opts2(&_swr, &out, AV_SAMPLE_FMT_FLT, RATE, &_af->ch_layout, AVSampleFormat(_af->format), _af->sample_rate, 0, nullptr) < 0
			 /* surround into two loudspeakers: without this the sum is up to 2.4 times too loud and gets cut off (Big Buck Bunny on the N97) */
			 || av_opt_set_double(_swr, "rematrix_maxval", 1.0, 0) < 0 || swr_init(_swr) < 0) { swr_free(&_swr); return true; }
		}
		if (_af->sample_rate != _in_rate || _af->ch_layout.nb_channels != _in_ch || _af->format != _in_fmt) { swr_free(&_swr); return _put_audio(); }
		s64 const ms = _ms(_af, _ai); s64 const len = 1000ll*_af->nb_samples/_af->sample_rate;
		if (ms >= 0 && ms + len <= _start) return true;
		int const need = swr_get_out_samples(_swr, _af->nb_samples); if (need < 0 || need > int(AUDIO_FRAMES/2)) return true;
		observe(); u32 const used = _o.made_audio - _c.used_audio; if (used > AUDIO_FRAMES || AUDIO_FRAMES - used < u32(need)) return false;
		if (!_audio_begun) { _audio_begun = true; if (ms > _start) _o.audio_start_ms = ms; }

		/* convert in pieces that do not cross the end of the ring */
		u32 at = _o.made_audio; u8 const *const *in = _af->extended_data; int in_n = _af->nb_samples;
		for (int i = 0; i < 8; i++) {
			u32 const pos = at % AUDIO_FRAMES, room = AUDIO_FRAMES - pos; u8 *out[1] = { (u8 *)&_o.audio[pos*2] };
			int const got = swr_convert(_swr, out, int(room), (uint8_t const **)in, in_n); in = nullptr; in_n = 0;
			if (got <= 0) break;
			at += u32(got); if (u32(got) < room) break;
		}
		publish(); _o.made_audio = at; publish(); return true;
	}
	int _in_rate = 0, _in_ch = 0, _in_fmt = 0;

	/* 1: a frame waits now, 0: more packets needed, -1: finished */
	int _pull(AVCodecContext *c, Queue &q, AVFrame *f, bool &sent)
	{
		for (int i = 0; i < 64; i++) {
			int const r = avcodec_receive_frame(c, f);
			if (r >= 0) return 1;
			if (r == AVERROR_EOF) return -1;
			if (AVPacket *p = q.front()) { if (avcodec_send_packet(c, p) == AVERROR(EAGAIN)) return 0; q.pop(); continue; }
			if (!_eof) return 0;
			if (sent) return -1;
			sent = true; avcodec_send_packet(c, nullptr);
		}
		return 0;
	}

	void _end_audio() { _a_done = true; publish(); _o.audio_done = 1; publish(); }

	bool _read()
	{
		if (_eof || _vq.n == Queue::MAX || _aq.n == Queue::MAX || _vq.bytes + _aq.bytes > QUEUE_BYTES) return false;
		int const r = av_read_frame(_f, _pkt);
		if (r < 0) { if (r == AVERROR(EAGAIN)) return true; if (r != AVERROR_EOF && ++_errors < 50) return true; _eof = true; return true; }
		if (_pkt->stream_index == _vi) _vq.push(_pkt); else if (_pkt->stream_index == _ai) _aq.push(_pkt);
		av_packet_unref(_pkt); return true;
	}

	/* do a small piece of work; false: nothing to do until Lira has used something */
	bool step()
	{
		observe();
		if (_c.magic != CONTROL_MAGIC) return false;
		if (_c.serial != _serial) { _begin(); return true; }
		if (_o.status != PLAYING || !_f) return false;

		bool worked = false;
		if (!_a_done) {
			if (!_have_a) { unsigned const n = _aq.n; int const r = _pull(_ac, _aq, _af, _asent); if (_aq.n < n) worked = true; if (r > 0) _have_a = true; else if (r < 0) { _end_audio(); worked = true; } }
			if (_have_a && _put_audio()) { av_frame_unref(_af); _have_a = false; worked = true; }
		}
		/* sound first: a missing picture is hardly seen, a hole in the sound is always heard */
		if (!_a_done && !_v_done && !_have_a && _o.made_audio - _c.used_audio < RATE) { if (_aq.n || worked) return true; if (_read()) return true; }
		if (!_v_done) {
			if (!_have_v) { unsigned const n = _vq.n; int const r = _pull(_vc, _vq, _vf, _vsent); if (_vq.n < n) worked = true; if (r > 0) _have_v = true; else if (r < 0) { _v_done = true; worked = true; } }
			if (_have_v && _put_picture()) { av_frame_unref(_vf); _have_v = false; worked = true; if (_cover) _v_done = true; }
		}
		if (_v_done && _a_done) { _o.status = ENDED; publish(); return true; }

		/* read ahead while a decoder is hungry, even when the other one is full */
		bool const hungry = (!_v_done && !_have_v && !_vq.n) || (!_a_done && !_have_a && !_aq.n);
		if (hungry && _read()) worked = true;
		else if (hungry && !worked && !_eof) {
			/* one stream has filled the queues while the other is missing: go on without waiting for it */
			if (!_v_done && !_have_v && !_vq.n) _v_done = true; else _end_audio();
			worked = true;
		}
		/* nothing else to do: read on, so a disk that is late for some seconds is not heard */
		if (!worked && _vq.bytes + _aq.bytes < AHEAD_BYTES && _read()) worked = true;
		return worked;
	}
};

#endif /* _HERMOS_MEDIA__ENGINE_H_ */
