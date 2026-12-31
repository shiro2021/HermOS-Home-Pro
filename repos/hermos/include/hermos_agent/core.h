/*
 * HermOS agent core: task lifecycle, capability grants, approval, audit
 *
 * Written on 2026-12-05 (D-026), it never got from the laptop into this repository; recovered from the
 * conversation of that day on 2026-12-31.
 *
 * Framework-free (no Genode, no heap, no exceptions) so the rules can be
 * tested on the host and reused by any agent front end (agent-neutral).
 *
 * What it enforces:
 *  - a goal runs only through a registered procedure (no free-form execution)
 *  - a procedure runs only if its capabilities are a subset of what the
 *    owner of the core granted (a procedure can never widen authority)
 *  - any procedure with side effects waits for an approval bound to the
 *    exact plan digest the human reviewed
 *  - capabilities are held only while RUNNING and cleared afterwards
 *  - every state transition is recorded in a bounded audit ring
 *
 * What it does NOT do: isolate workers in their own Genode protection domain,
 * enforce time or memory budgets, call an AI model.
 */

#ifndef _HERMOS_AGENT__CORE_H_
#define _HERMOS_AGENT__CORE_H_

namespace Hermos { namespace Agent {

enum Capability : unsigned {
	CAP_NONE = 0u, CAP_READ_SYSTEM = 1u << 0, CAP_READ_FILES = 1u << 1,
	CAP_WRITE_FILES = 1u << 2, CAP_NETWORK = 1u << 3,
	CAP_SPAWN_WORKER = 1u << 4, CAP_AI_BACKEND = 1u << 5
};

enum Effect : unsigned { EFFECT_NONE, EFFECT_REVERSIBLE, EFFECT_DESTRUCTIVE };

enum Task_state : unsigned {
	TASK_FREE, TASK_AWAITING_CLARIFICATION, TASK_AWAITING_APPROVAL,
	TASK_RUNNING, TASK_VERIFYING, TASK_SUCCEEDED, TASK_FAILED,
	TASK_DENIED, TASK_REJECTED, TASK_CANCELLED
};

enum Status : unsigned {
	STATUS_OK, STATUS_INVALID, STATUS_BUSY, STATUS_NOT_FOUND,
	STATUS_BAD_STATE, STATUS_DIGEST_MISMATCH
};

typedef bool (*Action)(void *context);

struct Procedure
{
	char const *id;        /* versioned, e.g. "hermes.system-status@1" */
	char const *goal;      /* exact goal text that selects it          */
	unsigned    caps;      /* Capability mask it needs                 */
	Effect      effect;
	Action      run;
	Action      verify;    /* must return true for SUCCEEDED           */
};

enum { MAX_TASKS = 8, AUDIT_CAP = 64, GOAL_MAX = 128, NOTE_MAX = 48 };

struct Audit_record
{
	unsigned seq, task_id;
	Task_state from, to;
	char note[NOTE_MAX];
};

struct Submit_result { Status status; Task_state state; unsigned digest; };

namespace Detail {

inline bool str_eq(char const *a, char const *b)
{
	while (*a && *a == *b) { ++a; ++b; }
	return *a == *b;
}

inline unsigned str_len(char const *s) { unsigned n = 0; while (s[n]) ++n; return n; }

inline void copy(char *dst, unsigned cap, char const *src)
{
	unsigned i = 0;
	for (; i + 1 < cap && src[i]; ++i) dst[i] = src[i];
	dst[i] = '\0';
}

inline unsigned fnv1a(unsigned h, char const *s)
{
	for (; *s; ++s) { h ^= static_cast<unsigned char>(*s); h *= 16777619u; }
	return h;
}

inline unsigned fnv1a_word(unsigned h, unsigned w)
{
	for (int i = 0; i < 4; ++i) { h ^= (w >> (8 * i)) & 0xffu; h *= 16777619u; }
	return h;
}

}

inline bool transition_allowed(Task_state from, Task_state to)
{
	switch (from) {
	case TASK_FREE:
		return to == TASK_AWAITING_CLARIFICATION || to == TASK_AWAITING_APPROVAL
		    || to == TASK_RUNNING || to == TASK_DENIED;
	case TASK_AWAITING_CLARIFICATION:
		return to == TASK_CANCELLED;
	case TASK_AWAITING_APPROVAL:
		return to == TASK_RUNNING || to == TASK_REJECTED || to == TASK_CANCELLED;
	case TASK_RUNNING:
		return to == TASK_VERIFYING || to == TASK_FAILED;
	case TASK_VERIFYING:
		return to == TASK_SUCCEEDED || to == TASK_FAILED;
	default:
		return false;   /* terminal states never change */
	}
}

class Core
{
	public:

		struct Task
		{
			unsigned id = 0;
			Task_state state = TASK_FREE;
			int procedure = -1;
			unsigned held_caps = 0;     /* non-zero only while RUNNING */
			unsigned digest = 0;
			unsigned touched = 0;
			char goal[GOAL_MAX] { };
		};

	private:

		Procedure const *_procs;
		unsigned const _n;
		unsigned const _granted;
		void *const _context;
		Task _tasks[MAX_TASKS] { };
		Audit_record _audit[AUDIT_CAP] { };
		unsigned _audit_seq = 0;
		unsigned _clock = 0;

		Task *_find(unsigned id)
		{
			for (Task &t : _tasks)
				if (t.state != TASK_FREE && t.id == id) return &t;
			return nullptr;
		}

		static bool _terminal(Task_state s)
		{
			return s == TASK_SUCCEEDED || s == TASK_FAILED || s == TASK_DENIED
			    || s == TASK_REJECTED || s == TASK_CANCELLED;
		}

		Task *_allocate()
		{
			Task *oldest = nullptr;
			for (Task &t : _tasks) {
				if (t.state == TASK_FREE) return &t;
				if (_terminal(t.state) && (!oldest || t.touched < oldest->touched))
					oldest = &t;
			}
			return oldest;   /* may be null: every slot still active */
		}

		void _go(Task &t, Task_state to, char const *note)
		{
			Audit_record &r = _audit[_audit_seq % AUDIT_CAP];
			r.seq = ++_audit_seq;
			r.task_id = t.id;
			r.from = t.state;
			r.to = to;
			Detail::copy(r.note, NOTE_MAX, note);
			t.state = to;
			t.touched = ++_clock;
		}

		static unsigned _digest(Procedure const &p, char const *goal)
		{
			unsigned h = 2166136261u;
			h = Detail::fnv1a(h, p.id);
			h = Detail::fnv1a(h, goal);
			h = Detail::fnv1a_word(h, p.caps);
			return Detail::fnv1a_word(h, static_cast<unsigned>(p.effect));
		}

		void _execute(Task &t)
		{
			Procedure const &p = _procs[t.procedure];
			t.held_caps = p.caps;                  /* grant       */
			_go(t, TASK_RUNNING, p.id);
			bool const ran = p.run ? p.run(_context) : false;
			t.held_caps = 0;                       /* revoke      */
			if (!ran) { _go(t, TASK_FAILED, "run failed; capabilities revoked"); return; }
			_go(t, TASK_VERIFYING, "capabilities revoked");
			bool const ok = p.verify ? p.verify(_context) : false;
			_go(t, ok ? TASK_SUCCEEDED : TASK_FAILED,
			    ok ? "verification passed" : "verification failed");
		}

	public:

		Core(Procedure const *procs, unsigned n, unsigned granted, void *context)
		: _procs(procs), _n(n), _granted(granted), _context(context) { }

		Submit_result submit(unsigned id, char const *goal)
		{
			if (!id || !goal || !goal[0] || Detail::str_len(goal) >= GOAL_MAX)
				return { STATUS_INVALID, TASK_FREE, 0 };
			if (_find(id)) return { STATUS_INVALID, TASK_FREE, 0 };

			Task *t = _allocate();
			if (!t) return { STATUS_BUSY, TASK_FREE, 0 };
			*t = Task { };
			t->id = id;
			t->touched = ++_clock;
			Detail::copy(t->goal, GOAL_MAX, goal);

			for (unsigned i = 0; i < _n; ++i) {
				if (!Detail::str_eq(_procs[i].goal, goal)) continue;
				t->procedure = static_cast<int>(i);
				t->digest = _digest(_procs[i], goal);
				if ((_procs[i].caps & ~_granted) != 0) {
					_go(*t, TASK_DENIED, "procedure needs ungranted capability");
				} else if (_procs[i].effect != EFFECT_NONE) {
					_go(*t, TASK_AWAITING_APPROVAL, "side effects: approval required");
				} else {
					_execute(*t);
				}
				return { STATUS_OK, t->state, t->digest };
			}

			_go(*t, TASK_AWAITING_CLARIFICATION,
			    (_granted & CAP_AI_BACKEND) ? "no procedure; AI planning needed"
			                                : "no procedure; no AI backend");
			return { STATUS_OK, t->state, 0 };
		}

		Status approve(unsigned id, unsigned reviewed_digest)
		{
			Task *t = _find(id);
			if (!t) return STATUS_NOT_FOUND;
			if (t->state != TASK_AWAITING_APPROVAL) return STATUS_BAD_STATE;
			if (reviewed_digest != t->digest) return STATUS_DIGEST_MISMATCH;
			_execute(*t);
			return STATUS_OK;
		}

		Status reject(unsigned id)
		{
			Task *t = _find(id);
			if (!t) return STATUS_NOT_FOUND;
			if (t->state != TASK_AWAITING_APPROVAL) return STATUS_BAD_STATE;
			_go(*t, TASK_REJECTED, "human rejected the plan");
			return STATUS_OK;
		}

		Status cancel(unsigned id)
		{
			Task *t = _find(id);
			if (!t) return STATUS_NOT_FOUND;
			if (!transition_allowed(t->state, TASK_CANCELLED)) return STATUS_BAD_STATE;
			_go(*t, TASK_CANCELLED, "cancelled before execution");
			return STATUS_OK;
		}

		Task const *task(unsigned id) { return _find(id); }

		unsigned audit_count() const
		{
			return _audit_seq < AUDIT_CAP ? _audit_seq : unsigned(AUDIT_CAP);
		}

		/* i = 0 is the oldest retained record */
		Audit_record const &audit_at(unsigned i) const
		{
			unsigned const first = _audit_seq - audit_count();
			return _audit[(first + i) % AUDIT_CAP];
		}
};

} }

#endif
