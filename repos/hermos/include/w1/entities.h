/*
 * \brief  Named character references (sorted by byte value)
 */

#ifndef _W1__ENTITIES_H_
#define _W1__ENTITIES_H_

#include <w1/base.h>

namespace W1 {

	struct Entity { char const *name; u16 cp; };

	static constexpr Entity entities[] = {
		{"AElig",0xc6}, {"Aacute",0xc1}, {"Acirc",0xc2}, {"Agrave",0xc0}, {"Aring",0xc5},
		{"Atilde",0xc3}, {"Auml",0xc4}, {"Ccedil",0xc7}, {"Dagger",0x2021},
		{"Delta",0x394}, {"ETH",0xd0}, {"Eacute",0xc9}, {"Ecirc",0xca}, {"Egrave",0xc8},
		{"Euml",0xcb}, {"Gamma",0x393}, {"Iacute",0xcd}, {"Icirc",0xce}, {"Igrave",0xcc},
		{"Iuml",0xcf}, {"Lambda",0x39b}, {"NewLine",0xa}, {"Ntilde",0xd1}, {"OElig",0x152},
		{"Oacute",0xd3}, {"Ocirc",0xd4}, {"Ograve",0xd2}, {"Omega",0x3a9}, {"Oslash",0xd8},
		{"Otilde",0xd5}, {"Ouml",0xd6}, {"Phi",0x3a6}, {"Pi",0x3a0}, {"Prime",0x2033},
		{"Scaron",0x160}, {"Sigma",0x3a3}, {"THORN",0xde}, {"Tab",0x9}, {"Theta",0x398},
		{"Uacute",0xda}, {"Ucirc",0xdb}, {"Ugrave",0xd9}, {"Uuml",0xdc}, {"Yacute",0xdd},
		{"Yuml",0x178}, {"aacute",0xe1}, {"acirc",0xe2}, {"acute",0xb4}, {"aelig",0xe6},
		{"agrave",0xe0}, {"alpha",0x3b1}, {"amp",0x26}, {"and",0x2227}, {"ang",0x2220},
		{"apos",0x27}, {"aring",0xe5}, {"ast",0x2a}, {"asymp",0x2248}, {"atilde",0xe3},
		{"auml",0xe4}, {"bdquo",0x201e}, {"beta",0x3b2}, {"brvbar",0xa6}, {"bsol",0x5c},
		{"bull",0x2022}, {"cap",0x2229}, {"ccedil",0xe7}, {"cedil",0xb8}, {"cent",0xa2},
		{"check",0x2713}, {"circ",0x2c6}, {"clubs",0x2663}, {"colon",0x3a}, {"comma",0x2c},
		{"commat",0x40}, {"copy",0xa9}, {"cross",0x2717}, {"cup",0x222a}, {"curren",0xa4},
		{"dagger",0x2020}, {"darr",0x2193}, {"dash",0x2010}, {"deg",0xb0}, {"delta",0x3b4},
		{"diams",0x2666}, {"divide",0xf7}, {"dollar",0x24}, {"eacute",0xe9},
		{"ecirc",0xea}, {"egrave",0xe8}, {"empty",0x2205}, {"emsp",0x2003},
		{"ensp",0x2002}, {"epsilon",0x3b5}, {"equals",0x3d}, {"equiv",0x2261},
		{"eth",0xf0}, {"euml",0xeb}, {"euro",0x20ac}, {"excl",0x21}, {"exist",0x2203},
		{"female",0x2640}, {"fnof",0x192}, {"forall",0x2200}, {"frac12",0xbd},
		{"frac14",0xbc}, {"frac34",0xbe}, {"frasl",0x2044}, {"gamma",0x3b3}, {"ge",0x2265},
		{"gt",0x3e}, {"hArr",0x21d4}, {"harr",0x2194}, {"hearts",0x2665},
		{"hellip",0x2026}, {"hyphen",0x2010}, {"iacute",0xed}, {"icirc",0xee},
		{"iexcl",0xa1}, {"igrave",0xec}, {"infin",0x221e}, {"int",0x222b}, {"iquest",0xbf},
		{"isin",0x2208}, {"iuml",0xef}, {"lambda",0x3bb}, {"laquo",0xab}, {"larr",0x2190},
		{"lbrack",0x5b}, {"lcub",0x7b}, {"ldquo",0x201c}, {"le",0x2264}, {"lowast",0x2217},
		{"lowbar",0x5f}, {"loz",0x25ca}, {"lpar",0x28}, {"lrm",0x200e}, {"lsaquo",0x2039},
		{"lsqb",0x5b}, {"lsquo",0x2018}, {"lt",0x3c}, {"macr",0xaf}, {"male",0x2642},
		{"mdash",0x2014}, {"micro",0xb5}, {"middot",0xb7}, {"minus",0x2212}, {"mu",0x3bc},
		{"nabla",0x2207}, {"nbsp",0xa0}, {"ndash",0x2013}, {"ne",0x2260}, {"ni",0x220b},
		{"not",0xac}, {"ntilde",0xf1}, {"num",0x23}, {"oacute",0xf3}, {"ocirc",0xf4},
		{"oelig",0x153}, {"ograve",0xf2}, {"oline",0x203e}, {"omega",0x3c9}, {"or",0x2228},
		{"ordf",0xaa}, {"ordm",0xba}, {"oslash",0xf8}, {"otilde",0xf5}, {"ouml",0xf6},
		{"para",0xb6}, {"part",0x2202}, {"percnt",0x25}, {"period",0x2e},
		{"permil",0x2030}, {"phi",0x3c6}, {"phone",0x260e}, {"pi",0x3c0}, {"plus",0x2b},
		{"plusmn",0xb1}, {"pound",0xa3}, {"prime",0x2032}, {"prod",0x220f},
		{"prop",0x221d}, {"quest",0x3f}, {"quot",0x22}, {"rArr",0x21d2}, {"radic",0x221a},
		{"raquo",0xbb}, {"rarr",0x2192}, {"rbrack",0x5d}, {"rcub",0x7d}, {"rdquo",0x201d},
		{"reg",0xae}, {"rho",0x3c1}, {"rlm",0x200f}, {"rpar",0x29}, {"rsaquo",0x203a},
		{"rsqb",0x5d}, {"rsquo",0x2019}, {"sbquo",0x201a}, {"scaron",0x161}, {"sect",0xa7},
		{"semi",0x3b}, {"shy",0xad}, {"sigma",0x3c3}, {"sol",0x2f}, {"spades",0x2660},
		{"star",0x2606}, {"starf",0x2605}, {"sub",0x2282}, {"sum",0x2211}, {"sup",0x2283},
		{"sup1",0xb9}, {"sup2",0xb2}, {"sup3",0xb3}, {"szlig",0xdf}, {"tau",0x3c4},
		{"theta",0x3b8}, {"thinsp",0x2009}, {"thorn",0xfe}, {"tilde",0x2dc},
		{"times",0xd7}, {"trade",0x2122}, {"uacute",0xfa}, {"uarr",0x2191}, {"ucirc",0xfb},
		{"ugrave",0xf9}, {"uml",0xa8}, {"uuml",0xfc}, {"verbar",0x7c}, {"vert",0x7c},
		{"yacute",0xfd}, {"yen",0xa5}, {"yuml",0xff}, {"zwj",0x200d}, {"zwnj",0x200c} };

	static inline u32 named_entity(Str const &name)
	{
		size_t lo = 0, hi = sizeof(entities)/sizeof(entities[0]);
		while (lo < hi) {
			size_t const mid = (lo + hi)/2;
			char const *e = entities[mid].name;
			int cmp = 0;
			size_t i = 0;
			for (; i < name.n && e[i] && !cmp; i++)
				cmp = int(name.at(i)) - int(u8(e[i]));
			if (!cmp) cmp = (i < name.n) ? 1 : e[i] ? -1 : 0;
			if (!cmp) return entities[mid].cp;
			if (cmp < 0) hi = mid; else lo = mid + 1;
		}
		return 0;
	}
}

#endif /* _W1__ENTITIES_H_ */
