/*
 * \brief  Search for facts that answer a question, with evidence
 *
 * No AI is involved. A fact is always a sentence, list item, or table row taken
 * verbatim from the page, and it always refers to its place in the original.
 */

#ifndef _W1__FACTS_H_
#define _W1__FACTS_H_

#include <w1/page.h>

namespace W1 {
	struct Fact;
	struct Query;
	struct Fact_finder;

	/**
	 * Return next word as folded code points, or false at the end
	 */
	template <unsigned MAX>
	struct Word
	{
		u32      c[MAX] { };
		unsigned n = 0;

		bool next(Str const &s, size_t &i)
		{
			n = 0;
			while (i < s.n) {
				size_t const at = i;
				u32 const cp = next_char(s, i, Charset::UTF8, false);
				if (word_char(cp)) {
					if (n < MAX) c[n++] = fold(cp);
				} else if (n) { i = at; return true; }
			}
			return n > 0;
		}

		bool numeric() const
		{
			for (unsigned i = 0; i < n; i++) if (c[i] >= 0x80 || !digit(u8(c[i]))) return false;
			return n > 0;
		}

		bool equals(Str const &s) const
		{
			size_t i = 0;
			unsigned k = 0;
			while (i < s.n) {
				u32 const cp = fold(next_char(s, i, Charset::UTF8, false));
				if (k >= n || c[k++] != cp) return false;
			}
			return k == n;
		}
	};
}


struct W1::Fact
{
	Str   text    { };          /* verbatim sentence, item, or row */
	Str   value   { };          /* quantity within 'text', may be empty */
	Str   heading { };          /* heading the text stands under */
	Str   columns { };          /* column titles if the text is a table row */
	Range source  { 0, 0 };     /* place in the original document */
	u32   block   = 0;
	u32   score   = 0;
	u32   matched = 0;          /* number of matched terms of the question */
	u32   cover   = 0;          /* matched part of the question in percent */
	bool  aside   = false;      /* found outside of the main content */
};


struct W1::Query
{
	static constexpr unsigned MAX_TERMS = 16;

	using Term = Word<40>;

	Term     terms[MAX_TERMS] { };
	unsigned num        = 0;
	bool     price_word[MAX_TERMS] { };   /* "cost" and the like */
	bool     wants_price = false;

	explicit Query(Str const &question)
	{
		static constexpr Str stop[] = {
			"a", "an", "and", "are", "at", "by", "can", "did", "do", "does", "for",
			"from", "has", "have", "how", "i", "in", "is", "it", "its", "many", "me",
			"much", "my", "of", "on", "or", "that", "the", "their", "there", "this",
			"to", "was", "were", "what", "when", "where", "which", "who", "why",
			"will", "with", "you", "your", "use", "used", "uses", "using", "get", "tell",
			"show", "find", "should", "need", "be",
			"auf", "aus", "bei", "das", "dem", "den", "der", "des", "die", "ein",
			"eine", "einem", "einen", "einer", "es", "f\u00fcr", "hat", "ich", "im",
			"ist", "man", "mein", "meine", "mich", "mir", "mit", "oder", "pro",
			"sind", "und", "viel", "viele", "von", "wann", "war", "warum", "was",
			"benutzt", "verwendet", "nutzt", "gibt", "brauche", "kann", "wird", "werden",
			"welche", "welcher", "welches", "wer", "wie", "wo", "zu", "zum", "zur",
			"\u0437\u0430", "\u0438", "\u0435", "\u043a\u043e\u043b\u043a\u043e",
			"\u043a\u0430\u043a", "\u043a\u0430\u043a\u0432\u043e", "\u043d\u0430",
			"\u043e\u0442", "\u0441\u0435", "\u0441\u0438", "\u0441\u0430", "\u0432" };
		static constexpr Str price[] = {
			"price", "prices", "cost", "costs", "cheap", "cheapest", "expensive",
			"preis", "preise", "kostet", "kosten", "teuer", "billig", "g\u00fcnstig",
			"\u0446\u0435\u043d\u0430", "\u0446\u0435\u043d\u0438",
			"\u0441\u0442\u0440\u0443\u0432\u0430" };

		Term t;
		for (size_t i = 0; num < MAX_TERMS && t.next(question, i); ) {
			bool about_price = false;
			for (Str const &s : price) about_price |= t.equals(s);
			wants_price |= about_price;

			bool skip = false;
			for (Str const &s : stop) skip |= t.equals(s);
			for (unsigned k = 0; k < num; k++) {
				bool same = terms[k].n == t.n;
				for (unsigned j = 0; same && j < t.n; j++) same = terms[k].c[j] == t.c[j];
				skip |= same;
			}
			if (!skip) { price_word[num] = about_price; terms[num++] = t; }
		}
	}

	/**
	 * Tolerate inflection ("price"/"prices") and compounds ("Dachdämmung")
	 */
	static bool match(Term const &term, Term const &word)
	{
		if (term.n > word.n) {
			/* the question may use the longer form */
			if (word.n < 4 || term.n - word.n > 2 || term.numeric()) return false;
			for (unsigned i = 0; i < word.n; i++) if (term.c[i] != word.c[i]) return false;
			return true;
		}
		auto at = [&] (unsigned pos) {
			for (unsigned i = 0; i < term.n; i++)
				if (term.c[i] != word.c[pos + i]) return false;
			return true;
		};
		if (term.n == word.n)  return at(0);
		if (term.numeric())    return false;
		if (term.n >= 4 && at(0)) return true;
		if (term.n >= 5)
			for (unsigned p = 1; p + term.n <= word.n; p++) if (at(p)) return true;
		return false;
	}

	/**
	 * Return bit mask of the terms that occur in 's'
	 */
	u32 matches(Str const &s) const
	{
		u32 mask = 0;
		Term w;
		for (size_t i = 0; w.next(s, i); )
			for (unsigned t = 0; t < num; t++)
				if (!(mask & (1u << t)) && match(terms[t], w)) mask |= 1u << t;
		return mask;
	}
};


struct W1::Fact_finder
{
	/**
	 * Call 'fn(Str)' for each sentence
	 */
	static void for_each_sentence(Str const &s, auto const &fn)
	{
		static constexpr Str abbreviations[] = {
			"ca", "dr", "prof", "st", "nr", "no", "mr", "mrs", "ms", "vs", "inkl", "zzgl",
			"bzw", "usw", "etc", "inc", "ltd", "co", "approx", "max", "min", "abs", "art",
			"jan", "feb", "mar", "apr", "jun", "jul", "aug", "sep", "sept", "oct", "okt",
			"nov", "dec", "dez", "str", "tel", "evtl", "ggf", "sog", "vgl", "fig",
			"\u043b\u0432", "\u0433", "\u0443\u043b", "\u0441\u0442" };

		size_t start = 0;
		for (size_t i = 0; i < s.n; i++) {
			u8 const c = s.at(i);

			/* ideographic full stop */
			bool const cjk = c == 0xe3 && s.at(i + 1) == 0x80 && s.at(i + 2) == 0x82;

			if (c != '.' && c != '!' && c != '?' && !cjk) continue;

			size_t end = i + (cjk ? 3 : 1);

			/* closing quotes and brackets belong to the sentence */
			for (;;) {
				u8 const e = s.at(end);
				if (e == '"' || e == '\'' || e == ')' || e == '.' || e == '!' || e == '?') end++;
				else if (e == 0xe2 && s.at(end + 1) == 0x80
				      && (s.at(end + 2) == 0x9c || s.at(end + 2) == 0x9d
				       || s.at(end + 2) == 0x99)) end += 3;
				else if (e == 0xc2 && s.at(end + 1) == 0xbb) end += 2;
				else break;
			}
			/* so do footnote marks like "[12]" */
			while (s.at(end) == '[') {
				size_t k = end + 1;
				while (k < s.n && s.at(k) != ']' && k - end < 12) k++;
				if (s.at(k) != ']') break;
				end = k + 1;
			}
			if (!cjk && end < s.n && s.at(end) != ' ') continue;

			if (c == '.' && end == i + 1 && end < s.n) {
				size_t w = i;
				while (w > start && (alpha(s.at(w - 1)) || digit(s.at(w - 1))
				                  || s.at(w - 1) >= 0x80)) w--;
				Str const word = s.sub(w, i - w);
				bool number = word.n > 0;
				for (size_t k = 0; k < word.n; k++) number &= digit(word.at(k));

				/* "3. Dezember", "z. B.", but "It costs 38. Then ..." */
				if (number && word.n <= 2) continue;
				if (word.n == 1 && alpha(word.at(0))) continue;
				bool abbreviation = false;
				for (Str const &a : abbreviations) abbreviation |= word.is(a);
				u8 const next = s.at(end + 1);
				if (abbreviation || (next >= 'a' && next <= 'z')) continue;
			}
			Str const sentence = s.sub(start, end - start).trimmed();
			if (sentence.n) fn(sentence);
			start = end;
			i = end - 1;
		}
		Str const rest = s.from(start).trimmed();
		if (rest.n) fn(rest);
	}

	struct Value { Str text { }; bool money = false; bool unit = false; };

	static bool _boundary(Str const &s, size_t i)
	{
		u8 const c = s.at(i);
		return !(alpha(c) || digit(c) || (c >= 0xc3 && c <= 0xdf));
	}

	static size_t _currency(Str const &s, size_t i)
	{
		static constexpr Str symbols[] = { "\u20ac", "$", "\u00a3", "\u00a5", "\u20b9", "US$" };
		static constexpr Str names[]   = { "EUR", "USD", "GBP", "CHF", "BGN", "JPY", "PLN",
			"CZK", "SEK", "NOK", "DKK", "Euro", "Euros", "dollars", "pounds",
			"\u043b\u0432.", "\u043b\u0432", "\u043b\u0435\u0432\u0430",
			"\u0435\u0432\u0440\u043e" };
		for (Str const &c : symbols) if (s.from(i).starts(c)) return c.n;
		for (Str const &c : names)
			if (s.from(i).starts(c) && _boundary(s, i + c.n)) return c.n;
		return 0;
	}

	static size_t _unit(Str const &s, size_t i)
	{
		static constexpr Str units[] = {
			"%", "\u2030", "\u00b0C", "\u00b0F", "\u00b0", "m\u00b2", "m\u00b3", "km\u00b2",
			"cm\u00b2", "km/h", "mph", "W/(m\u00b2K)", "W/(mK)", "W/mK", "kWh", "MWh", "GWh",
			"kW", "MW", "GW", "Wh", "mAh", "GB", "MB", "TB", "KB", "GiB", "MiB", "TiB", "KiB",
			"GHz", "MHz", "kHz", "Hz", "Gbit/s", "Mbit/s", "kg", "mg", "g", "t", "km", "cm",
			"mm", "nm", "\u00b5m", "m", "ml", "l", "kcal", "kJ", "V", "W", "A", "K", "dB", "Nm",
			"PS", "hp", "bar", "Pa", "ha", "sqm", "qm", "lbs", "lb", "oz", "ft", "inches",
			"inch", "miles", "percent", "Prozent", "Meter", "meters", "metres", "Kilometer",
			"kilometers", "Liter", "years", "year", "Jahre", "Jahren", "Jahr", "months",
			"Monate", "Monaten", "weeks", "Wochen", "days", "Tage", "Tagen", "hours", "Stunden",
			"minutes", "Minuten", "seconds", "Sekunden", "ms", "million", "Millionen",
			"billion", "Milliarden", "people", "Personen", "MP", "px",
			"\u043a\u0433", "\u043a\u043c", "\u0441\u043c", "\u043c\u043c", "\u043c\u00b2",
			"\u043c", "\u0433\u043e\u0434\u0438\u043d\u0438", "\u0447\u0430\u0441\u0430" };
		size_t best = 0;
		for (Str const &u : units) {
			/* upper and lower case make a difference for short units */
			if (u.n > best && s.sub(i, u.n) == u
			 && (!alpha(u.at(u.n - 1)) || _boundary(s, i + u.n))) best = u.n;
		}
		return best;
	}

	/**
	 * Find the quantity stated by 's'
	 *
	 * The result has a text only if it is unambiguous. If a sentence mentions
	 * several candidates, telling them apart is up to the reader.
	 */
	static Value find_value(Str const &s, bool wants_price)
	{
		Value    best;
		int      best_rank = 0;
		unsigned amounts = 0, numbers = 0;

		for (size_t i = 0; i < s.n; ) {

			if (!digit(s.at(i)) || (i && (alpha(s.at(i - 1)) || s.at(i - 1) >= 0xc3
			                           || digit(s.at(i - 1))))) {
				/* step over a number that is part of a name like "V10" */
				if (digit(s.at(i))) while (digit(s.at(i))) i++; else i++;
				continue;
			}
			size_t begin = i, end = i;
			while (digit(s.at(end))
			    || ((s.at(end) == '.' || s.at(end) == ',' || s.at(end) == '\'')
			        && digit(s.at(end + 1)))) end++;
			i = end;

			/* symbol in front of the number, "EUR 38" or "$ 38" */
			bool money = false;
			for (size_t back = 1; back <= 5 && back <= begin; back++) {
				size_t const l = _currency(s, begin - back);
				if (l && (l == back || (l + 1 == back && s.at(begin - 1) == ' '))
				 && (begin == back || _boundary(s, begin - back - 1))) {
					begin -= back; money = true; break;
				}
			}

			/* "38,-" */
			if (s.at(end) == ',' && s.at(end + 1) == '-') end += 2;

			auto gap = [&] (size_t at) { return at + (s.at(at) == ' '); };

			bool unit = false;

			/* range like "38 - 44 EUR" or "38 to 44 EUR" */
			static constexpr Str ranges[] = { " to ", " bis ", "-", " - ", "\u2013",
			                                  " \u2013 ", " \u0434\u043e " };
			for (Str const &r : ranges)
				if (s.from(end).starts(r)) {
					size_t k = end + r.n;
					k += _currency(s, k);
					size_t const num = k;
					while (digit(s.at(k)) || ((s.at(k) == '.' || s.at(k) == ',')
					                          && digit(s.at(k + 1)))) k++;
					if (k > num && (money || _currency(s, gap(k)) || _unit(s, gap(k)))) {
						end = k;
						break;
					}
				}

			static constexpr Str scale[] = { " million", " billion", " Mio.", " Mrd.",
			                                 " Millionen", " Milliarden" };
			for (Str const &m : scale)
				if (s.from(end).starts(m) && _boundary(s, end + m.n)) { end += m.n; break; }

			if (!money)
				if (size_t const l = _currency(s, gap(end))) { end = gap(end) + l; money = true; }
			if (!money)
				if (size_t const l = _unit(s, gap(end))) { end = gap(end) + l; unit = true; }

			if (money || unit) {
				/* "per m2", "/ month" */
				static constexpr Str per[] = { "/", " / ", " per ", " pro ", " je ", " a ",
				                               " \u0437\u0430 " };
				static constexpr Str base[] = { "m\u00b2", "m\u00b3", "qm", "sqm", "kg", "km",
					"kWh", "month", "Monat", "year", "Jahr", "day", "Tag", "hour", "Stunde",
					"night", "Nacht", "person", "Person", "piece", "St\u00fcck", "user", "h",
					"l", "m", "GB", "\u043c\u0435\u0441\u0435\u0446", "\u043c\u00b2" };
				for (Str const &p : per) {
					if (!s.from(end).starts(p)) continue;
					size_t l = 0;
					for (Str const &b : base)
						if (b.n > l && s.from(end + p.n).starts(b)
						 && _boundary(s, end + p.n + b.n)) l = b.n;
					if (l) { end += p.n + l; break; }
				}
			}
			/* neither footnotes nor years and other plain small numbers count */
			bool const footnote = begin && s.at(begin - 1) == '[';
			if (money) amounts++;
			if (!footnote && (money || unit || end - begin > 4)) numbers++;

			int const rank = money ? (wants_price ? 3 : 1) : unit ? 2 : 0;
			if (rank > best_rank) {
				best_rank = rank;
				best.text = s.sub(begin, end - begin);
				best.money = money;
				best.unit  = unit;
			}
			i = max(i, end);
		}
		if (wants_price && best.money ? amounts > 1 : numbers > 1)
			best.text = Str();
		return best;
	}

	static u32 _log2(u32 v) { u32 r = 0; while (v >>= 1) r++; return r; }

	/**
	 * Call 'fn(Str text, Block, index)' for each possible fact of the page
	 */
	static void _for_each_candidate(Page const &page, bool aside, auto const &fn)
	{
		for (u32 block = 0; block < page.num_blocks; block++) {
			Block const &b = page.blocks[block];
			if (b.content == aside || b.kind == Block::Kind::HEADING
			 || b.kind == Block::Kind::HEAD_ROW) continue;

			Str const s = page.text.str(b.text_begin, b.text_end);
			if (b.kind == Block::Kind::ROW) fn(s, b, block);
			else if (b.kind == Block::Kind::PRE) {
				/* program text has lines, not sentences */
				for (size_t i = 0, at = 0; i <= s.n; i++)
					if (i == s.n || s.at(i) == '\n') {
						Str const line = s.sub(at, i - at).trimmed();
						if (line.n) fn(line, b, block);
						at = i + 1;
					}
			}
			else for_each_sentence(s, [&] (Str const &sentence) { fn(sentence, b, block); });
		}
	}

	/* a fact must cover at least this part of the question */
	static constexpr u32 MIN_COVER = 45;

	/**
	 * Write the best facts to 'out', best first
	 *
	 * If the main content has no answer, the rest of the visible page is
	 * searched, e.g., a box with technical data.
	 *
	 * \return number of facts
	 */
	static u32 find(Page const &page, Query const &query, Fact *out, u32 max_facts)
	{
		/*
		 * "What is NumPy?" asks for the subject of the page. The page's own
		 * description answers that best, almost any sentence mentions the name.
		 */
		Field const &about = page.meta.description;
		if (query.num && max_facts && about.valid() && !query.wants_price
		 && query.matches(page.meta.title.text) == (1u << query.num) - 1) {
			out[0] = Fact { };
			out[0].text   = about.text;
			out[0].source = about.source;
			out[0].score  = out[0].cover = 100;
			out[0].matched = query.num;
			return 1;
		}

		u32 const n = _find(page, query, out, max_facts, false);
		return n ? n : _find(page, query, out, max_facts, true);
	}

	static u32 _find(Page const &page, Query const &query, Fact *out, u32 max_facts,
	                 bool const aside)
	{
		if (!query.num || !max_facts) return 0;

		auto heading = [&] (Block const &b) {
			if (!b.heading) return Str();
			Block const &h = page.blocks[b.heading - 1];
			return page.text.str(h.text_begin, h.text_end);
		};

		/* rare terms are more telling than common ones */
		u32 total = 0, count[Query::MAX_TERMS] { };
		_for_each_candidate(page, aside, [&] (Str const &s, Block const &, u32) {
			total++;
			u32 const mask = query.matches(s);
			for (unsigned t = 0; t < query.num; t++) count[t] += (mask >> t) & 1;
		});

		u32 const title_mask = query.matches(page.meta.title.text);

		auto weight = [&] (unsigned t) { return 10 + 5*_log2(1 + total/(1 + count[t])); };

		/*
		 * A term missing on the page weighs most. Without this, a page that knows
		 * nothing about the matter would answer by means of its common words.
		 */
		u32 all_weight = 0;
		for (unsigned t = 0; t < query.num; t++)
			if (!query.price_word[t]) all_weight += weight(t)*4;

		u32 n = 0, last_heading = 0, heading_mask = 0;
		_for_each_candidate(page, aside, [&] (Str const &s, Block const &b, u32 const index) {

			if (s.n > 1200) return;
			u32 const mask = query.matches(s);

			if (b.heading != last_heading) {
				last_heading = b.heading;
				heading_mask = query.matches(heading(b));
			}
			if (!mask && !(heading_mask && query.wants_price)) return;

			Fact f;
			f.text  = s;
			f.block = index;
			Value const v = find_value(s, query.wants_price);
			f.value = v.text;

			f.aside = aside;

			u32 covered = 0;
			for (unsigned t = 0; t < query.num; t++) {
				if (query.price_word[t]) continue;
				covered += ((mask         >> t) & 1) ? weight(t)*4
				         : ((heading_mask >> t) & 1) ? weight(t)*3
				         : ((title_mask   >> t) & 1) ? weight(t)*2 : 0;
			}
			f.cover = all_weight ? covered*100/all_weight : 100;
			if (f.cover < MIN_COVER) return;

			for (unsigned t = 0; t < query.num; t++) {
				if      ((mask         >> t) & 1) { f.score += weight(t)*4; f.matched++; }
				else if ((heading_mask >> t) & 1) { f.score += weight(t)*2; f.matched++; }
				else if ((title_mask   >> t) & 1)   f.score += weight(t);
			}
			if (query.wants_price) {
				if (v.money)   f.score += 80;
				else if (!mask) return;
			}
			else if (v.unit || v.money) f.score += 15;

			/* a bare word is no statement, a very long sentence says little */
			if (s.n < 20 && !v.unit && !v.money) f.score /= 2;
			if (s.n > 400)              f.score = f.score*3/4;

			for (u32 i = 0; i < n; i++) if (out[i].text == f.text) return;

			f.heading = heading(b);
			f.source  = b.source;

			/* column titles make a table row understandable */
			if (b.kind == Block::Kind::ROW)
				for (u32 i = index; i-- > 0 && index - i < 500; ) {
					Block const &h = page.blocks[i];
					if (h.kind == Block::Kind::HEAD_ROW) {
						f.columns = page.text.str(h.text_begin, h.text_end);
						break;
					}
					if (h.kind != Block::Kind::ROW) break;
				}

			/* insert sorted, earlier position wins if equal */
			u32 at = n;
			while (at && out[at - 1].score < f.score) at--;
			if (at == max_facts) return;
			if (n < max_facts) n++;
			for (u32 i = n - 1; i > at; i--) out[i] = out[i - 1];
			out[at] = f;
		});

		/* drop weak ones, which are noise next to a strong match */
		while (n && out[n - 1].score*3 < out[0].score) n--;
		return n;
	}
};

#endif /* _W1__FACTS_H_ */
