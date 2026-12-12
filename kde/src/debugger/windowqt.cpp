// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "windowqt.h"

#include "breakpointswindow.h"
#include "dasmwindow.h"
#include "debugger.h"
#include "debuggerview.h"
#include "deviceswindow.h"
#include "logwindow.h"
#include "memorywindow.h"

#include "pinesy.h"

#include <QCloseEvent>
#include <QMenu>
#include <QMenuBar>

namespace Debugger {

// Every debugger window is top-level, so it has no parent.
WindowQt::WindowQt()
	: QMainWindow(nullptr)
{
	setAttribute(Qt::WA_DeleteOnClose, true);
	add(this);

	// The Debug menu
	QAction *debugActOpenMemory = new QAction(QStringLiteral("New &Memory Window"), this);
	debugActOpenMemory->setShortcut(QKeySequence(QStringLiteral("Ctrl+M")));
	connect(debugActOpenMemory, &QAction::triggered, this, &WindowQt::debugActOpenMemory);

	QAction *debugActOpenDasm = new QAction(QStringLiteral("New &Disassembly Window"), this);
	debugActOpenDasm->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
	connect(debugActOpenDasm, &QAction::triggered, this, &WindowQt::debugActOpenDasm);

	QAction *debugActOpenLog = new QAction(QStringLiteral("New Error &Log Window"), this);
	debugActOpenLog->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
	connect(debugActOpenLog, &QAction::triggered, this, &WindowQt::debugActOpenLog);

	QAction *debugActOpenPoints = new QAction(QStringLiteral("New (&Break|Watch)points Window"), this);
	debugActOpenPoints->setShortcut(QKeySequence(QStringLiteral("Ctrl+B")));
	connect(debugActOpenPoints, &QAction::triggered, this, &WindowQt::debugActOpenPoints);

	QAction *debugActOpenDevices = new QAction(QStringLiteral("New D&evices Window"), this);
	connect(debugActOpenDevices, &QAction::triggered, this, &WindowQt::debugActOpenDevices);

	QAction *dbgActRun = new QAction(QStringLiteral("Run"), this);
	dbgActRun->setShortcut(Qt::Key_F5);
	connect(dbgActRun, &QAction::triggered, this, &WindowQt::debugActRun);

	QAction *dbgActRunAndHide = new QAction(QStringLiteral("Run And Hide Debugger"), this);
	dbgActRunAndHide->setShortcut(Qt::Key_F12);
	connect(dbgActRunAndHide, &QAction::triggered, this, &WindowQt::debugActRunAndHide);

	QAction *dbgActRunToNextCpu = new QAction(QStringLiteral("Run to Next CPU"), this);
	dbgActRunToNextCpu->setShortcut(Qt::Key_F6);
	connect(dbgActRunToNextCpu, &QAction::triggered, this, &WindowQt::debugActRunToNextCpu);

	QAction *dbgActRunNextInt = new QAction(QStringLiteral("Run to Next Interrupt on This CPU"), this);
	dbgActRunNextInt->setShortcut(Qt::Key_F7);
	connect(dbgActRunNextInt, &QAction::triggered, this, &WindowQt::debugActRunNextInt);

	QAction *dbgActRunNextVBlank = new QAction(QStringLiteral("Run to Next VBlank"), this);
	dbgActRunNextVBlank->setShortcut(Qt::Key_F8);
	connect(dbgActRunNextVBlank, &QAction::triggered, this, &WindowQt::debugActRunNextVBlank);

	QAction *dbgActStepInto = new QAction(QStringLiteral("Step Into"), this);
	dbgActStepInto->setShortcut(Qt::Key_F11);
	connect(dbgActStepInto, &QAction::triggered, this, &WindowQt::debugActStepInto);

	QAction *dbgActStepOver = new QAction(QStringLiteral("Step Over"), this);
	dbgActStepOver->setShortcut(Qt::Key_F10);
	connect(dbgActStepOver, &QAction::triggered, this, &WindowQt::debugActStepOver);

	QAction *dbgActStepOut = new QAction(QStringLiteral("Step Out"), this);
	dbgActStepOut->setShortcut(QKeySequence(QStringLiteral("Shift+F11")));
	connect(dbgActStepOut, &QAction::triggered, this, &WindowQt::debugActStepOut);

	// Break, which MAME's Qt debugger does not have: stops the running
	// machine, as in Pinesy's other debuggers. Ctrl+Break on a PC
	// keyboard is Ctrl+Pause, which X11 and Wayland give Qt as
	// Ctrl+Pause.
	QAction *dbgActBreak = new QAction(QStringLiteral("Break"), this);
	dbgActBreak->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Pause));
	connect(dbgActBreak, &QAction::triggered, this, &WindowQt::debugActBreak);

	QAction *dbgActSoftReset = new QAction(QStringLiteral("Soft Reset"), this);
	dbgActSoftReset->setShortcut(Qt::Key_F3);
	connect(dbgActSoftReset, &QAction::triggered, this, &WindowQt::debugActSoftReset);

	QAction *dbgActHardReset = new QAction(QStringLiteral("Hard Reset"), this);
	dbgActHardReset->setShortcut(QKeySequence(QStringLiteral("Shift+F3")));
	connect(dbgActHardReset, &QAction::triggered, this, &WindowQt::debugActHardReset);

	QAction *dbgActClose = new QAction(QStringLiteral("Close &Window"), this);
	dbgActClose->setShortcut(QKeySequence::Close);
	connect(dbgActClose, &QAction::triggered, this, &WindowQt::debugActClose);

	QAction *dbgActQuit = new QAction(QStringLiteral("&Quit"), this);
	dbgActQuit->setShortcut(QKeySequence::Quit);
	connect(dbgActQuit, &QAction::triggered, this, &WindowQt::debugActQuit);

	QMenu *debugMenu = menuBar()->addMenu(QStringLiteral("&Debug"));
	debugMenu->addAction(debugActOpenMemory);
	debugMenu->addAction(debugActOpenDasm);
	debugMenu->addAction(debugActOpenLog);
	debugMenu->addAction(debugActOpenPoints);
	debugMenu->addAction(debugActOpenDevices);
	debugMenu->addSeparator();
	debugMenu->addAction(dbgActRun);
	debugMenu->addAction(dbgActRunAndHide);
	debugMenu->addAction(dbgActRunToNextCpu);
	debugMenu->addAction(dbgActRunNextInt);
	debugMenu->addAction(dbgActRunNextVBlank);
	debugMenu->addSeparator();
	debugMenu->addAction(dbgActStepInto);
	debugMenu->addAction(dbgActStepOver);
	debugMenu->addAction(dbgActStepOut);
	debugMenu->addAction(dbgActBreak);
	debugMenu->addSeparator();
	debugMenu->addAction(dbgActSoftReset);
	debugMenu->addAction(dbgActHardReset);
	debugMenu->addSeparator();
	debugMenu->addAction(dbgActClose);
	debugMenu->addAction(dbgActQuit);
}

WindowQt::~WindowQt()
{
	remove(this);
}

void WindowQt::placeBeside(QWidget *parent, int width, int height)
{
	if (parent) {
		const QPoint parentPos = parent->pos();
		setGeometry(parentPos.x() + 100, parentPos.y() + 100, width, height);
	}
}

void WindowQt::refresh()
{
	const QList<DebuggerView *> views = findChildren<DebuggerView *>();
	for (DebuggerView *view : views)
		view->refresh();
}

void WindowQt::debugActOpenMemory()
{
	(new MemoryWindow(this))->show();
}

void WindowQt::debugActOpenDasm()
{
	(new DasmWindow(this))->show();
}

void WindowQt::debugActOpenLog()
{
	(new LogWindow(this))->show();
}

void WindowQt::debugActOpenPoints()
{
	(new BreakpointsWindow(this))->show();
}

void WindowQt::debugActOpenDevices()
{
	(new DevicesWindow(this))->show();
}

void WindowQt::debugActRun()
{
	command(QStringLiteral("go"));
}

void WindowQt::debugActRunAndHide()
{
	runAndHide();
}

void WindowQt::debugActRunToNextCpu()
{
	command(QStringLiteral("next"));
}

void WindowQt::debugActRunNextInt()
{
	command(QStringLiteral("gint"));
}

void WindowQt::debugActRunNextVBlank()
{
	command(QStringLiteral("gvblank"));
}

void WindowQt::debugActStepInto()
{
	command(QStringLiteral("step"));
}

void WindowQt::debugActStepOver()
{
	command(QStringLiteral("over"));
}

void WindowQt::debugActStepOut()
{
	command(QStringLiteral("out"));
}

void WindowQt::debugActBreak()
{
	pinesy_debug_break();
}

// a soft reset, then a step: the CPU stops at the start again
void WindowQt::debugActSoftReset()
{
	pinesy_reset(0);
	command(QStringLiteral("step"));
}

void WindowQt::debugActHardReset()
{
	pinesy_reset(1);
}

void WindowQt::debugActClose()
{
	close();
}

void WindowQt::debugActQuit()
{
	pinesy_request_exit();
}

void WindowQt::debuggerExit()
{
	// not called from Qt's event loop, so a close() would leave the
	// window to a deferred delete
	delete this;
}

// A closed window is deleted later; it leaves the debugger's windows at
// once, so a stop does not show it again.
void WindowQt::closeEvent(QCloseEvent *event)
{
	QMainWindow::closeEvent(event);
	if (event->isAccepted())
		remove(this);
}

void WindowQt::restoreConfiguration(const XmlNode &node)
{
	const QPoint p(geometry().topLeft());
	const QSize s(size());
	setGeometry(
			node.number(QStringLiteral("position_x")).value_or(p.x()),
			node.number(QStringLiteral("position_y")).value_or(p.y()),
			node.number(QStringLiteral("size_x")).value_or(s.width()),
			node.number(QStringLiteral("size_y")).value_or(s.height()));
}

void WindowQt::saveConfiguration(XmlNode &parent)
{
	saveConfigurationToNode(parent.add(QStringLiteral("window")));
}

void WindowQt::saveConfigurationToNode(XmlNode &node)
{
	node.set(QStringLiteral("position_x"), geometry().topLeft().x());
	node.set(QStringLiteral("position_y"), geometry().topLeft().y());
	node.set(QStringLiteral("size_x"), size().width());
	node.set(QStringLiteral("size_y"), size().height());
}

//------------------------------------------------------------
//  CommandHistory
//------------------------------------------------------------

void CommandHistory::add(const QString &entry)
{
	if (m_history.empty() || (m_history.front() != entry)) {
		while (m_history.size() >= CAPACITY)
			m_history.pop_back();
		m_history.push_front(entry);
	}
	m_position = 0;
}

const QString *CommandHistory::previous(const QString &current)
{
	if ((m_position + 1) < int(m_history.size())) {
		if (0 > m_position)
			m_current = std::make_unique<QString>(current);
		return &m_history[++m_position];
	}
	return nullptr;
}

const QString *CommandHistory::next(const QString &)
{
	if (0 < m_position)
		return &m_history[--m_position];
	if (!m_position && m_current && (m_history.front() != *m_current)) {
		--m_position;
		return m_current.get();
	}
	return nullptr;
}

void CommandHistory::edit()
{
	if (!m_position)
		--m_position;
}

void CommandHistory::reset()
{
	m_position = -1;
	m_current.reset();
}

void CommandHistory::clear()
{
	m_position = -1;
	m_current.reset();
	m_history.clear();
}

void CommandHistory::restoreConfigurationFromNode(const XmlNode &node)
{
	clear();
	const XmlNode *const history = node.child(QStringLiteral("history"));
	if (!history)
		return;
	for (const XmlNode &item : history->children) {
		if ((item.name != QLatin1String("item")) || item.text.isEmpty())
			continue;
		while (m_history.size() >= CAPACITY)
			m_history.pop_back();
		m_history.push_front(item.text);
	}
}

void CommandHistory::saveConfigurationToNode(XmlNode &node)
{
	XmlNode &history = node.add(QStringLiteral("history"));
	for (auto it = m_history.crbegin(); m_history.crend() != it; ++it)
		history.add(QStringLiteral("item"), *it);
}

} // namespace Debugger
