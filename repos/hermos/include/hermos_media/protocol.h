/*
 * \brief  What Lyra and its media Cell say to each other
 * \author HermOS
 * \date   2026-12-26
 *
 * Lyra owns the window and the sound. A Cell without network, window, and sound decodes the file with
 * FFmpeg; it sees the media folders read-only. It gets one ROM, 'Control', and writes one report,
 * 'Stream': a few pictures and a ring of sound samples. Lyra treats every number in the stream as
 * untrusted, because a hostile file may have taken over the Cell.
 *
 * Both sides only count upwards: the Cell counts what it has produced, Lyra what it has used. A new
 * 'serial' (another file, a jump) starts all counters again at zero.
 */
#ifndef _HERMOS_MEDIA__PROTOCOL_H_
#define _HERMOS_MEDIA__PROTOCOL_H_

namespace Hermos_media {

	using u8 = unsigned char; using u32 = unsigned; using u64 = unsigned long long; using s64 = long long;

	enum : u32 {
		CONTROL_MAGIC = 0x43444d48, STREAM_MAGIC = 0x53444d48,
		RATE          = 48000,                    /* stereo, float */
		AUDIO_FRAMES  = 1u << 17,                 /* 2.7 seconds */
		MAX_W = 1920, MAX_H = 1088,
		SLOTS         = 4,
		SLOT_BYTES    = MAX_W*MAX_H*4,
		CONTROL_BYTES = 4096,
	};

	enum Status : u32 { STARTING = 0, PLAYING = 1, ENDED = 2, NO_FILE = 3, NOT_MEDIA = 4, NO_DECODER = 5 };

	struct Control
	{
		u32  magic, serial;
		s64  start_ms;                            /* where to begin */
		u32  max_w, max_h;                        /* no picture larger than this is needed */
		volatile u32 used_pictures;
		volatile u32 used_audio;                  /* in frames, wraps around */
		volatile s64 clock_ms;                    /* what is heard and seen now: later pictures only */
		char path[240];
		volatile u32 growing;                     /* the file is still being loaded: at its end, wait for more */
		volatile s64 size;                        /* how large it will be, 0: not known */
	};

	struct Picture { volatile s64 pts_ms; volatile u32 w, h; };

	struct Stream
	{
		u32          magic;
		volatile u32 serial;                      /* written last, when a new start is ready */
		volatile u32 status, has_video, has_audio;   /* has_video 2: only a cover picture */
		volatile u32 audio_done;                  /* no more sound will come */
		volatile s64 duration_ms, audio_start_ms;
		volatile u32 made_pictures;
		volatile u32 made_audio;
		volatile u32 dropped;                     /* late pictures skipped by the decoder */
		volatile u32 video_w, video_h;
		char         title[128], artist[128], codec[64];
		Picture      picture[SLOTS];
		float        audio[AUDIO_FRAMES*2];
		/* the pictures follow, 0x00rrggbb */
		u8       *pixels(u32 slot)       { return (u8 *)(this + 1) + (unsigned long)(slot % SLOTS)*SLOT_BYTES; }
		u8 const *pixels(u32 slot) const { return (u8 const *)(this + 1) + (unsigned long)(slot % SLOTS)*SLOT_BYTES; }
	};

	static constexpr unsigned long STREAM_BYTES = sizeof(Stream) + (unsigned long)(SLOTS)*SLOT_BYTES;

	static inline void publish() { __atomic_thread_fence(__ATOMIC_RELEASE); }
	/* touch every page once: a page is handed over by the kernel at its first use, better before the sound starts */
	static inline void warm(void const *p, unsigned long bytes)
	{ for (unsigned long i = 0; i < bytes; i += 4096) (void)*(char const volatile *)((char const *)p + i); }

	static inline void observe() { __atomic_thread_fence(__ATOMIC_ACQUIRE); }
}

#endif /* _HERMOS_MEDIA__PROTOCOL_H_ */
