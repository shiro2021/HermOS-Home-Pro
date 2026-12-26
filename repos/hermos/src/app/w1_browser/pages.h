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
