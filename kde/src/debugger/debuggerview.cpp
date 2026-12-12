// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "debuggerview.h"

#include "debugger.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QJsonArray>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>

namespace Debugger {

namespace {

// every view that holds an engine view
QList<DebuggerView *> s_views;

} // namespace

DebuggerView::DebuggerView(int type, QWidget *parent)
	: QAbstractScrollArea(parent)
	, m_type(type)
{
	// The font is set per view, so it does not change the menus' font.
	// "auto" gives Courier New, and no size 11 points, as in MAME's Qt
	// debugger.
	const QString name = text([](auto fn, void *context) { pinesy_debug_font(fn, context); });
	const double size = pinesy_debug_font(nullptr, nullptr);
	QFont font((name.isEmpty() || name == QLatin1String("auto")) ? QStringLiteral("Courier New") : name);
	font.setFixedPitch(true);
	font.setStyleHint(QFont::TypeWriter);
	font.setPointSizeF(size <= 0 ? 11 : size);
	setFont(font);
	setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);

	m_view = pinesy_debug_view_create(type, &DebuggerView::changed, this);
	s_views.append(this);

	connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &DebuggerView::verticalScrollSlot);
	connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, &DebuggerView::horizontalScrollSlot);
}

DebuggerView::~DebuggerView()
{
	s_views.removeAll(this);
	pinesy_debug_view_destroy(m_view);
}

void DebuggerView::detachAll()
{
	const QList<DebuggerView *> views = s_views;
	for (DebuggerView *view : views) {
		pinesy_debug_view_destroy(view->m_view);
		view->m_view = nullptr;
	}
	s_views.clear();
}

QStringList DebuggerView::sources(int *current) const
{
	int index = -1;
	const QJsonValue names = json([this, &index](auto fn, void *context) { index = pinesy_debug_view_sources(m_view, fn, context); });
	if (current)
		*current = index;
	QStringList result;
	for (const QJsonValue &name : names.toArray())
		result.append(name.toString());
	return result;
}

int DebuggerView::sourceIndex() const
{
	return m_view ? pinesy_debug_view_sources(m_view, nullptr, nullptr) : -1;
}

QString DebuggerView::expression() const
{
	return text([this](auto fn, void *context) { pinesy_debug_view_expression(m_view, fn, context); });
}

pinesy_debug_view_layout_t DebuggerView::layout() const
{
	pinesy_debug_view_layout_t result;
	pinesy_debug_view_layout(m_view, &result);
	return result;
}

double DebuggerView::fontWidth() const
{
	return fontMetrics().horizontalAdvance(QString(100, QLatin1Char('_'))) / 100.;
}

int DebuggerView::fontHeight() const
{
	return std::max(1, fontMetrics().lineSpacing());
}

void DebuggerView::paintEvent(QPaintEvent *)
{
	if (!m_view)
		return;

	// Tell the view how much room it has
	const double charWidth = fontWidth();
	const int charHeight = fontHeight();
	const int contentWidth = width() - verticalScrollBar()->width();
	const int lineWidth = contentWidth / charWidth;
	const bool fullWidth = lineWidth >= layout().total_columns;
	const int contentHeight = height() - (fullWidth ? 0 : horizontalScrollBar()->height());
	pinesy_debug_view_set_size(m_view, lineWidth, contentHeight / charHeight);

	// The scroll bars
	const unsigned char *viewdata = pinesy_debug_view_data(m_view);
	const pinesy_debug_view_layout_t shown = layout();
	horizontalScrollBar()->setRange(0, std::max(0, shown.total_columns - shown.columns));
	horizontalScrollBar()->setPageStep(lineWidth - 1);

	const int verticalScrollSize = std::max(0, shown.total_rows - shown.rows);
	const bool atEnd = verticalScrollBar()->value() == verticalScrollBar()->maximum();
	verticalScrollBar()->setRange(0, verticalScrollSize);
	verticalScrollBar()->setPageStep((contentHeight / charHeight) - 1);
	if (m_preferBottom && atEnd)
		verticalScrollBar()->setValue(verticalScrollSize);

	const QPalette palette = QApplication::palette();

	QPainter painter(viewport());
	painter.fillRect(0, 0, width(), height(), QBrush(palette.color(QPalette::Window)));
	painter.setBackgroundMode(Qt::OpaqueMode);
	painter.setBackground(palette.color(QPalette::Window));

	QBrush bgBrush;
	bgBrush.setStyle(Qt::SolidPattern);
	painter.setPen(QPen(palette.color(QPalette::WindowText)));

	if (!viewdata)
		return;

	// Each character is its byte, then its attributes (PINESY_DEBUG_*).
	for (int y = 0; y < shown.rows; y++, viewdata += shown.columns * 2) {
		int run = 1;
		for (int x = 0; x < shown.columns; x += run) {
			const unsigned char textAttr = viewdata[x * 2 + 1];

			QColor fgColor(palette.color(QPalette::WindowText));
			QColor bgColor(palette.color(QPalette::Window));

			if (textAttr & PINESY_DEBUG_VISITED)
				bgColor.setRgb(0xc6, 0xe2, 0xff);
			if (textAttr & PINESY_DEBUG_ANCILLARY)
				bgColor.setRgb(palette.color(QPalette::Base).rgb());
			if (textAttr & PINESY_DEBUG_SELECTED)
				bgColor.setRgb(0xcb, 0x4b, 0x16);
			if (textAttr & PINESY_DEBUG_CURRENT)
				bgColor.setRgb(palette.color(QPalette::Highlight).rgb());
			if ((textAttr & PINESY_DEBUG_SELECTED) && (textAttr & PINESY_DEBUG_CURRENT))
				bgColor.setRgb(palette.color(QPalette::Accent).rgb());
			if (textAttr & PINESY_DEBUG_CHANGED)
				fgColor.setRgb(0xff, 0x00, 0x00);
			if (textAttr & PINESY_DEBUG_INVALID)
				fgColor.setRgb(0x00, 0x00, 0xff);
			if (textAttr & PINESY_DEBUG_DISABLED) {
				fgColor.setRgb(
						(fgColor.red() + bgColor.red()) >> 1,
						(fgColor.green() + bgColor.green()) >> 1,
						(fgColor.blue() + bgColor.blue()) >> 1);
			}
			if (textAttr & PINESY_DEBUG_COMMENT)
				fgColor.setRgb(0x00, 0x80, 0x00);

			bgBrush.setColor(bgColor);
			painter.setBackground(bgBrush);
			painter.setPen(QPen(fgColor));

			// the view's text is Latin-1
			QString line(QChar(viewdata[x * 2]));
			for (run = 1; (x + run) < shown.columns; run++) {
				if (textAttr != viewdata[(x + run) * 2 + 1])
					break;
				line.append(QChar(viewdata[(x + run) * 2]));
			}

			// A character may not fill its whole cell, so the cell is
			// filled first.
			const double left = x * charWidth;
			const double runWidth = ((x + run) < shown.columns) ? (run * charWidth) : (contentWidth - left);
			painter.fillRect(QRectF(left, y * charHeight, runWidth, charHeight), bgBrush);

			if (((y + 1) == shown.rows) && (contentHeight > (shown.rows * charHeight))) {
				if (textAttr & PINESY_DEBUG_ANCILLARY)
					bgColor.setRgb(palette.color(QPalette::Base).rgb());
				else
					bgColor.setRgb(palette.color(QPalette::Window).rgb());
				bgBrush.setColor(bgColor);
				painter.fillRect(QRectF(left, shown.rows * charHeight, runWidth, contentHeight - (shown.rows * charHeight)), bgBrush);
			}

			// text is drawn from its baseline
			painter.drawText(QPointF(left, y * charHeight + (charHeight * 0.80)), line);
		}
	}
}

void DebuggerView::restoreConfigurationFromNode(const XmlNode &node)
{
	const pinesy_debug_view_layout_t current = layout();
	if (!current.cursor_supported)
		return;
	const XmlNode *const selection = node.child(QStringLiteral("selection"));
	if (!selection)
		return;
	pinesy_debug_view_set_cursor(m_view,
			selection->number(QStringLiteral("visible")).value_or(current.cursor_visible),
			selection->number(QStringLiteral("start_x")).value_or(current.cursor_column),
			selection->number(QStringLiteral("start_y")).value_or(current.cursor_row));
	refresh();
}

void DebuggerView::saveConfigurationToNode(XmlNode &node)
{
	const pinesy_debug_view_layout_t current = layout();
	if (!current.cursor_supported)
		return;
	XmlNode &selection = node.add(QStringLiteral("selection"));
	selection.set(QStringLiteral("visible"), current.cursor_visible);
	selection.set(QStringLiteral("start_x"), current.cursor_column);
	selection.set(QStringLiteral("start_y"), current.cursor_row);
}

void DebuggerView::keyPressEvent(QKeyEvent *event)
{
	if (!m_view)
		return QWidget::keyPressEvent(event);

	const bool ctrlDown = QApplication::keyboardModifiers().testFlag(Qt::ControlModifier);

	int keyPress = -1;
	switch (event->key()) {
	case Qt::Key_Up:
		keyPress = PINESY_DEBUG_KEY_UP;
		break;
	case Qt::Key_Down:
		keyPress = PINESY_DEBUG_KEY_DOWN;
		break;
	case Qt::Key_Left:
		keyPress = ctrlDown ? PINESY_DEBUG_KEY_CTRL_LEFT : PINESY_DEBUG_KEY_LEFT;
		break;
	case Qt::Key_Right:
		keyPress = ctrlDown ? PINESY_DEBUG_KEY_CTRL_RIGHT : PINESY_DEBUG_KEY_RIGHT;
		break;
	case Qt::Key_PageUp:
		keyPress = PINESY_DEBUG_KEY_PAGE_UP;
		break;
	case Qt::Key_PageDown:
		keyPress = PINESY_DEBUG_KEY_PAGE_DOWN;
		break;
	case Qt::Key_Home:
		keyPress = ctrlDown ? PINESY_DEBUG_KEY_CTRL_HOME : PINESY_DEBUG_KEY_HOME;
		break;
	case Qt::Key_End:
		keyPress = ctrlDown ? PINESY_DEBUG_KEY_CTRL_END : PINESY_DEBUG_KEY_END;
		break;
	case Qt::Key_0: case Qt::Key_1: case Qt::Key_2: case Qt::Key_3: case Qt::Key_4:
	case Qt::Key_5: case Qt::Key_6: case Qt::Key_7: case Qt::Key_8: case Qt::Key_9:
		keyPress = '0' + (event->key() - Qt::Key_0);
		break;
	case Qt::Key_A: case Qt::Key_B: case Qt::Key_C: case Qt::Key_D: case Qt::Key_E: case Qt::Key_F:
		keyPress = 'a' + (event->key() - Qt::Key_A);
		break;
	default:
		return QWidget::keyPressEvent(event);
	}

	const pinesy_debug_view_layout_t current = layout();
	pinesy_debug_view_set_cursor(m_view, 1, current.cursor_column, current.cursor_row);
	pinesy_debug_view_char(m_view, keyPress);

	// Catch the view up with the cursor
	verticalScrollBar()->setValue(layout().row);

	viewport()->update();
	update();
}

void DebuggerView::mousePressEvent(QMouseEvent *event)
{
	if (!m_view)
		return;

	const pinesy_debug_view_layout_t current = layout();
	const QPointF mousePosition = event->position();
	const int column = std::min(int(mousePosition.x() / fontWidth()), current.columns - 1);
	const int row = std::min(int(mousePosition.y() / fontHeight()), current.rows - 1);

	if (event->button() == Qt::LeftButton) {
		pinesy_debug_view_click(m_view, 0, column, row);
	} else if (event->button() == Qt::MiddleButton) {
		pinesy_debug_view_click(m_view, 2, column, row);
	} else if (event->button() == Qt::RightButton) {
		if (current.cursor_supported)
			pinesy_debug_view_set_cursor(m_view, 1, current.column + column, current.row + row);
	}

	viewport()->update();
	update();
}

void DebuggerView::contextMenuEvent(QContextMenuEvent *event)
{
	QMenu *const menu = new QMenu(this);
	menu->setAttribute(Qt::WA_DeleteOnClose);
	addItemsToContextMenu(menu);
	menu->popup(event->globalPos());
}

void DebuggerView::addItemsToContextMenu(QMenu *menu)
{
	QAction *const copyAct = new QAction(QStringLiteral("Copy Visible"), menu);
	QAction *const pasteAct = new QAction(QStringLiteral("Paste"), menu);
	const QMimeData *const clipboard = QApplication::clipboard()->mimeData();
	pasteAct->setEnabled(clipboard && clipboard->hasText());
	connect(copyAct, &QAction::triggered, this, &DebuggerView::copyVisibleSlot);
	connect(pasteAct, &QAction::triggered, this, &DebuggerView::pasteSlot);
	menu->addAction(copyAct);
	menu->addAction(pasteAct);
}

void DebuggerView::verticalScrollSlot(int value)
{
	pinesy_debug_view_set_position(m_view, horizontalScrollBar()->value(), value);
}

void DebuggerView::horizontalScrollSlot(int value)
{
	pinesy_debug_view_set_position(m_view, value, verticalScrollBar()->value());
}

void DebuggerView::copyVisibleSlot()
{
	const unsigned char *viewdata = pinesy_debug_view_data(m_view);
	if (!viewdata)
		return;
	const pinesy_debug_view_layout_t shown = layout();

	// a plain string, without the spaces at the end of each line
	QString copied;
	for (int row = 0; row < shown.rows; row++, viewdata += shown.columns * 2) {
		QString line;
		for (int column = 0; column < shown.columns; column++)
			line.append(QChar(viewdata[column * 2]));
		while (!line.isEmpty() && line.back().isSpace())
			line.chop(1);
		copied += line + QLatin1Char('\n');
	}
	QApplication::clipboard()->setText(copied);
}

void DebuggerView::pasteSlot()
{
	const QString pasted = QApplication::clipboard()->text();
	for (QChar ch : pasted) {
		if ((32 <= ch.unicode()) && (127 >= ch.unicode()))
			pinesy_debug_view_char(m_view, ch.unicode());
	}
	refresh();
}

void DebuggerView::refresh()
{
	if (!m_view)
		return;
	const pinesy_debug_view_layout_t current = layout();
	verticalScrollBar()->setValue(current.row);
	horizontalScrollBar()->setValue(current.column);
	viewport()->update();
	update();
	Q_EMIT updated();
}

void DebuggerView::changed(void *context)
{
	static_cast<DebuggerView *>(context)->refresh();
}

} // namespace Debugger
