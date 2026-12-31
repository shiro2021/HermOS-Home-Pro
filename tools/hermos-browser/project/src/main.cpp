/*
 * Silvi, the big browser of HermOS. The engine is Chromium (Qt WebEngine); everything around the page is HermOS's own.
 * Nothing is kept: no history, no cookies, no cache on the disk. HTTPS only, advertising and trackers blocked.
 * Fast: pages of tabs in the back stand still, and after a while they give their memory back.
 */
#include <QApplication>
#include <QCompleter>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPropertyAnimation>
#include <QShortcut>
#include <QStackedWidget>
#include <QStringListModel>
#include <QTimer>
#include <QVBoxLayout>
#include <cstdlib>
#include <QtWebEngineCore/QWebEngineCertificateError>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineCore/QWebEngineDownloadRequest>
#include <QtWebEngineCore/QWebEngineFindTextResult>
#include <QtWebEngineCore/QWebEngineFullScreenRequest>
#include <QtWebEngineCore/QWebEngineHistory>
#include <QtWebEngineCore/QWebEnginePage>
#include <QtWebEngineCore/QWebEngineProfile>
#include <QtWebEngineCore/QWebEngineSettings>
#include <QtWebEngineWidgets/QWebEngineView>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QtWebEngineCore/QWebEnginePermission>
#endif
#include "shield.h"
#include "smartbar.h"
#include "window.h"

using Ui::c;

namespace {

QByteArray read_all(QString const &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

struct Browser;

struct View : QWebEngineView
{
	Browser &b; QElapsedTimer away { }; QString wanted { };
	View(Browser &b) : b(b) { away.start(); }
	QWebEngineView *createWindow(QWebEnginePage::WebWindowType) override;
};

struct Browser : QWidget
{
	Shield            &shield;
	QWebEngineProfile &profile;
	Ui::Tabs           tabs { };
	Ui::Button back { Ui::BACK, "Back (Alt+Left)" }, forward { Ui::FORWARD, "Forward (Alt+Right)" }, reload { Ui::RELOAD, "Reload (Ctrl+R)" },
	           guard { Ui::SHIELD, "What was blocked on this page. Click: off and on" }, night { Ui::MOON, "Dark pages" }, more { Ui::MENU, "More" };
	Ui::Field          field { };
	QWidget            bar { }, find { };
	QLineEdit          find_text { };
	QLabel             find_count { }, note { };
	QStackedWidget     pages { };
	QTimer             note_off { }, tick { };
	QStringListModel   seen { };
	QList<QUrl>        closed { };
	bool               dark { false };
	int                counted { 0 };

	View *view(int i) const { return static_cast<View *>(pages.widget(i)); }
	View *now()       const { return view(tabs.now); }
	int   at(View *v) const { return pages.indexOf(v); }
	static bool empty(QUrl const &u) { return u.isEmpty() || u.scheme() == "about" || u.scheme() == "data" || u.scheme() == "qrc"; }

	void say(QString const &t) { note.setText(t); note.adjustSize(); note.move((width() - note.width()) / 2, height() - note.height() - 24); note.raise(); note.show(); note_off.start(3500); }

	void start(View *v)
	{
		v->wanted.clear(); v->setHtml(QString::fromUtf8(read_all(":/start.html")), QUrl("about:blank"));
	}

	/* the field and the buttons follow the page in front */
	void follow()
	{
		View *v = now(); if (!v) return;
		QUrl const u = v->url(); bool const e = empty(u), typed = field.hasFocus() && field.isModified();
		if (!typed) { QString t; if (!e) { t = u.toDisplayString(QUrl::RemoveUserInfo); if (t.startsWith("https://")) t = t.mid(8); if (t.endsWith('/') && t.count('/') == 1) t.chop(1); } field.setText(t); field.setCursorPosition(0); }
		field.sign = e ? Ui::SEARCH : u.scheme() == "https" ? Ui::LOCK : Ui::GLOBE; field.update();
		back.enable(v->history()->canGoBack()); forward.enable(v->history()->canGoForward());
		reload.show_as(tabs.list[size_t(tabs.now)].busy ? Ui::STOP : Ui::RELOAD);
		setWindowTitle(e ? "Silvi" : v->title());
	}

	void choose(int i)
	{
		if (i < 0 || i >= pages.count()) return;
		if (View *o = now()) o->away.restart();
		tabs.now = i; View *v = view(i); v->page()->setLifecycleState(QWebEnginePage::LifecycleState::Active); tabs.list[size_t(i)].asleep = false;
		pages.setCurrentIndex(i); field.setModified(false); field.at(0); field.clearFocus(); tabs.refresh(); follow();
		if (empty(v->url())) field.setFocus(); else v->setFocus();
	}

	View *open(QUrl const &u, bool front)
	{
		auto *v = new View(*this); auto *p = new QWebEnginePage(&profile, v); v->setPage(p); p->setBackgroundColor(c.back);
		QWebEngineSettings *s = v->settings();
		s->setAttribute(QWebEngineSettings::PluginsEnabled, false); s->setAttribute(QWebEngineSettings::PdfViewerEnabled, true);
		s->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true); s->setAttribute(QWebEngineSettings::DnsPrefetchEnabled, true);
		s->setAttribute(QWebEngineSettings::ScrollAnimatorEnabled, false); s->setAttribute(QWebEngineSettings::FocusOnNavigationEnabled, false);
		s->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false); s->setAttribute(QWebEngineSettings::LocalContentCanAccessFileUrls, false);
		s->setAttribute(QWebEngineSettings::JavascriptCanAccessClipboard, false);
		if (v->page()) shade(s);
		int const i = tabs.list.empty() ? 0 : tabs.now + 1; pages.insertWidget(i, v); tabs.list.insert(tabs.list.begin() + i, Ui::Tabs::Tab { });
		tabs.list[size_t(i)].title = "New tab"; if (!front && i <= tabs.now && pages.count() > 1) ++tabs.now;

		QObject::connect(v, &QWebEngineView::titleChanged, [this, v] (QString const &t) { tab(v).title = empty(v->url()) ? "New tab" : t; tabs.refresh(); if (v == now()) follow(); });
		QObject::connect(v, &QWebEngineView::iconChanged,  [this, v] (QIcon const &k) { tab(v).icon = empty(v->url()) ? QPixmap() : k.pixmap(16, 16); tabs.refresh(); });
		QObject::connect(v, &QWebEngineView::urlChanged,   [this, v] (QUrl const &) { if (v == now()) follow(); });
		QObject::connect(v, &QWebEngineView::loadStarted,  [this, v] { tab(v).busy = !empty(QUrl(v->wanted)) || !empty(v->url()); if (v == now()) { shield.blocked = 0; if (tab(v).busy) field.at(4); follow(); } tabs.refresh(); });
		QObject::connect(v, &QWebEngineView::loadProgress, [this, v] (int n) { if (v == now() && tab(v).busy) field.at(qBound(4, n, 99)); });
		QObject::connect(v, &QWebEngineView::loadFinished, [this, v] (bool ok) {
			tab(v).busy = false; tabs.refresh(); if (v == now()) { field.at(0); follow(); }
			if (!empty(v->url())) { QStringList l = seen.stringList(); QString const h = v->url().host().startsWith("www.") ? v->url().host().mid(4) : v->url().host(); if (ok && !h.isEmpty() && !l.contains(h)) { l.prepend(h); seen.setStringList(l.mid(0, 200)); } }
			if (!ok && !v->wanted.isEmpty()) say("This page could not be loaded.");
			v->wanted.clear(); });
		QObject::connect(p, &QWebEnginePage::linkHovered, [this] (QString const &) { });
		QObject::connect(p, &QWebEnginePage::windowCloseRequested, [this, v] { QMetaObject::invokeMethod(this, [this, v] { close(at(v)); }, Qt::QueuedConnection); });
		QObject::connect(p, &QWebEnginePage::fullScreenRequested, [this] (QWebEngineFullScreenRequest r) { r.accept(); tabs.setVisible(!r.toggleOn()); bar.setVisible(!r.toggleOn()); });
		QObject::connect(p, &QWebEnginePage::certificateError, [this] (QWebEngineCertificateError e) { e.rejectCertificate(); say("This site could not prove who it is, so it was not opened."); });
		QObject::connect(p, &QWebEnginePage::renderProcessTerminated, [this] (auto, int) { say("This page stopped. Reload starts it again."); });
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
		QObject::connect(p, &QWebEnginePage::permissionRequested, [this] (QWebEnginePermission q) { q.deny(); say(q.origin().host() + " wanted more than showing a page. Refused."); });
#endif
		if (empty(u)) start(v); else { v->wanted = u.toString(); v->load(u); }
		if (front || pages.count() == 1) choose(i); else tabs.refresh();
		return v;
	}
	Ui::Tabs::Tab &tab(View *v) { static Ui::Tabs::Tab none; int const i = at(v); return i < 0 ? none : tabs.list[size_t(i)]; }

	void close(int i)
	{
		if (i < 0 || i >= pages.count()) return;
		View *v = view(i); if (!empty(v->url())) closed.append(v->url());
		if (pages.count() == 1) { if (empty(v->url())) return; open(QUrl(), true); i = at(v); }
		int const next = i < tabs.now ? tabs.now - 1 : i > tabs.now ? tabs.now : qMin(i, pages.count() - 2);
		pages.removeWidget(v); tabs.list.erase(tabs.list.begin() + i); tabs.now = qBound(0, next, pages.count() - 1); v->deleteLater(); choose(tabs.now);
	}

	void go(QString const &text)
	{
		hermos::Target const t = hermos::resolve(text.toStdString()); View *v = now();
		if (t.kind == hermos::Kind::Nothing) return;
		if (t.kind == hermos::Kind::Refused) { say(QString::fromStdString(t.text)); return; }
		QUrl const u = QUrl::fromUserInput(QString::fromStdString(t.text)); v->wanted = u.toString(); field.setModified(false); v->load(u); v->setFocus();
	}

	void shade(QWebEngineSettings *s)
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
		s->setAttribute(QWebEngineSettings::ForceDarkMode, dark);
#else
		(void)s;
#endif
	}
	void zoom(qreal d) { View *v = now(); v->setZoomFactor(d == 0 ? 1.0 : qBound(0.3, v->zoomFactor() + d, 4.0)); say(QString("%1 %").arg(qRound(v->zoomFactor() * 100))); }
	void searching(bool on) { find.setVisible(on); if (on) { find.move(width() - find.width() - 18, tabs.height() + bar.height() + 10); find.raise(); find_text.setFocus(); find_text.selectAll(); } else { now()->findText(""); find_count.clear(); now()->setFocus(); } }

	void forget()
	{
		profile.clearHttpCache(); profile.cookieStore()->deleteAllCookies(); profile.clearAllVisitedLinks(); closed.clear(); seen.setStringList(home());
		View *v = open(QUrl(), true); for (int i = pages.count() - 1; i >= 0; --i) if (view(i) != v) { View *o = view(i); pages.removeWidget(o); tabs.list.erase(tabs.list.begin() + i); o->deleteLater(); }
		tabs.now = 0; choose(0); say("Everything of this session is forgotten.");
	}
	static QStringList home() { return { "wikipedia.org", "duckduckgo.com", "github.com", "openstreetmap.org", "archive.org", "youtube.com" }; }

	void menu()
	{
		QMenu m; m.setWindowFlags(m.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint); m.setFont(Ui::type(13));
		m.setStyleSheet("QMenu { background: #22252c; border: 1px solid #3a3f4a; padding: 6px; } QMenu::item { color: #eceef2; padding: 9px 34px 9px 16px; border-radius: 8px; } QMenu::item:selected { background: #3a3f4a; } QMenu::separator { height: 1px; background: #3a3f4a; margin: 6px 10px; }");
		m.addAction("New tab\tCtrl+T", this, [this] { open(QUrl(), true); }); if (!closed.isEmpty()) m.addAction("Open closed tab again\tCtrl+Shift+T", this, [this] { reopen(); });
		m.addSeparator(); m.addAction("Find on this page\tCtrl+F", this, [this] { searching(true); }); m.addAction("Larger\tCtrl++", this, [this] { zoom(.1); }); m.addAction("Smaller\tCtrl+-", this, [this] { zoom(-.1); }); m.addAction("Normal size\tCtrl+0", this, [this] { zoom(0); });
		m.addSeparator(); m.addAction("Forget everything", this, [this] { forget(); });
		QPoint const q = more.mapToGlobal(QPoint(more.width() - m.sizeHint().width(), more.height() + 6)); m.exec(q);
	}
	void reopen() { if (!closed.isEmpty()) open(closed.takeLast(), true); }

	void resizeEvent(QResizeEvent *) override { if (find.isVisible()) find.move(width() - find.width() - 18, tabs.height() + bar.height() + 10); }
	void paintEvent(QPaintEvent *) override { QPainter(this).fillRect(rect(), c.back); }

	Browser(Shield &shield, QWebEngineProfile &profile) : shield(shield), profile(profile)
	{
		auto *all = new QVBoxLayout(this); all->setContentsMargins(0, 0, 0, 0); all->setSpacing(0); all->addWidget(&tabs); all->addWidget(&bar); all->addWidget(&pages, 1);
		bar.setFixedHeight(52); bar.setAttribute(Qt::WA_StyledBackground); bar.setObjectName("bar"); bar.setStyleSheet("QWidget#bar { background: " + c.bar.name() + "; }");
		auto *row = new QHBoxLayout(&bar); row->setContentsMargins(10, 0, 10, 0); row->setSpacing(2);
		row->addWidget(&back); row->addWidget(&forward); row->addWidget(&reload); row->addSpacing(8); row->addWidget(&field, 1); row->addSpacing(8); row->addWidget(&guard);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
		row->addWidget(&night);
#endif
		row->addWidget(&more);
		seen.setStringList(home()); auto *q = new QCompleter(&seen, this); q->setCompletionMode(QCompleter::InlineCompletion); q->setCaseSensitivity(Qt::CaseInsensitive); field.setCompleter(q);

		find.setParent(this); find.setFixedSize(330, 46); find.setObjectName("find"); find.setAttribute(Qt::WA_StyledBackground);
		find.setStyleSheet("QWidget#find { background: #22252c; border: 1px solid #3a3f4a; border-radius: 14px; } QLineEdit { background: transparent; border: none; color: #eceef2; } QLabel { color: #9298a4; }");
		auto *fr = new QHBoxLayout(&find); fr->setContentsMargins(16, 0, 14, 0); find_text.setFont(Ui::type(14)); find_text.setPlaceholderText("Find on this page"); find_count.setFont(Ui::type(12)); fr->addWidget(&find_text, 1); fr->addWidget(&find_count); find.hide();
		auto look = [this] (QWebEnginePage::FindFlags f) { now()->findText(find_text.text(), f, [this] (QWebEngineFindTextResult const &r) { find_count.setText(find_text.text().isEmpty() ? QString() : QString("%1 of %2").arg(r.activeMatch()).arg(r.numberOfMatches())); }); };
		connect(&find_text, &QLineEdit::textChanged, [look] { look({ }); }); connect(&find_text, &QLineEdit::returnPressed, [look] { look({ }); });

		note.setParent(this); note.setFont(Ui::type(13)); note.setStyleSheet("QLabel { background: #22252c; color: #eceef2; border: 1px solid #3a3f4a; border-radius: 14px; padding: 11px 18px; }"); note.hide();
		note_off.setSingleShot(true); connect(&note_off, &QTimer::timeout, [this] { note.hide(); });

		tabs.choose = [this] (int i) { if (i != tabs.now) choose(i); }; tabs.close = [this] (int i) { close(i); }; tabs.add = [this] { open(QUrl(), true); };
		tabs.move = [this] (int a, int b) { QWidget *w = pages.widget(a); pages.removeWidget(w); pages.insertWidget(b, w); std::swap(tabs.list[size_t(a)], tabs.list[size_t(b)]); if (tabs.now == a) tabs.now = b; else if (tabs.now == b) tabs.now = a; pages.setCurrentIndex(tabs.now); tabs.refresh(); };
		back.click = [this] { now()->back(); }; forward.click = [this] { now()->forward(); }; reload.click = [this] { if (tab(now()).busy) now()->stop(); else now()->reload(); };
		more.click = [this] { menu(); }; guard.click = [this] { bool const on = !shield_on(); this->shield.enabled = on; guard.lit = on; guard.update(); say(on ? "Advertising and trackers are blocked." : "The shield is off."); now()->reload(); }; guard.lit = true;
		night.click = [this] { dark = !dark; night.lit = dark; night.update(); for (int i = 0; i < pages.count(); ++i) shade(view(i)->settings()); say(dark ? "Pages are dark now." : "Pages look the way they were made."); };
		connect(&field, &QLineEdit::returnPressed, [this] { go(field.text()); }); field.leave = [this] { field.setModified(false); follow(); now()->setFocus(); };
		connect(&profile, &QWebEngineProfile::downloadRequested, [this] (QWebEngineDownloadRequest *d) { d->cancel(); say("Downloads are not possible here yet. Iris can load files."); });

		auto key = [this] (char const *s, std::function<void()> f) { connect(new QShortcut(QKeySequence(s), this), &QShortcut::activated, this, std::move(f)); };
		key("Ctrl+T", [this] { open(QUrl(), true); }); key("Ctrl+W", [this] { close(tabs.now); }); key("Ctrl+Shift+T", [this] { reopen(); }); key("Ctrl+L", [this] { field.setFocus(); field.selectAll(); });
		key("Ctrl+Tab", [this] { choose((tabs.now + 1) % pages.count()); }); key("Ctrl+Shift+Tab", [this] { choose((tabs.now + pages.count() - 1) % pages.count()); });
		for (int i = 1; i < 9; ++i) key(qPrintable(QString("Ctrl+%1").arg(i)), [this, i] { choose(i - 1); });
		key("Ctrl+R", [this] { now()->reload(); }); key("F5", [this] { now()->reload(); }); key("Ctrl+F", [this] { searching(true); }); key("Escape", [this] { if (find.isVisible()) searching(false); else now()->stop(); });
		key("Alt+Left", [this] { now()->back(); }); key("Alt+Right", [this] { now()->forward(); }); key("Ctrl++", [this] { zoom(.1); }); key("Ctrl+=", [this] { zoom(.1); }); key("Ctrl+-", [this] { zoom(-.1); }); key("Ctrl+0", [this] { zoom(0); });

		/* tabs in the back: still after 20 seconds, out of the memory after 10 minutes */
		connect(&tick, &QTimer::timeout, [this] {
			if (counted != this->shield.blocked) { counted = this->shield.blocked; guard.say(counted ? QString::number(counted) : QString()); }
			for (int i = 0; i < pages.count(); ++i) if (i != tabs.now) { View *v = view(i); if (tabs.list[size_t(i)].busy || v->page()->recentlyAudible()) { v->away.restart(); continue; }
				auto const s = v->page()->lifecycleState(); if (v->away.elapsed() > 600000 && s != QWebEnginePage::LifecycleState::Discarded) { v->page()->setLifecycleState(QWebEnginePage::LifecycleState::Discarded); tabs.list[size_t(i)].asleep = true; tabs.refresh(); }
				else if (v->away.elapsed() > 20000 && s == QWebEnginePage::LifecycleState::Active) v->page()->setLifecycleState(QWebEnginePage::LifecycleState::Frozen); } });
		tick.start(500);
	}
	bool shield_on() const { return shield.enabled; }
};

QWebEngineView *View::createWindow(QWebEnginePage::WebWindowType t) { return b.open(QUrl("about:blank#"), t != QWebEnginePage::WebBrowserBackgroundTab); }

} /* namespace */

int main(int argc, char **argv)
{
	QApplication app(argc, argv); app.setApplicationName("Silvi"); app.setStyle("Fusion");
	for (char const *f : { ":/Inter-Regular.ttf", ":/Inter-Medium.ttf", "/Inter-Regular.ttf", "/Inter-Medium.ttf" }) if (QFile::exists(f)) QFontDatabase::addApplicationFont(f);
	app.setFont(Ui::type(13));

	QByteArray list = read_all("/blocklist.txt"); if (list.isEmpty()) list = read_all(":/blocklist.txt");
	Shield shield(Shield::parse_blocklist(list));
	QWebEngineProfile profile; profile.setHttpCacheType(QWebEngineProfile::MemoryHttpCache); profile.setPersistentCookiesPolicy(QWebEngineProfile::NoPersistentCookies); profile.setUrlRequestInterceptor(&shield);

	Browser w(shield, profile); w.resize(1280, 800);
	QStringList const a = app.arguments(); bool any = false;
	for (int i = 1; i < a.size(); ++i) if (!a[i].startsWith("-")) { hermos::Target const t = hermos::resolve(a[i].toStdString()); if (t.kind == hermos::Kind::Url || t.kind == hermos::Kind::Search) { w.open(QUrl(QString::fromStdString(t.text)), true); any = true; } }
	if (!any) w.open(QUrl(), true);
	w.show(); printf("hermos_browser: window is open\n"); fflush(stdout);
	QTimer shot; if (qEnvironmentVariableIsSet("HERMOS_SHOT")) { shot.start(qEnvironmentVariableIntValue("HERMOS_WAIT")); QObject::connect(&shot, &QTimer::timeout, [&] { w.grab().save(qEnvironmentVariable("HERMOS_SHOT")); app.quit(); }); }
	int const r = app.exec(); fflush(stdout); _Exit(r);   /* nothing is kept, so nothing needs to be put away */
}
