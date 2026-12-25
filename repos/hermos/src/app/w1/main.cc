/*
 * \brief  Turn a web page into facts with evidence
 *
 * The component obtains the page as ROM module and delivers a report. It uses
 * neither network, file system, nor GUI. Whatever a malicious page manages to
 * do to the parser, it cannot get anywhere from here.
 */

#include <base/attached_ram_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <util/reconstructible.h>
#include <os/reporter.h>

#include <w1/facts.h>
#include <w1/sha256.h>

namespace Hermos_w1 { struct Main; }


struct Hermos_w1::Main
{
	using size_t = Genode::size_t;
	using Str    = W1::Str;
	using Range  = W1::Range;
	using Block  = W1::Block;
	using Page   = W1::Page;
	using Fact   = W1::Fact;

	static constexpr unsigned MAX_FACTS = 20;

	Genode::Env &_env;

	Genode::Attached_rom_dataspace _config { _env, "config" };
	Genode::Attached_rom_dataspace _rom    { _env, "page" };

	Genode::Constructible<Genode::Expanding_reporter> _reporter { };

	/* too large for the stack */
	Genode::Constructible<Page> _page { };
	Fact                        _facts[MAX_FACTS] { };

	Genode::Signal_handler<Main> _handler { _env.ep(), *this, &Main::_handle };

	/*
	 * Text of a web page always goes into quoted content, never into
	 * attributes. This way, it cannot be mistaken for the report's structure.
	 */
	static void _text(Genode::Generator &g, char const *type, Str const &s)
	{
		if (s.n)
			g.node(type, [&] { g.append_quoted(s.p, s.n); });
	}

	static void _attr(Genode::Generator &g, char const *name, Str const &s)
	{
		if (s.n) g.attribute(name, s.p, s.n);
	}

	static void _range(Genode::Generator &g, Range const &r)
	{
		g.attribute("from", (unsigned long)r.begin);
		g.attribute("to",   (unsigned long)r.end);
	}

	static void _field(Genode::Generator &g, char const *type,
	                   W1::Field const &f)
	{
		if (f.valid())
			g.node(type, [&] {
				_range(g, f.source);
				g.append_quoted(f.text.p, f.text.n);
			});
	}

	void _report(Genode::Node const &config, Str const &url, Str const &question,
	             Str const &html)
	{
		Page const &page = *_page;

		unsigned const max_facts =
			Genode::min(config.attribute_value("max_facts", 5u), MAX_FACTS);

		bool const content = config.attribute_value("content", false);
		bool const links   = config.attribute_value("links",   false);

		/* stop after this much text, a whole block is never cut */
		size_t const max_content = config.attribute_value("max_content", ~0ul);

		unsigned const num_facts = (page.state == W1::State::OK)
			? W1::Fact_finder::find(page, W1::Query(question),
			                                 _facts, max_facts) : 0;

		W1::Sha256 const hash(html);

		size_t size = 32*1024;
		for (unsigned i = 0; i < num_facts; i++)
			size += 2*(_facts[i].text.n + _facts[i].heading.n + _facts[i].columns.n);
		if (content)
			for (unsigned i = 0, n = 0; i < page.num_blocks && n < max_content; i++)
				if (page.blocks[i].content) {
					n    += unsigned(page.blocks[i].len());
					size += 2*page.blocks[i].len() + 128;
				}
		if (links)
			for (unsigned i = 0; i < page.num_links; i++)
				size += 2*(page.links[i].url.n
				         + page.links[i].text_end - page.links[i].text_begin) + 64;

		if (!_reporter.constructed())
			_reporter.construct(_env, "card", "card",
			                    Genode::Expanding_reporter::Initial_buffer_size { size });

		_reporter->generate([&] (Genode::Generator &g) {

			/* tells the reader of the card which request it belongs to */
			if (config.has_attribute("id"))
				g.attribute("id", config.attribute_value("id", 0ul));

			g.attribute("state",  W1::state_name(page.state));
			g.attribute("sha256", hash.hex);
			g.attribute("bytes",  (unsigned long)html.n);
			if (page.truncated)    g.attribute("truncated", true);
			if (page.hidden_bytes) g.attribute("hidden_bytes", (unsigned long)page.hidden_bytes);
			if (page.disguised)    g.attribute("disguised_chars", (unsigned long)page.disguised);

			_text(g, "url",      url);
			_text(g, "question", question);

			_field(g, "title",       page.meta.title);
			_field(g, "site",        page.meta.site);
			_field(g, "author",      page.meta.author);
			_field(g, "published",   page.meta.published);
			_field(g, "modified",    page.meta.modified);
			_field(g, "description", page.meta.description);
			_field(g, "canonical",   page.meta.canonical);
			_field(g, "price",       page.meta.price);
			_field(g, "currency",    page.meta.currency);

			for (unsigned i = 0; i < num_facts; i++) {
				Fact const &f = _facts[i];
				g.node("fact", [&] {
					g.attribute("score",   f.score);
					g.attribute("matched", f.matched);
					g.attribute("cover",   f.cover);
					if (f.aside) g.attribute("aside", true);
					_range(g, f.source);
					_text(g, "value",   f.value);
					_text(g, "text",    f.text);
					_text(g, "columns", f.columns);
					_text(g, "heading", f.heading);
				});
			}

			if (content)
				g.node("content", [&] {
					size_t written = 0;
					for (unsigned i = 0; i < page.num_blocks && written < max_content; i++) {
						Block const &b = page.blocks[i];
						if (!b.content) continue;
						written += b.len();
						g.node(Block::kind_name(b.kind), [&] {
							if (b.level) g.attribute("level", (unsigned)b.level);
							_range(g, b.source);
							/* position in the decoded text: links name theirs, so a reader can place them */
							g.attribute("t", (unsigned long)b.text_begin);
							Str const s = page.text.str(b.text_begin, b.text_end);
							g.append_quoted(s.p, s.n);
						});
					}
				});

			if (links)
				g.node("links", [&] {
					for (unsigned i = 0; i < page.num_links; i++) {
						W1::Link const &l = page.links[i];
						g.node("link", [&] {
							_attr(g, "url", l.url);
							g.attribute("t0", (unsigned long)l.text_begin);
							g.attribute("t1", (unsigned long)l.text_end);
							Str const s = page.text.str(l.text_begin, l.text_end);
							g.append_quoted(s.p, s.n);
						});
					}
				});
		});
	}

	void _handle()
	{
		_config.update();
		_rom.update();

		if (!_rom.valid()) return;

		/* a dataspace is a multiple of 4 KiB, padded with zeros */
		char const * const base = _rom.local_addr<char const>();
		size_t len = _rom.size();
		while (len && !base[len - 1]) len--;
		if (!len) return;

		Genode::Node const &config = _config.node();

		using Url      = Genode::String<2048>;
		using Question = Genode::String<1024>;
		using Charset  = Genode::String<32>;

		Url      const url      = config.attribute_value("url",      Url());
		Question const question = config.attribute_value("question", Question());
		Charset  const charset  = config.attribute_value("charset",  Charset());

		auto str = [] (auto const &s) {
			return Str(s.string(), s.length() ? s.length() - 1 : 0); };

		/*
		 * Limit the memory to the available quota. If it does not suffice, the
		 * engine tells so in its report.
		 */
		size_t const RESERVED = 512*1024;
		size_t       size     = Page::typical_memory(len);

		/*
		 * Genode 26.11 has no Pd_session::avail_ram() any more: ask for what the page
		 * typically needs and halve it until the quota grants it.
		 * Released at the end, nothing of a page outlives its report.
		 */
		Genode::Constructible<Genode::Attached_ram_dataspace> ram { };
		while (!ram.constructed()) {
			try { ram.construct(_env.ram(), _env.rm(), size); }
			catch (...) {
				if (size <= RESERVED/2) throw;
				size = Genode::max(size/2, size_t(RESERVED/2));
			}
		}

		W1::Arena arena { ram->local_addr<char>(), size };

		_page.construct();
		_page->parse(arena, { .html    = Str(base, len),
		                      .url     = str(url),
		                      .charset = str(charset),
		                      .rendered = config.attribute_value("rendered", false) });

		_report(config, str(url), str(question), Str(base, len));

		_page.destruct();
		for (Fact &f : _facts) f = Fact { };
	}

	Main(Genode::Env &env) : _env(env)
	{
		_config.sigh(_handler);
		_rom.sigh(_handler);
		_handle();
	}
};


Genode::size_t Component::stack_size() { return 64*1024*sizeof(long)/4; }


void Component::construct(Genode::Env &env) { static Hermos_w1::Main main(env); }
