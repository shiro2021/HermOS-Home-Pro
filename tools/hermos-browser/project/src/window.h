/*
 * The window of the HermOS browser: tabs, one round field, a page. Everything is painted here, nothing comes
 * from a desktop theme. No Q_OBJECT anywhere: signals of Qt go to lambdas, our own calls are std::function.
 */
#pragma once
#include <functional>
#include <vector>
#include <QAbstractAnimation>
#include <QEnterEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <QWidget>

namespace Ui {

struct Colours
{
	QColor back   { 13, 14, 17 };      /* behind the tabs */
	QColor bar    { 24, 26, 31 };      /* the open tab and the bar are one surface */
	QColor field  { 35, 38, 45 };
	QColor over   { 48, 52, 61 };
	QColor text   { 236, 238, 242 };
	QColor quiet  { 146, 152, 164 };
	QColor accent { 255, 156, 48 };
	QColor safe   { 112, 214, 150 };
};
inline Colours c;

enum Icon { BACK, FORWARD, RELOAD, STOP, PLUS, CLOSE, SHIELD, MENU, LOCK, SEARCH, GLOBE, MOON, DOWNLOAD };

/* all symbols are lines on a 20 x 20 grid */
inline void icon(QPainter &p, Icon i, QRectF r, QColor col, qreal w = 1.7)
{
	p.save(); p.setRenderHint(QPainter::Antialiasing); p.translate(r.topLeft()); p.scale(r.width() / 20, r.height() / 20);
	p.setPen(QPen(col, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.setBrush(Qt::NoBrush);
	QPainterPath a;
	switch (i) {
	case BACK:    a.moveTo(12.2, 4.6); a.lineTo(6.8, 10); a.lineTo(12.2, 15.4); break;
	case FORWARD: a.moveTo(7.8, 4.6); a.lineTo(13.2, 10); a.lineTo(7.8, 15.4); break;
	case RELOAD:  a.arcMoveTo(4.4, 4.4, 11.2, 11.2, 40); a.arcTo(4.4, 4.4, 11.2, 11.2, 40, 295); a.moveTo(15.4, 3.4); a.lineTo(15.1, 7.2); a.lineTo(11.4, 6.7); break;
	case STOP: case CLOSE: a.moveTo(5.8, 5.8); a.lineTo(14.2, 14.2); a.moveTo(14.2, 5.8); a.lineTo(5.8, 14.2); break;
	case PLUS:    a.moveTo(10, 4.6); a.lineTo(10, 15.4); a.moveTo(4.6, 10); a.lineTo(15.4, 10); break;
	case SHIELD:  a.moveTo(10, 3); a.cubicTo(12, 4.6, 14, 5.2, 16, 5.2); a.cubicTo(16, 11, 14.4, 14.8, 10, 17); a.cubicTo(5.6, 14.8, 4, 11, 4, 5.2); a.cubicTo(6, 5.2, 8, 4.6, 10, 3); break;
	case MENU:    p.setBrush(col); p.setPen(Qt::NoPen); for (int k : { 4, 10, 16 }) p.drawEllipse(QPointF(10, k), 1.45, 1.45); break;
	case LOCK:    a.addRoundedRect(5, 9, 10, 7.4, 1.8, 1.8); a.moveTo(7, 9); a.lineTo(7, 7); a.arcTo(7, 4, 6, 6, 180, -180); a.lineTo(13, 9); break;
	case SEARCH:  a.addEllipse(QPointF(9, 9), 4.8, 4.8); a.moveTo(12.6, 12.6); a.lineTo(16, 16); break;
	case GLOBE:   a.addEllipse(QPointF(10, 10), 6.4, 6.4); a.addEllipse(QPointF(10, 10), 2.8, 6.4); a.moveTo(3.6, 10); a.lineTo(16.4, 10); break;
	case MOON:    a.moveTo(15.8, 12.2); a.arcTo(3.8, 3.4, 12.6, 12.6, -28, -230); a.cubicTo(7, 8.6, 10.6, 13.6, 15.8, 12.2); break;
	case DOWNLOAD:a.moveTo(10, 4); a.lineTo(10, 12); a.moveTo(6.6, 9); a.lineTo(10, 12.4); a.lineTo(13.4, 9); a.moveTo(4.8, 16); a.lineTo(15.2, 16); break;
	}
	p.drawPath(a); p.restore();
}

inline QFont type(int px, int weight = QFont::Normal) { QFont f("Inter"); f.setPixelSize(px); f.setWeight(QFont::Weight(weight)); return f; }

class Button : public QWidget
{
	public:
		std::function<void()> click { };
		Icon    what;
		QString label { };                       /* a small number beside the symbol */
		bool    on { true }, lit { false };

		Button(Icon i, QString const &tip, int width = 36) : what(i) { setFixedSize(width, 36); setToolTip(tip); setCursor(Qt::PointingHandCursor); }
		void enable(bool e) { if (on == e) return; on = e; setCursor(e ? Qt::PointingHandCursor : Qt::ArrowCursor); update(); }
		void show_as(Icon i) { if (what != i) { what = i; update(); } }
		void say(QString const &t) { if (label == t) return; label = t; setFixedWidth(t.isEmpty() ? 36 : 40 + QFontMetrics(type(12, QFont::Medium)).horizontalAdvance(t)); update(); }

	protected:
		bool _over { false }, _down { false };
		void enterEvent(QEnterEvent *) override { _over = true; update(); }
		void leaveEvent(QEvent *) override { _over = _down = false; update(); }
		void mousePressEvent(QMouseEvent *e) override { _down = e->button() == Qt::LeftButton; update(); }
		void mouseReleaseEvent(QMouseEvent *e) override { bool const hit = _down && on && rect().contains(e->pos()); _down = false; update(); if (hit && click) click(); }
		void paintEvent(QPaintEvent *) override
		{
			QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
			if (on && _over) { p.setPen(Qt::NoPen); p.setBrush(_down ? c.field : c.over); p.drawRoundedRect(rect(), 11, 11); }
			QColor col = lit ? c.accent : on ? c.text : c.over;
			icon(p, what, QRectF(8, 8, 20, 20), col);
			if (!label.isEmpty()) { p.setFont(type(12, QFont::Medium)); p.setPen(col); p.drawText(QRect(31, 0, width() - 31, height()), Qt::AlignVCenter | Qt::AlignLeft, label); }
		}
};

/* the row of tabs; it only draws and asks, the pages belong to the browser */
class Tabs : public QWidget
{
	public:
		struct Tab { QString title { }; QPixmap icon { }; bool busy { false }, asleep { false }; };
		std::vector<Tab> list { };
		int now { 0 };
		std::function<void(int)> choose { }, close { };
		std::function<void()>    add { };
		std::function<void(int, int)> move { };

		Tabs() { setFixedHeight(44); setMouseTracking(true); _spin.setStartValue(0); _spin.setEndValue(360); _spin.setDuration(900); _spin.setLoopCount(-1);
			QObject::connect(&_spin, &QVariantAnimation::valueChanged, this, [this] (QVariant const &) { update(); }); }
		void refresh() { bool busy = false; for (auto const &t : list) busy |= t.busy;
			if (busy && _spin.state() != QAbstractAnimation::Running) _spin.start();
			if (!busy) _spin.stop();
			update(); }

	private:
		QVariantAnimation _spin { };
		int _hover { -1 }, _drag { -1 }; bool _hover_x { false }, _hover_add { false };

		int _w() const { int const n = int(list.size()); return n ? qBound(64, (width() - 62) / n, 230) : 230; }
		QRect _r(int i) const { return QRect(10 + i * _w(), 7, _w() - 4, 37); }
		QRect _x(int i) const { QRect const r = _r(i); return QRect(r.right() - 27, r.top() + 7, 22, 22); }
		QRect _add() const { return QRect(12 + int(list.size()) * _w(), 9, 30, 30); }
		int _at(QPoint q) const { for (int i = 0; i < int(list.size()); ++i) if (_r(i).contains(q)) return i; return -1; }

	protected:
		void leaveEvent(QEvent *) override { _hover = -1; _hover_add = false; update(); }
		void mouseMoveEvent(QMouseEvent *e) override
		{
			int const h = _at(e->pos());
			if (_drag >= 0 && h >= 0 && h != _drag && move) { move(_drag, h); _drag = h; }
			_hover = h; _hover_x = h >= 0 && _x(h).contains(e->pos()); _hover_add = _add().contains(e->pos()); update();
		}
		void mousePressEvent(QMouseEvent *e) override
		{
			int const i = _at(e->pos());
			if (_add().contains(e->pos())) { if (add) add(); return; }
			if (i < 0) return;
			if (e->button() == Qt::MiddleButton || _x(i).contains(e->pos())) { if (close) close(i); return; }
			_drag = i; if (choose) choose(i);
		}
		void mouseReleaseEvent(QMouseEvent *) override { _drag = -1; }
		void mouseDoubleClickEvent(QMouseEvent *e) override { if (_at(e->pos()) < 0 && !_add().contains(e->pos()) && add) add(); }
		void paintEvent(QPaintEvent *) override
		{
			QPainter p(this); p.setRenderHint(QPainter::Antialiasing); p.fillRect(rect(), c.back);
			for (int i = 0; i < int(list.size()); ++i) {
				Tab const &t = list[size_t(i)]; QRect const r = _r(i); bool const open = i == now;
				if (open) {               /* grows out of the bar below */
					QPainterPath a; int const k = 12; a.moveTo(r.left() - k, r.bottom() + 1); a.quadTo(r.left(), r.bottom() + 1, r.left(), r.bottom() - k);
					a.lineTo(r.left(), r.top() + k); a.quadTo(r.left(), r.top(), r.left() + k, r.top()); a.lineTo(r.right() - k, r.top()); a.quadTo(r.right(), r.top(), r.right(), r.top() + k);
					a.lineTo(r.right(), r.bottom() - k); a.quadTo(r.right(), r.bottom() + 1, r.right() + k, r.bottom() + 1); a.closeSubpath(); p.fillPath(a, c.bar);
				} else {
					if (i == _hover) { p.setPen(Qt::NoPen); p.setBrush(QColor(255, 255, 255, 16)); p.drawRoundedRect(r.adjusted(2, 2, -2, -5), 10, 10); }
					else if (i + 1 != now && i + 1 < int(list.size())) { p.setPen(QPen(c.field, 1)); p.drawLine(r.right() + 1, r.top() + 11, r.right() + 1, r.bottom() - 11); }
				}
				QRectF const at(r.left() + 13, r.top() + 10, 16, 16);
				if (t.busy) { p.setPen(QPen(c.accent, 2, Qt::SolidLine, Qt::RoundCap)); p.setBrush(Qt::NoBrush); p.drawArc(at.adjusted(1, 1, -1, -1), -_spin.currentValue().toInt() * 16, 100 * 16); }
				else if (!t.icon.isNull()) { p.setOpacity(t.asleep ? .45 : 1); p.drawPixmap(at.toRect(), t.icon); p.setOpacity(1); }
				else icon(p, GLOBE, at.adjusted(-1, -1, 1, 1), c.quiet, 1.5);
				bool const x = open || i == _hover; int const right = x ? r.right() - 32 : r.right() - 10;
				QRect const tr(r.left() + 38, r.top(), right - r.left() - 38, r.height() - 1); p.setFont(type(13, open ? QFont::Medium : QFont::Normal));
				QLinearGradient g(tr.right() - 22, 0, tr.right(), 0); QColor const tc = open ? c.text : c.quiet, no(tc.red(), tc.green(), tc.blue(), 0); g.setColorAt(0, tc); g.setColorAt(1, no);
				bool const fits = QFontMetrics(p.font()).horizontalAdvance(t.title) <= tr.width();
				p.setPen(fits ? QPen(tc) : QPen(QBrush(g), 1)); p.save(); p.setClipRect(tr); p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, t.title); p.restore();
				if (x) { QRect const q = _x(i); if (i == _hover && _hover_x) { p.setPen(Qt::NoPen); p.setBrush(c.over); p.drawRoundedRect(q, 7, 7); } icon(p, CLOSE, QRectF(q).adjusted(2, 2, -2, -2), c.quiet, 1.6); }
			}
			QRect const q = _add(); if (_hover_add) { p.setPen(Qt::NoPen); p.setBrush(c.over); p.drawRoundedRect(q, 9, 9); } icon(p, PLUS, QRectF(q).adjusted(6, 6, -6, -6), c.quiet);
		}
};

/* the one field: address, search, and how far the page is */
class Field : public QLineEdit
{
	public:
		int  progress { 0 };                      /* 1..99: loading */
		Icon sign { SEARCH };
		std::function<void()> leave { };

		Field()
		{
			setFixedHeight(38); setFrame(false); setFont(type(14)); setTextMargins(40, 0, 14, 0); setAttribute(Qt::WA_StyledBackground, false);
			setPlaceholderText("Search or type an address"); setStyleSheet("QLineEdit { background: transparent; border: none; }");
			QPalette q = palette(); q.setColor(QPalette::Text, c.text); q.setColor(QPalette::PlaceholderText, c.quiet); q.setColor(QPalette::Highlight, QColor(255, 156, 48, 110)); q.setColor(QPalette::HighlightedText, Qt::white); setPalette(q);
		}
		void at(int p) { if (progress != p) { progress = p; update(); } }

	protected:
		void focusInEvent(QFocusEvent *e) override { QLineEdit::focusInEvent(e); QMetaObject::invokeMethod(this, [this] { selectAll(); }, Qt::QueuedConnection); update(); }
		void focusOutEvent(QFocusEvent *e) override { QLineEdit::focusOutEvent(e); update(); }
		void keyPressEvent(QKeyEvent *e) override { if (e->key() == Qt::Key_Escape) { if (leave) leave(); return; } QLineEdit::keyPressEvent(e); }
		void paintEvent(QPaintEvent *e) override
		{
			{
				QPainter p(this); p.setRenderHint(QPainter::Antialiasing); QRectF const r = QRectF(rect()).adjusted(1, 1, -1, -1); QPainterPath a; a.addRoundedRect(r, 18, 18);
				p.fillPath(a, hasFocus() ? c.back : c.field);
				if (progress > 0 && progress < 100) { p.setClipPath(a); QLinearGradient g(0, 0, r.width() * progress / 100, 0); g.setColorAt(0, QColor(255, 156, 48, 10)); g.setColorAt(1, QColor(255, 156, 48, 90));
					p.fillRect(QRectF(0, r.bottom() - 2, r.width() * progress / 100, 3), c.accent); p.fillRect(QRectF(0, 0, r.width() * progress / 100, height()), g); p.setClipping(false); }
				if (hasFocus()) { p.setPen(QPen(c.accent, 1.6)); p.setBrush(Qt::NoBrush); p.drawPath(a); }
				icon(p, sign, QRectF(13, 10, 18, 18), sign == LOCK ? c.safe : c.quiet, 1.6);
			}
			QLineEdit::paintEvent(e);
		}
};

} /* namespace Ui */
