// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The console: the processor dock with the registers, the dasm dock with
// the disassembly at the program counter, the console's output and the
// command line. Each dock is a QDockWidget, as in MAME's Qt debugger: a
// title bar with its name, a Float button and a Close button; Float, or a
// double click on the title bar, moves it into a window of its own and
// back. The docks are kept in the attributes Pinesy's other debuggers use
// (../../../engine/README.md, "Debugger windows").

#pragma once

#include "windowqt.h"

#include "pinesy.h"

#include <QRect>

class QActionGroup;
class QDockWidget;
class QLineEdit;

namespace Debugger {

class DebuggerView;

class MainWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 1;

	MainWindow();
	~MainWindow() override;

	// The views follow the CPU the debugger shows, and the title names
	// it.
	void setProcessor();

	void restoreConfiguration(const XmlNode &node) override;

protected:
	void saveConfigurationToNode(XmlNode &node) override;

	// The close button runs the machine and hides the debugger, which
	// comes back at the next stop.
	void closeEvent(QCloseEvent *event) override;

	// The command line's keys, and the docks' sizes and places.
	bool eventFilter(QObject *obj, QEvent *event) override;

	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private Q_SLOTS:
	void toggleBreakpointAtCursor();
	void enableBreakpointAtCursor();
	void runToCursor();
	void rightBarChanged(QAction *changedTo);

	void executeCommandSlot();
	void commandEditedSlot(const QString &text);

	void mountImage();
	void unmountImage();

	void dasmViewUpdated();

	// Close Window ends the run.
	void debugActClose() override;

private:
	// A dock, and what is kept of it: its docked size (the processor
	// dock's width, the dasm dock's height, in device-independent
	// pixels), kept while it is hidden or floating, and its floating
	// window's place and size.
	struct Dock
	{
		QDockWidget *widget = nullptr;
		QString name;
		Qt::Orientation orientation = Qt::Horizontal;
		int size = -1;
		// the kept size waits to be given to the dock, so the sizes the
		// layout gives it first are not kept
		bool sizePending = false;
		QSize floatSize;
		QPoint floatPosition;
		bool floatPositionKnown = false;
		// the kept place and size wait to be given to the floating window
		bool floatPending = false;
		// hidden with the console, and shown again with it
		bool hiddenWithConsole = false;
	};

	void createImagesMenu();
	void updateImagesMenu();
	void executeCommand(bool withClear);

	// The dasm view's cursor, when it is on a line of the CPU the
	// debugger shows.
	bool cursor(pinesy_debug_cursor_t &cursor) const;

	// A dock at its kept docked size, once the layout has placed it.
	void applyDockSize(Dock &dock);
	// A floating dock at its kept place and size, when it shows.
	void applyFloatGeometry(Dock &dock);
	void restoreDock(Dock &dock, const XmlNode &node);
	void saveDock(const Dock &dock, XmlNode &node) const;

	QLineEdit *m_inputEdit = nullptr;
	DebuggerView *m_consoleView = nullptr;
	DebuggerView *m_procView = nullptr;
	DebuggerView *m_dasmView = nullptr;
	Dock m_processorDock;
	Dock m_dasmDock;
	bool m_applyingSize = false;

	QAction *m_breakpointToggleAct = nullptr;
	QAction *m_breakpointEnableAct = nullptr;
	QAction *m_runToCursorAct = nullptr;
	QActionGroup *m_rightBarGroup = nullptr;
	QList<QMenu *> m_imageMenus;
	QList<QAction *> m_unmountActs;

	CommandHistory m_inputHistory;
	bool m_exiting = false;
};

} // namespace Debugger
