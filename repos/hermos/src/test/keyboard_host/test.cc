#include <cstdio>
#include <hermos_keyboard/layout.h>
using namespace Hermos::Keyboard; using namespace Input;
static int bad = 0;
static void t(char const *l, Keycode k, Modifiers m, unsigned want, char const *what)
{
	unsigned const c = character(index_of(l), k, m);
	if (c != want) { bad++; printf("WRONG %s %s: %#x, expected %#x\n", l, what, c, want); }
}
int main()
{
	Modifiers const n { }, s { true, false, false }, g { false, true, false }, c { false, false, true }, cs { true, false, true };
	/* US as before the layouts */
	struct { Keycode k; char p, s; } const us[] = {
		{KEY_1,'1','!'},{KEY_2,'2','@'},{KEY_3,'3','#'},{KEY_4,'4','$'},{KEY_5,'5','%'},{KEY_6,'6','^'},{KEY_7,'7','&'},{KEY_8,'8','*'},{KEY_9,'9','('},{KEY_0,'0',')'},
		{KEY_MINUS,'-','_'},{KEY_EQUAL,'=','+'},{KEY_LEFTBRACE,'[','{'},{KEY_RIGHTBRACE,']','}'},{KEY_SEMICOLON,';',':'},{KEY_APOSTROPHE,'\'','"'},{KEY_GRAVE,'`','~'},
		{KEY_BACKSLASH,'\\','|'},{KEY_COMMA,',','<'},{KEY_DOT,'.','>'},{KEY_SLASH,'/','?'},{KEY_SPACE,' ',' '},{KEY_ENTER,'\n','\n'},{KEY_TAB,'\t','\t'},{KEY_BACKSPACE,'\b','\b'} };
	for (auto &u : us) { t("us", u.k, n, u.p, "plain"); t("us", u.k, s, u.s, "shift"); }
	Keycode const abc[] = { KEY_A,KEY_B,KEY_C,KEY_D,KEY_E,KEY_F,KEY_G,KEY_H,KEY_I,KEY_J,KEY_K,KEY_L,KEY_M,KEY_N,KEY_O,KEY_P,KEY_Q,KEY_R,KEY_S,KEY_T,KEY_U,KEY_V,KEY_W,KEY_X,KEY_Y,KEY_Z };
	for (int i = 0; i < 26; i++) { t("us", abc[i], n, 'a'+i, "letter"); t("us", abc[i], s, 'A'+i, "capital"); t("us", abc[i], c, 'A'+i, "caps"); t("us", abc[i], cs, 'a'+i, "caps+shift"); }
	/* French */
	t("fr", KEY_Q, n, 'a', "a"); t("fr", KEY_A, n, 'q', "q"); t("fr", KEY_W, n, 'z', "z"); t("fr", KEY_Z, n, 'w', "w"); t("fr", KEY_SEMICOLON, n, 'm', "m");
	t("fr", KEY_COMMA, s, '.', "dot"); t("fr", KEY_DOT, s, '/', "slash"); t("fr", KEY_DOT, n, ':', "colon"); t("fr", KEY_M, s, '?', "?"); t("fr", KEY_1, s, '1', "1"); t("fr", KEY_1, c, '&', "caps 1");
	t("fr", KEY_0, g, '@', "@"); t("fr", KEY_6, n, '-', "-"); t("fr", KEY_8, n, '_', "_"); t("fr", KEY_2, n, 0xe9, "e acute"); t("fr", KEY_ENTER, s, '\n', "enter"); t("fr", KEY_8, g, '\\', "backslash");
	/* German */
	t("de", KEY_Y, n, 'z', "z"); t("de", KEY_Z, n, 'y', "y"); t("de", KEY_MINUS, n, 0xdf, "sz"); t("de", KEY_MINUS, s, '?', "?"); t("de", KEY_7, s, '/', "/"); t("de", KEY_SLASH, n, '-', "-");
	t("de", KEY_Q, g, '@', "@"); t("de", KEY_DOT, n, '.', "dot"); t("de", KEY_DOT, s, ':', ":"); t("de", KEY_LEFTBRACE, c, 0xdc, "caps ue"); t("de", KEY_MINUS, g, '\\', "backslash"); t("de", KEY_RIGHTBRACE, g, '~', "~");
	/* every printable ASCII character can be typed on every layout */
	for (auto &l : layouts) for (unsigned ch = 0x20; ch < 0x7f; ch++) {
		bool ok = false;
		for (unsigned i = 0; i < l.count; i++) if (l.map[i].plain == ch || l.map[i].shift == ch || l.map[i].altgr == ch) ok = true;
		if (!ok) { bad++; printf("WRONG %s: '%c' cannot be typed\n", l.id, ch); }
	}
	t("xx", KEY_Q, n, 'q', "unknown layout is US");
	printf(bad ? "%d wrong\n" : "keyboard layouts: all right\n", bad); return bad != 0;
}
