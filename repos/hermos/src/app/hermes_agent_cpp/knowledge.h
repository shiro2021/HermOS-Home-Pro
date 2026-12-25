/*
 * Shiro's knowledge about HermOS: answers that need no model.
 *
 * The knowledge base (tools/shiro-brain/build_kb.py) has entries of "Q: question | other wording | ..." and
 * "A: answer". A question that clearly asks for an entry gets that answer word for word: at once, offline, and
 * never invented. Everything else goes to a model, together with the entries that could help.
 *
 * Freestanding C++, tested on the host (src/test/shiro_host).
 */

#ifndef KNOWLEDGE_H
#define KNOWLEDGE_H

#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cmath>

namespace Shiro_knowledge {

	using Words = std::vector<std::string>;

	inline bool filler(std::string const &t)
	{
		static char const *const w[] = {
			"what", "whats", "is", "are", "was", "the", "a", "an", "do", "does", "did", "i", "im", "how", "to", "of", "it",
			"its", "in", "on", "for", "and", "or", "you", "your", "we", "can", "could", "would", "will", "should", "me", "my",
			"tell", "about", "please", "there", "s", "t", "be", "this", "that", "with", "which", "who", "where", "when", "why",
			"have", "has", "had", "get", "got", "any", "some", "at", "by", "from", "if", "so", "as", "am", "explain",
			"describe", "waht", "wat", "wich", "teh", "each", "other", "exactly", "really", "just", "want", "need", "know", "work", "working", "use", "using", "show", "give",
			"hi", "hello", "hey", "shiro", "mean", "means", "called", "thing" };
		for (char const *x : w) if (t == x) return true;
		return false;
	}

	inline std::string stem(std::string t)
	{
		static struct { char const *from, *to; } const same[] = {
			{ "wlan", "wifi" }, { "wireless", "wifi" }, { "website", "webpage" }, { "site", "webpage" },
			{ "colour", "color" }, { "colours", "color" }, { "pc", "computer" }, { "notebook", "laptop" },
			{ "ram", "memory" }, { "setup", "install" }, { "installation", "install" }, { "installer", "install" },
			{ "installing", "install" }, { "installed", "install" }, { "quit", "close" }, { "exit", "close" },
			{ "closing", "close" }, { "updating", "update" }, { "upgrade", "update" }, { "launch", "start" },
			{ "open", "start" }, { "run", "start" }, { "running", "start" }, { "runs", "start" }, { "usable", "support" },
			{ "supported", "support" }, { "program", "app" }, { "programs", "app" }, { "application", "app" },
			{ "applications", "app" }, { "online", "internet" }, { "saved", "store" }, { "stored", "store" },
			{ "documents", "file" }, { "llm", "model" }, { "agents", "agent" }, { "downloading", "download" } };
		for (auto const &x : same) if (t == x.from) return x.to;
		if (t.size() > 3 && t.back() == 's' && t[t.size() - 2] != 's') t.pop_back();
		return t;
	}

	/* the text in lower case, with single spaces and without punctuation */
	inline std::string plain(std::string const &s)
	{
		std::string out;
		for (char ch : s) {
			unsigned char const c = static_cast<unsigned char>(ch);
			if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80) out += ch;
			else if (c >= 'A' && c <= 'Z') out += char(c + 32);
			else if (c != '\'' && !out.empty() && out.back() != ' ') out += ' ';
		}
		while (!out.empty() && out.back() == ' ') out.pop_back();
		return out;
	}

	inline Words words(std::string const &s)
	{
		Words raw, out;

		/* the name of a component counts as a word of its own, next to its parts */
		{
			std::string const p = plain(s);
			for (size_t pos = 0; pos < p.size(); ) {
				size_t e = p.find(' ', pos);
				if (e == std::string::npos) e = p.size();
				std::string const w = p.substr(pos, e - pos);
				if (w.find('_') != std::string::npos) out.push_back(w);
				pos = e + 1;
			}
		}
		std::string cur;
		auto flush = [&] { if (!cur.empty()) raw.push_back(cur); cur.clear(); };
		for (char ch : s) {
			unsigned char const c = static_cast<unsigned char>(ch);
			if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) cur += ch;
			else if (c >= 'A' && c <= 'Z') cur += char(c + 32);
			else if (c == '\'') continue;
			else flush();
		}
		flush();
		for (size_t i = 0; i < raw.size(); i++) {
			/* two spellings of one word */
			if (i + 1 < raw.size() && ((raw[i] == "wi" && raw[i + 1] == "fi") || (raw[i] == "web" && (raw[i + 1] == "page" || raw[i + 1] == "pages" || raw[i + 1] == "site"))
			 || (raw[i] == "short" && raw[i + 1] == "cuts") || (raw[i] == "work" && raw[i + 1] == "space"))) {
				out.push_back(raw[i] == "wi" ? "wifi" : raw[i] == "web" ? "webpage" : raw[i] + raw[i + 1]);
				i++;
				continue;
			}
			if (!filler(raw[i])) out.push_back(stem(raw[i]));
		}
		std::sort(out.begin(), out.end());
		out.erase(std::unique(out.begin(), out.end()), out.end());
		return out;
	}

	/* one typing mistake: a letter wrong, missing, too many, or two swapped */
	inline bool almost(std::string const &a, std::string const &b)
	{
		if (a.size() == 3 && b.size() == 4) return b.compare(0, 3, a) == 0;
		if (a.size() < 5 || b.size() < 5) return false;
		size_t const la = a.size(), lb = b.size();
		if (la > lb + 1 || lb > la + 1) return false;
		size_t i = 0;
		while (i < la && i < lb && a[i] == b[i]) i++;
		if (i == la && i == lb) return true;
		if (la == lb)
			return a.compare(i + 1, std::string::npos, b, i + 1, std::string::npos) == 0
			    || (i + 1 < la && a[i] == b[i + 1] && a[i + 1] == b[i] && a.compare(i + 2, std::string::npos, b, i + 2, std::string::npos) == 0);
		return la > lb ? a.compare(i + 1, std::string::npos, b, i, std::string::npos) == 0
		               : a.compare(i, std::string::npos, b, i + 1, std::string::npos) == 0;
	}

	struct Entry { std::string title, answer; std::vector<std::string> plain; std::vector<Words> asks; Words text; };

	struct Match { size_t entry; double score; double cover; };

	class Base
	{
		public:

			void load(std::string const &kb)
			{
				size_t pos = 0;
				while (pos < kb.size()) {
					size_t end = kb.find("\n\n", pos);
					if (end == std::string::npos) end = kb.size();
					_add(kb.substr(pos, end - pos));
					pos = end + 2;
				}
				for (auto const &e : _entries) {
					Words all = e.text;
					for (auto const &a : e.asks) all.insert(all.end(), a.begin(), a.end());
					std::sort(all.begin(), all.end());
					all.erase(std::unique(all.begin(), all.end()), all.end());
					for (auto const &w : all) _df[w]++;
				}
			}

			size_t size() const { return _entries.size(); }

			Entry const &entry(size_t i) const { return _entries[i]; }

			/* best entries first; 'score' compares with the closest wording, 'cover' is the known part of the question */
			std::vector<Match> search(std::string const &question, size_t max) const
			{
				std::vector<Match> out;
				std::string const asked = _spaced(plain(question));

				/* exactly one of the wordings: also for "who are you", which has no word that says anything */
				for (size_t i = 0; i < _entries.size(); i++)
					for (auto const &p : _entries[i].plain)
						if (p == asked) { out.push_back({ i, 1, 1 }); return out; }

				Words q = words(question);
				for (auto &w : q) w = _corrected(w);
				double total = 0;
				for (auto const &w : q) total += _weight(w);
				if (total <= 0) return out;

				for (size_t i = 0; i < _entries.size(); i++) {
					Match m { i, 0, 0 };
					for (auto const &ask : _entries[i].asks) {
						double both = 0, sum = 0;
						for (auto const &w : ask) sum += _weight(w);
						for (auto const &w : q) if (std::find(ask.begin(), ask.end(), w) != ask.end()) both += _weight(w);
						m.score = std::max(m.score, 2*both/(sum + total));
					}
					for (auto const &w : q) {
						bool known = std::binary_search(_entries[i].text.begin(), _entries[i].text.end(), w);
						for (auto const &ask : _entries[i].asks) known = known || std::find(ask.begin(), ask.end(), w) != ask.end();
						if (known) m.cover += _weight(w)/total;
					}
					if (m.score > 0 || m.cover > 0.3) out.push_back(m);
				}
				std::stable_sort(out.begin(), out.end(), [] (Match const &a, Match const &b) {
					return a.score + 0.25*a.cover > b.score + 0.25*b.cover; });
				if (out.size() > max) out.resize(max);
				return out;
			}

			/* sure enough to answer without a model? */
			static bool sure(Match const &m) { return m.score >= 0.70 || (m.score >= 0.60 && m.cover >= 0.99); }

			/* about HermOS, although it is not clear what exactly is asked? */
			bool about_hermos(std::string const &question, std::vector<Match> const &found) const
			{
				for (auto const &w : words(question))
					for (char const *name : { "hermo", "w1", "falkon", "netsurf", "genode", "nova", "mykee", "hermes", "cell" })
						if (w == name) return found.empty() || w != "cell" || found[0].cover >= 0.35;
				for (auto const &w : words(question))
					if (w.find('_') != std::string::npos && _df.count(w)) return true;
				return !found.empty() && (found[0].score >= 0.50 || found[0].cover >= 0.45);
			}

			/* the answer if it is not clear: the closest topics, to type or to rephrase */
			std::string suggestions(std::vector<Match> const &found) const
			{
				if (found.empty())
					return "That is about HermOS, but I do not know the answer, and I do not want to guess. "
					       "Type \"help\" to see what I know.";
				std::string s = "I am not sure what you mean, and I do not want to guess. Closest topics I know:";
				for (auto const &m : found) s += "\n- " + _entries[m.entry].title;
				return s + "\nType one of them, or ask in other words.";
			}

			/* the facts for a model that can be trusted with them (not the small local one) */
			std::string facts(std::vector<Match> const &found) const
			{
				std::string s;
				for (auto const &m : found) s += "- " + _entries[m.entry].title + " " + _entries[m.entry].answer + "\n";
				return s;
			}

		private:

			std::vector<Entry> _entries { };
			std::unordered_map<std::string, unsigned> _df { };

			/* "report rom" is "report_rom" */
			static std::string _spaced(std::string s) { std::replace(s.begin(), s.end(), '_', ' '); return s; }

			void _add(std::string const &p)
			{
				if (p.compare(0, 3, "Q: ") != 0) return;
				size_t const nl = p.find("\nA: ");
				if (nl == std::string::npos) return;
				Entry e { };
				std::string const q = p.substr(3, nl - 3);
				e.answer = p.substr(nl + 4);
				while (!e.answer.empty() && (e.answer.back() == '\n' || e.answer.back() == ' ')) e.answer.pop_back();
				for (size_t pos = 0; pos <= q.size(); ) {
					size_t end = q.find(" | ", pos);
					if (end == std::string::npos) end = q.size();
					std::string const one = q.substr(pos, end - pos);
					if (e.title.empty()) e.title = one;
					e.plain.push_back(_spaced(plain(one)));
					Words const w = words(one);
					if (!w.empty()) e.asks.push_back(w);
					pos = end + 3;
				}
				e.text = words(e.answer);
				_entries.push_back(e);
			}

			/* rare words say more; a word nobody knows says that the question is about something else */
			double _weight(std::string const &w) const
			{
				auto const it = _df.find(w);
				double const df = it == _df.end() ? 0.5 : it->second;
				return std::log(1.0 + double(_entries.size())/df);
			}

			std::string _corrected(std::string const &w) const
			{
				if (_df.count(w)) return w;
				std::string best = w; unsigned n = 0;
				for (auto const &p : _df) if (almost(w, p.first) && (p.second > n || (p.second == n && p.first < best))) { best = p.first; n = p.second; }
				return best;
			}
	};

	/*
	 * The value of attribute 'name' in a report of the desktop. Genode 26.11 writes "ui_intent | id: 3 | prompt: ...",
	 * older versions wrote <ui_intent prompt="..."/>. The attribute must be the last one: its value may contain anything.
	 */
	inline std::string last_attribute(std::string const &report, std::string const &name)
	{
		size_t p = report.find(" " + name + "=\"");
		if (!report.empty() && report[0] == '<') {
			if (p == std::string::npos) return std::string();
			p += name.size() + 3;
			size_t const e = report.find('"', p);
			return e == std::string::npos ? std::string() : report.substr(p, e - p);
		}
		p = report.find("| " + name + ": ");
		if (p == std::string::npos) return std::string();
		p += name.size() + 4;
		return report.substr(p, report.find('\n', p) - p);
	}
}

#endif /* KNOWLEDGE_H */
