// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "breakpointswindow.h"

#include "debugger.h"
#include "debuggerview.h"

#include "pinesy.h"

#include <QActionGroup>
#include <QFrame>
#include <QMenu>
#include <QMenuBar>
#include <QVBoxLayout>

#include <iterator>

namespace Debugger {

namespace {

// Each kind of point, in MAME's order for the layout's bwtype: its view
// and its window title.
struct PointType
{
	int view;
	const char *title;
};

constexpr PointType POINT_TYPES[] = {
	{ PINESY_DEBUG_BREAKPOINTS, "Debug: All Breakpoints" },
	{ PINESY_DEBUG_WATCHPOINTS, "Debug: All Watchpoints" },
	{ PINESY_DEBUG_REGISTER_POINTS, "Debug: All Registerpoints" },
	{ PINESY_DEBUG_EXCEPTION_POINTS, "Debug: All Exceptionpoints" },
};

} // namespace

BreakpointsWindow::BreakpointsWindow(QWidget *parent)
{
	setWindowTitle(QStringLiteral("Debug: All Breakpoints"));
	placeBeside(parent, 800, 400);

	QFrame *mainWindowFrame = new QFrame(this);

	m_breakpointsView = new DebuggerView(PINESY_DEBUG_BREAKPOINTS, this);

	m_layout = new QVBoxLayout(mainWindowFrame);
	m_layout->setObjectName(QStringLiteral("vlayout"));
	m_layout->setSpacing(3);
	m_layout->setContentsMargins(2, 2, 2, 2);
	m_layout->addWidget(m_breakpointsView);

	setCentralWidget(mainWindowFrame);

	//
	// Menu bars
	//
	m_typeGroup = new QActionGroup(this);
	m_typeGroup->setObjectName(QStringLiteral("typegroup"));

	QAction *typeBreak = new QAction(QStringLiteral("Breakpoints"), this);
	typeBreak->setObjectName(QStringLiteral("typebreak"));
	typeBreak->setShortcut(QKeySequence(QStringLiteral("Ctrl+1")));

	QAction *typeWatch = new QAction(QStringLiteral("Watchpoints"), this);
	typeWatch->setObjectName(QStringLiteral("typewatch"));
	typeWatch->setShortcut(QKeySequence(QStringLiteral("Ctrl+2")));

	QAction *typeRegister = new QAction(QStringLiteral("Registerpoints"), this);
	typeRegister->setObjectName(QStringLiteral("typeregister"));
	typeRegister->setShortcut(QKeySequence(QStringLiteral("Ctrl+3")));

	QAction *typeException = new QAction(QStringLiteral("Exceptionpoints"), this);
	typeException->setObjectName(QStringLiteral("typeexception"));
	typeException->setShortcut(QKeySequence(QStringLiteral("Ctrl+4")));

	int type = 0;
	for (QAction *action : { typeBreak, typeWatch, typeRegister, typeException }) {
		action->setCheckable(true);
		action->setActionGroup(m_typeGroup);
		action->setData(type++);
	}
	typeBreak->setChecked(true);
	connect(m_typeGroup, &QActionGroup::triggered, this, &BreakpointsWindow::typeChanged);

	QMenu *optionsMenu = menuBar()->addMenu(QStringLiteral("&Options"));
	optionsMenu->addActions(m_typeGroup->actions());
}

BreakpointsWindow::~BreakpointsWindow()
{
}

void BreakpointsWindow::restoreConfiguration(const XmlNode &node)
{
	WindowQt::restoreConfiguration(node);

	const int type = node.number(QStringLiteral("bwtype")).value_or(-1);
	if ((0 <= type) && (m_typeGroup->actions().size() > type))
		m_typeGroup->actions()[type]->trigger();

	m_breakpointsView->restoreConfigurationFromNode(node);
}

void BreakpointsWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);
	for (int type = 0; type < int(std::size(POINT_TYPES)); type++) {
		if (m_breakpointsView->type() == POINT_TYPES[type].view)
			node.set(QStringLiteral("bwtype"), type);
	}

	m_breakpointsView->saveConfigurationToNode(node);
}

// A view of the new kind in place of the old one, as MAME's Qt debugger
// makes it.
void BreakpointsWindow::typeChanged(QAction *changedTo)
{
	const PointType &type = POINT_TYPES[changedTo->data().toInt()];
	delete m_breakpointsView;
	m_breakpointsView = new DebuggerView(type.view, this);
	setWindowTitle(QString::fromLatin1(type.title));
	m_layout->addWidget(m_breakpointsView);
}

} // namespace Debugger
