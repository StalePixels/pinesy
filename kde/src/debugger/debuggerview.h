// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// One of MAME's debug views in a Qt widget, as MAME's Qt debugger draws
// it: the grid of characters the engine gives (pinesy_debug_view_data()),
// in MAME's debugger font (-debugger_font, -debugger_font_size), in the
// colours of the application's palette, with scroll bars over the whole
// view. Keys and clicks go to the view, and a right click opens its
// context menu.

#pragma once

#include "pinesy.h"

#include <QAbstractScrollArea>

class QMenu;

namespace Debugger {

struct XmlNode;

class DebuggerView : public QAbstractScrollArea
{
	Q_OBJECT

public:
	// type is one of PINESY_DEBUG_*.
	explicit DebuggerView(int type, QWidget *parent = nullptr);
	~DebuggerView() override;

	void setPreferBottom(bool preferBottom) { m_preferBottom = preferBottom; }
	pinesy_debug_view *view() const { return m_view; }
	int type() const { return m_type; }

	// The sources the view can show (CPUs, memory spaces), and the one
	// it shows, -1 for none.
	QStringList sources(int *current = nullptr) const;
	int sourceIndex() const;

	// The view's text, a disassembly's or memory view's expression.
	QString expression() const;

	// The view's layout, as the engine has it now.
	pinesy_debug_view_layout_t layout() const;

	// The cursor, kept as MAME's own debuggers keep it: <selection
	// visible start_x start_y>.
	virtual void restoreConfigurationFromNode(const XmlNode &node);
	virtual void saveConfigurationToNode(XmlNode &node);

	// The view changed: the scroll bars follow its place, and it is
	// drawn again.
	void refresh();

	// The machine has gone, with its views: every view that is left
	// lets go of its engine view, and shows nothing.
	static void detachAll();

Q_SIGNALS:
	void updated();

protected:
	void paintEvent(QPaintEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;

	virtual void addItemsToContextMenu(QMenu *menu);

private Q_SLOTS:
	void verticalScrollSlot(int value);
	void horizontalScrollSlot(int value);
	void copyVisibleSlot();
	void pasteSlot();

private:
	static void changed(void *context);

	double fontWidth() const;
	int fontHeight() const;

	pinesy_debug_view *m_view = nullptr;
	int m_type = 0;
	bool m_preferBottom = false;
};

} // namespace Debugger
