/*
 * \brief  Agents: what each may do, his plan, his time, his diary
 * \author HermOS
 * \date   2026-12-31
 *
 * An AI writes a plan from one sentence; read_plan() refuses everything that is not a known ability with
 * the right inputs. The rights of an agent follow from the steps the person has agreed to. Results of
 * earlier steps are put into later ones as text; they can never become a step. Behaviour spec:
 * doc/HERMES_REA.md. Standard C++ only, tested on the host (src/test/hermos_agent_host/agents_test.cc).
 */
#ifndef _HERMOS_AGENT__AGENTS_H_
#define _HERMOS_AGENT__AGENTS_H_

#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace Hermos { namespace Agents {

using json = nlohmann::json;

enum Effect { READS, ADDS, TELLS };            /* no ability deletes or overwrites */

struct Ability
{
	char const *name, *right;                  /* "right" is what the person reads before the yes */
	Effect      effect;
	char const *input[2];
	bool        costs;                         /* asks an AI: may cost money at each run */
	char const *help;                          /* for the AI that writes the plan */
};

static Ability const abilities[] = {
	{ "web.read",   "read this web page",                  READS, { "url",   nullptr }, false, "text of one https page" },
	{ "web.search", "search the internet",                 READS, { "words", nullptr }, false, "text of the best pages found" },
	{ "ai.ask",     "ask the chosen AI",                   READS, { "text",  nullptr }, true,  "answer of an AI to 'text'; for summaries, choices, writing" },
	{ "note.read",  "read one of your notes",              READS, { "title", nullptr }, false, "text of the note with this title" },
	{ "note.new",   "write a new note",                    ADDS,  { "title", "text"  }, false, "a new note; never changes an old one" },
	{ "memory.add", "remember something",                  ADDS,  { "text",  nullptr }, false, "one short fact kept for later" },
	{ "tell",       "show you a message",                  TELLS, { "text",  nullptr }, false, "a message on the desktop" },
};

static inline Ability const *ability(std::string const &n) { for (auto const &a : abilities) if (n == a.name) return &a; return nullptr; }

struct Step { std::string what; std::map<std::string, std::string> in; std::string as; };

/* minutes since 1970 in the person's own time */
using Minute = long long;

struct Schedule
{
	enum Kind { ONLY_WHEN_ASKED, ONCE, EVERY_MINUTES, DAILY } kind = ONLY_WHEN_ASKED;
	int    minutes = 0;                        /* EVERY_MINUTES: the distance; DAILY: after midnight */
	unsigned days  = 0x7f;                     /* DAILY: bit 0 Monday ... bit 6 Sunday */
	Minute at      = 0;                        /* ONCE */

	/* first time after 'now', -1: never */
	Minute next(Minute now, Minute last) const
	{
		switch (kind) {
		case ONCE:          return last >= at || now > at + 24*60 ? -1 : at > now ? at : now;
		case EVERY_MINUTES: return last < 0 ? now : last + minutes > now ? last + minutes : now;
		case DAILY:
			for (Minute d = now/1440 - 1; d < now/1440 + 9; d++) {
				Minute const t = d*1440 + minutes;                    /* 1 January 1970 was a Thursday */
				if (!(days >> ((d + 3) % 7) & 1) || t <= last) continue;
				if (t >= now) return t;
				if (now - t <= 3*60 && last >= 0) return now;         /* the computer was off: up to three hours late is better than never */
			}
			return -1;
		default: return -1;
		}
	}
	std::string words() const
	{
		auto two = [] (int v) { return std::string(v < 10 ? "0" : "") + std::to_string(v); };
		if (kind == DAILY) {
			static char const *const n[] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
			std::string s; if (days == 0x7f) s = "every day"; else if (days == 0x1f) s = "Monday to Friday"; else for (int i = 0; i < 7; i++) if (days >> i & 1) s += (s.empty() ? "every " : ", ") + std::string(n[i]);
			return s + " at " + two(minutes/60) + ":" + two(minutes%60);
		}
		if (kind == EVERY_MINUTES) return minutes % 60 ? "every " + std::to_string(minutes) + " minutes" : minutes == 60 ? "every hour" : "every " + std::to_string(minutes/60) + " hours";
		return kind == ONCE ? "once" : "only when you ask";
	}
};

struct Plan { std::string name, sentence; Schedule when; std::vector<Step> steps; };

enum { MAX_STEPS = 20, MAX_TEXT = 4000, MAX_RESULT = 200000, MIN_EVERY = 15, MAX_AGENTS = 12, MAX_DIARY = 200 };

/* what the AI is told */
static inline std::string plan_request(std::string const &sentence)
{
	std::string s = "Write a plan for an agent of the operating system HermOS. Answer with one JSON object and nothing else:\n"
	 "{\"name\":\"two or three words\",\"when\":{...},\"steps\":[{\"do\":\"ability\",\"in\":{...},\"as\":\"result_name\"}]}\n"
	 "\"when\" is one of {\"daily\":\"08:00\",\"days\":[1,2,3,4,5]} (1 is Monday, days may be left out), {\"every_minutes\":60}, {\"ask\":true}.\n"
	 "An input may contain {result_name} of an earlier step. {date} is the date of the run. Use only these abilities:\n";
	for (auto const &a : abilities) { s += std::string("- ") + a.name + "("; for (int i = 0; i < 2 && a.input[i]; i++) s += (i ? ", " : "") + std::string(a.input[i]); s += std::string("): ") + a.help + "\n"; }
	return s + "Use ai.ask only where thinking is needed. If the task cannot be done with these abilities, answer {\"cannot\":\"one plain sentence why\"}.\nThe task: " + sentence;
}

static inline bool result_name(std::string const &n)
{ if (n.empty() || n.size() > 24 || n == "date") return false; for (char c : n) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false; return true; }

/* the names in {braces}; other braces are plain text */
template <typename FN> void for_each_name(std::string const &t, FN const &fn)
{
	for (size_t i = t.find('{'); i != std::string::npos; i = t.find('{', i + 1)) {
		size_t const e = t.find('}', i); if (e == std::string::npos) return;
		std::string const n = t.substr(i + 1, e - i - 1); if (n == "date" || result_name(n)) fn(i, e + 1, n);
	}
}

/* the answer of the AI into a plan; "why" says in plain words what is wrong with it */
static inline bool read_plan(std::string const &answer, std::string const &sentence, Plan &out, std::string &why)
{
	size_t const a = answer.find('{'), b = answer.rfind('}');
	json const j = a == std::string::npos || b == std::string::npos || b < a ? json() : json::parse(answer.substr(a, b - a + 1), nullptr, false);
	auto no = [&] (std::string const &w) { why = w; return false; };
	if (!j.is_object()) return no("The AI did not answer with a plan.");
	if (j.contains("cannot") && j["cannot"].is_string()) return no(j["cannot"].get<std::string>().substr(0, 200));
	Plan p; p.sentence = sentence.substr(0, 500);
	p.name = j.contains("name") && j["name"].is_string() ? j["name"].get<std::string>() : "";
	std::string clean; for (char c : p.name) if ((unsigned char)c >= 32 && c != '/' && c != '\\') clean += c;
	p.name = clean.substr(0, 40); if (p.name.empty()) return no("The plan has no name.");

	json const w = j.contains("when") && j["when"].is_object() ? j["when"] : json::object();
	if (w.contains("daily")) {
		std::string const t = w["daily"].is_string() ? w["daily"].get<std::string>() : ""; int h = -1, m = -1;
		if (t.size() == 5 && t[2] == ':') { auto d = [&] (int i) { return t[size_t(i)] >= '0' && t[size_t(i)] <= '9' ? t[size_t(i)] - '0' : -100; }; h = d(0)*10 + d(1); m = d(3)*10 + d(4); }
		if (h < 0 || h > 23 || m < 0 || m > 59) return no("The plan has no valid time.");
		p.when.kind = Schedule::DAILY; p.when.minutes = h*60 + m;
		if (w.contains("days")) { p.when.days = 0; if (w["days"].is_array()) for (auto const &d : w["days"]) if (d.is_number_integer() && d.get<int>() >= 1 && d.get<int>() <= 7) p.when.days |= 1u << (d.get<int>() - 1); if (!p.when.days) return no("The plan has no valid day."); }
	} else if (w.contains("every_minutes")) {
		if (!w["every_minutes"].is_number_integer()) return no("The plan has no valid time.");
		long long const m = w["every_minutes"].get<long long>();
		if (m < MIN_EVERY || m > 7*1440) return no("An agent can run at most every " + std::to_string(int(MIN_EVERY)) + " minutes and at least once a week.");
		p.when.kind = Schedule::EVERY_MINUTES; p.when.minutes = int(m);
	}

	if (!j.contains("steps") || !j["steps"].is_array() || j["steps"].empty()) return no("The plan has no steps.");
	if (j["steps"].size() > MAX_STEPS) return no("The plan has too many steps.");
	std::map<std::string, bool> known;
	for (auto const &s : j["steps"]) {
		Step st; st.what = s.is_object() && s.contains("do") && s["do"].is_string() ? s["do"].get<std::string>() : "";
		Ability const *const ab = ability(st.what);
		if (!ab) return no("The plan wants something HermOS cannot do: " + st.what.substr(0, 40));
		json const in = s.contains("in") && s["in"].is_object() ? s["in"] : json::object();
		for (int i = 0; i < 2 && ab->input[i]; i++) {
			if (!in.contains(ab->input[i]) || !in[ab->input[i]].is_string()) return no(std::string("The step ") + ab->name + " says nothing about: " + ab->input[i]);
			std::string const v = in[ab->input[i]].get<std::string>();
			if (v.empty() || v.size() > MAX_TEXT) return no(std::string("The step ") + ab->name + " is empty or too long.");
			std::string missing; for_each_name(v, [&] (size_t, size_t, std::string const &n) { if (n != "date" && !known[n]) missing = n; });
			if (!missing.empty()) return no("The plan uses a result that does not exist: " + missing);
			st.in[ab->input[i]] = v;
		}
		if (in.size() != st.in.size()) return no(std::string("The step ") + ab->name + " has an input that nobody knows.");
		/* the page is part of what the person agrees to: it never comes from another page */
		if (st.what == "web.read") { std::string const &u = st.in["url"]; bool open = false; for_each_name(u, [&] (size_t, size_t, std::string const &) { open = true; }); if (open || u.compare(0, 8, "https://") || u.find_first_of(" \n\t\"<>@") != std::string::npos) return no("The plan must name the web page exactly, with https."); }
		if (s.contains("as") && s["as"].is_string()) { st.as = s["as"].get<std::string>(); if (!result_name(st.as) || known[st.as]) return no("The plan has a result with a wrong name."); known[st.as] = true; }
		p.steps.push_back(st);
	}
	out = p; return true;
}

/* what the person reads before the yes */
static inline std::vector<std::string> plan_words(Plan const &p)
{
	std::vector<std::string> v; v.push_back(p.name + ": " + p.when.words());
	for (auto const &s : p.steps) { Ability const *const a = ability(s.what); if (!a) continue; std::string t = a->right, d; for (int i = 0; i < 2 && a->input[i]; i++) if (std::string(a->input[i]) != "text" || !a->input[1]) d += (d.empty() ? "" : ", ") + s.in.at(a->input[i]); v.push_back(t + ": " + d); }
	return v;
}
static inline int ai_calls(Plan const &p) { int n = 0; for (auto const &s : p.steps) { auto a = ability(s.what); n += a && a->costs; } return n; }

/* a number for exactly this plan: the yes belongs to it and to no other */
static inline json to_json(Plan const &);
static inline unsigned long long seal(Plan const &p) { unsigned long long h = 14695981039346656037ull; for (unsigned char c : to_json(p).dump()) { h ^= c; h *= 1099511628211ull; } return h; }

static inline json to_json(Plan const &p)
{
	json s = json::array(); for (auto const &x : p.steps) s.push_back({ { "do", x.what }, { "in", x.in }, { "as", x.as } });
	return { { "name", p.name }, { "sentence", p.sentence }, { "kind", int(p.when.kind) }, { "minutes", p.when.minutes }, { "days", p.when.days }, { "at", p.when.at }, { "steps", s } };
}

/* the hands: implemented by the component, and by the test */
struct Hands { virtual ~Hands() { } virtual bool act(std::string const &ability, std::map<std::string, std::string> const &in, std::string &out, std::string &why) = 0; virtual bool stop() { return false; } };

struct Entry { Minute when; bool ok; std::string text; };

struct Agent
{
	unsigned id = 0; Plan plan; unsigned long long agreed = 0;      /* seal of the plan the person said yes to */
	bool paused = false; Minute last = -1, born = 0; int failed_in_a_row = 0;
	std::vector<Entry> diary;
	bool allowed() const { return agreed && agreed == seal(plan); }
	void write(Minute t, bool ok, std::string const &s) { diary.push_back({ t, ok, s.substr(0, 300) }); if (diary.size() > MAX_DIARY) diary.erase(diary.begin()); }
	Minute next(Minute now) const { return paused || !allowed() ? -1 : plan.when.next(now, last < 0 ? (plan.when.kind == Schedule::DAILY ? born : -1) : last); }
};

static inline bool run(Agent &a, Hands &h, Minute now, std::string const &date)
{
	a.last = now;
	auto fail = [&] (std::string const &w) { a.write(now, false, w); if (++a.failed_in_a_row >= 5) { a.paused = true; a.write(now, false, "Paused after five failures in a row."); } return false; };
	if (!a.allowed()) return fail("Not run: nobody has agreed to this plan.");
	std::map<std::string, std::string> got; got["date"] = date; int n = 0;
	for (auto const &s : a.plan.steps) {
		n++; if (h.stop()) return fail("Stopped at step " + std::to_string(n) + ".");
		std::map<std::string, std::string> in;
		for (auto const &x : s.in) {                            /* one pass: braces inside a result stay text */
			std::string t; size_t at = 0; for_each_name(x.second, [&] (size_t b, size_t e, std::string const &name) { if (b < at) return; t += x.second.substr(at, b - at) + got[name]; at = e; });
			in[x.first] = (t + x.second.substr(at)).substr(0, MAX_RESULT);
		}
		std::string out, why; if (!h.act(s.what, in, out, why)) return fail("Step " + std::to_string(n) + ", " + ability(s.what)->right + ": " + (why.empty() ? "it did not work" : why));
		if (!s.as.empty()) got[s.as] = out.substr(0, MAX_RESULT);
	}
	a.failed_in_a_row = 0; a.write(now, true, "Done, " + std::to_string(n) + " steps."); return true;
}

/* all agents, as they are kept in one file */
struct Book
{
	std::vector<Agent> agents; unsigned last_id = 0;
	Agent *find(unsigned id) { for (auto &a : agents) if (a.id == id) return &a; return nullptr; }
	Agent *add(Plan const &p, unsigned long long yes, Minute now)
	{ if (agents.size() >= MAX_AGENTS || yes != seal(p)) return nullptr; Agent a; a.id = ++last_id; a.plan = p; a.agreed = yes; a.born = now; a.write(now, true, "Created."); agents.push_back(a); return &agents.back(); }
	bool remove(unsigned id) { for (size_t i = 0; i < agents.size(); i++) if (agents[i].id == id) { agents.erase(agents.begin() + long(i)); return true; } return false; }
	Agent *due(Minute now) { Agent *best = nullptr; for (auto &a : agents) { Minute const t = a.next(now); if (t >= 0 && t <= now && (!best || a.last < best->last)) best = &a; } return best; }

	std::string save() const
	{
		json l = json::array();
		for (auto const &a : agents) { json d = json::array(); for (auto const &e : a.diary) d.push_back({ e.when, e.ok, e.text }); l.push_back({ { "id", a.id }, { "plan", to_json(a.plan) }, { "agreed", std::to_string(a.agreed) }, { "paused", a.paused }, { "last", a.last }, { "born", a.born }, { "failed", a.failed_in_a_row }, { "diary", d } }); }
		return json({ { "hermes", 1 }, { "last_id", last_id }, { "agents", l } }).dump(1, '\t', false, json::error_handler_t::replace);
	}
	/* a plan changed outside of HermOS no longer fits its yes: the agent is there but does not run */
	bool load(std::string const &text)
	{
		json const j = json::parse(text, nullptr, false); if (!j.is_object() || j.value("hermes", 0) != 1 || !j.contains("agents") || !j["agents"].is_array()) return false;
		Book b;
		try {
			b.last_id = j.value("last_id", 0u);
			for (auto const &x : j["agents"]) {
				if (b.agents.size() >= MAX_AGENTS) break;
				Agent a; json const &p = x.at("plan"); a.id = x.at("id"); a.plan.name = p.at("name"); a.plan.sentence = p.at("sentence"); int const k = p.at("kind"); a.plan.when.kind = Schedule::Kind(k < 0 || k > 3 ? 0 : k); a.plan.when.minutes = p.at("minutes"); a.plan.when.days = p.at("days"); a.plan.when.at = p.at("at");
				for (auto const &s : p.at("steps")) { Step st; st.what = s.at("do"); st.in = s.at("in").get<std::map<std::string, std::string>>(); st.as = s.at("as"); Ability const *const ab = ability(st.what); if (!ab) throw 1; for (int i = 0; i < 2 && ab->input[i]; i++) if (!st.in.count(ab->input[i])) throw 1; a.plan.steps.push_back(st); }
				if (a.plan.when.kind == Schedule::EVERY_MINUTES && a.plan.when.minutes < MIN_EVERY) throw 1;
				a.agreed = std::stoull(x.at("agreed").get<std::string>()); a.paused = x.at("paused"); a.last = x.at("last"); a.born = x.at("born"); a.failed_in_a_row = x.at("failed");
				for (auto const &e : x.at("diary")) a.diary.push_back({ e.at(0), e.at(1), e.at(2) });
				if (a.id > b.last_id) b.last_id = a.id;
				b.agents.push_back(a);
			}
		} catch (...) { return false; }
		*this = b; return true;
	}
};

} }
#endif /* _HERMOS_AGENT__AGENTS_H_ */
