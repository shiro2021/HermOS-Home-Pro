/*
 * \brief  Keyboard layouts: which character a key types
 *
 * Keyboards report key positions, named after the US keyboard. The user picks the layout in the
 * installer or in System > Users, desktop_builder reports it, and event_to_input applies it for
 * the whole system.
 */

#ifndef _INCLUDE__HERMOS_KEYBOARD__LAYOUT_H_
#define _INCLUDE__HERMOS_KEYBOARD__LAYOUT_H_

#include <input/keycodes.h>
#include <util/string.h>

namespace Hermos::Keyboard {

	struct Key_map { Input::Keycode key; unsigned plain, shift, altgr; };

	#include <hermos_keyboard/tables.h>

	struct Layout { char const *id, *title; Key_map const *map; unsigned count; };

	static constexpr Layout layouts[] = {
		{ "us", "English (US, QWERTY)", us_map, sizeof(us_map)/sizeof(*us_map) },
		{ "fr", "French (AZERTY)",      fr_map, sizeof(fr_map)/sizeof(*fr_map) },
		{ "de", "German (QWERTZ)",      de_map, sizeof(de_map)/sizeof(*de_map) },
	};
	static constexpr unsigned num_layouts = sizeof(layouts)/sizeof(*layouts);

	/* index of the layout, US for an unknown name */
	static inline unsigned index_of(char const *id)
	{
		for (unsigned i = 0; i < num_layouts; i++)
			if (!Genode::strcmp(layouts[i].id, id)) return i;
		return 0;
	}

	static inline bool lower_letter(unsigned c)
	{ return (c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7); }

	struct Modifiers { bool shift, altgr, caps; };

	/* Unicode character typed by the key, or 0 */
	static inline unsigned character(unsigned layout, Input::Keycode key, Modifiers m)
	{
		Layout const &l = layouts[layout < num_layouts ? layout : 0];
		for (unsigned i = 0; i < l.count; i++) {
			Key_map const &k = l.map[i];
			if (k.key != key) continue;
			if (m.altgr && k.altgr) return k.altgr;
			if (m.caps && lower_letter(k.plain)) {      /* caps lock concerns letters only */
				if (m.shift) return k.plain;
				return k.plain - 0x20;
			}
			return m.shift ? k.shift : k.plain;
		}
		return 0;
	}
}

#endif /* _INCLUDE__HERMOS_KEYBOARD__LAYOUT_H_ */
