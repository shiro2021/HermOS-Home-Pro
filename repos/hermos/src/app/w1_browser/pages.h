/*
 * \brief  Pages the W1 browser writes itself: start page and messages
 *
 * They are documents like the ones W1 delivers, so they are drawn the same way.
 */

#ifndef _W1_BROWSER__PAGES_H_
#define _W1_BROWSER__PAGES_H_

#include "page_view.h"

namespace W1b {

	struct Page_writer
	{
		Document &doc;

		void block(Kind k, char const *s, unsigned level = 0)
		{
			u32 const off = doc.add_text(s, slen(s));
			doc.add_block(k, level, off, off);
		}

		/* a block whose whole text is a link to 'url' */
		void link_block(Kind k, char const *s, char const *url)
		{
			u32 const off = doc.add_text(s, slen(s));
			doc.add_block(k, 0, off, off);
			u32 const t1 = doc.text_len;
			u32 const uoff = doc.add_text(url, slen(url));
			doc.add_link(off, t1, uoff);
		}

		void title(char const *s)
		{
			doc.title_off = doc.add_text(s, slen(s));
			doc.title_len = u32(slen(s));
		}
	};

	static inline void write_start_page(Document &doc)
	{
		Page_writer w { doc };
		w.title("Iris");
		w.block(HEADING, "Iris", 1);
		w.block(CAPTION, "The HermOS web browser, with the W1 engine");
		w.block(PARA, "Type a web address or search words into the bar above and press Enter.");
		w.block(PARA, "W1 shows the text of a page: headings, paragraphs, lists, tables, and links. "
		              "It loads no images, trackers, or advertisements. "
		              "Text that the page hides from people is removed.");
		w.block(PARA, "Pages that are empty without JavaScript get their scripts run in a cell of their "
		              "own. The cell has no network access: what its scripts load (GET requests, at most "
		              "40 per page) is downloaded for them by the window's downloader.");
		w.block(PARA, "Every page is downloaded by a component that only has the network, and read by "
		              "a W1 cell that only has that one page. The browser itself never sees the page, "
		              "only the text that W1 made of it.");
		w.block(HEADING, "Try", 2);
		w.link_block(ITEM, "Genode on Wikipedia", "https://en.wikipedia.org/wiki/Genode");
		w.link_block(ITEM, "genode.org", "https://genode.org/");
		w.link_block(ITEM, "Hacker News", "https://news.ycombinator.com/");
		w.link_block(ITEM, "BBC News", "https://www.bbc.com/news");
		w.link_block(ITEM, "example.com", "https://example.com/");
		w.block(HEADING, "Listen and watch", 2);
		w.link_block(ITEM, "Free films and music for Lira", "w1:free");
		w.block(HEADING, "Keys", 2);
		w.block(ROW, "Ctrl+L | Edit the address");
		w.block(ROW, "Alt+Left, Alt+Right | Back, forward");
		w.block(ROW, "F5 | Load again");
		w.block(ROW, "Up, Down, Page Up, Page Down, Space | Scroll");
		w.block(HEADING, "Limits", 2);
		w.block(PARA, "Logins, forms, POST requests, images, and video are not supported. "
		              "Search goes to DuckDuckGo (its page without scripts).");
		doc.finish();
	}

	/* works that may be shared; the credits are part of their licences. The addresses are checked by CI */
	static inline void write_free_page(Document &doc)
	{
		Page_writer w { doc };
		w.title("Free films and music");
		w.block(HEADING, "Free films and music", 1);
		w.block(PARA, "Click one, then Download. It lands in Videos or Music, and Lira plays it. "
		              "All of them may be copied and shared.");
		w.block(HEADING, "Film", 2);
		w.link_block(ITEM, "Big Buck Bunny (animated film, 10 minutes, 64 MB)",
		             "https://archive.org/download/BigBuckBunny_124/Content/big_buck_bunny_720p_surround.mp4");
		w.block(CAPTION, "(c) copyright 2008, Blender Foundation / www.bigbuckbunny.org, Creative Commons Attribution 3.0");
		w.block(HEADING, "Music", 2);
		w.link_block(ITEM, "Beethoven: Sonata No. 8 \"Path\xc3\xa9tique\", second movement (piano, 5 minutes, 7 MB)",
		             "https://commons.wikimedia.org/wiki/Special:FilePath/Beethoven,_Sonata_No._8_in_C_Minor_Pathetique,_Op._13_-_II._Adagio_cantabile.ogg");
		w.block(CAPTION, "Played by Paul Pitman, Musopen, CC0 (public domain)");
		w.link_block(ITEM, "Beethoven: Symphony No. 8, fourth movement (orchestra, 8 minutes, 9 MB)",
		             "https://commons.wikimedia.org/wiki/Special:FilePath/Ludwig_van_Beethoven_-_symphony_no._8_in_f_major,_op._93_-_iv._allegro_vivace.ogg");
		w.block(CAPTION, "Musopen, public domain");
		w.link_block(ITEM, "Start page", "w1:start");
		doc.finish();
	}

	/* a link that leads to a file, and its download. 'action' is a w1: link that only Iris' own pages may use */
	static inline void write_file_page(Document &doc, char const *heading, char const *name, char const *url,
	                                   char const *text, char const *action, char const *action_label)
	{
		Page_writer w { doc };
		w.title(heading);
		w.block(HEADING, heading, 1);
		if (name && *name) w.block(HEADING, name, 2);
		if (url  && *url)  w.block(CAPTION, url);
		if (text && *text) w.block(PARA, text);
		if (action) w.link_block(ITEM, action_label, action);
		w.link_block(ITEM, "Start page", "w1:start");
		doc.finish();
	}

	static inline void write_message_page(Document &doc, char const *heading, char const *text,
	                                      char const *url, bool offer_search_hint)
	{
		Page_writer w { doc };
		w.title(heading);
		w.block(HEADING, heading, 1);
		if (url && *url) w.block(CAPTION, url);
		if (text && *text) w.block(PARA, text);
		if (offer_search_hint)
			w.block(PARA, "Pages that need JavaScript can be opened in NetSurf from the dock "
			              "or the Agents panel.");
		w.link_block(ITEM, "Start page", "w1:start");
		doc.finish();
	}
}

#endif /* _W1_BROWSER__PAGES_H_ */
