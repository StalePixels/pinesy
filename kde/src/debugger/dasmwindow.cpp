// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "dasmwindow.h"

#include "debugger.h"
#include "debuggerview.h"

#include "pinesy.h"

#include <QActionGroup>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QVBoxLayout>

namespace Debugger {

DasmWindow::DasmWindow(QWidget *parent)
{
	setWindowTitle(QStringLiteral("Debug: Disassembly View"));
	placeBeside(parent, 800, 400);

	//
	// The main frame and its input and log widgets
	//
	QFrame *mainWindowFrame = new QFrame(this);

	// The top frame & groupbox that contains the input widgets
	QFrame *topSubFrame = new QFrame(mainWindowFrame);

	// The input edit
	m_inputEdit = new QLineEdit(topSubFrame);
	connect(m_inputEdit, &QLineEdit::returnPressed, this, &DasmWindow::expressionSubmitted);
	connect(m_inputEdit, &QLineEdit::textEdited, this, &DasmWindow::expressionEdited);
	m_inputEdit->installEventFilter(this);

	// The cpu combo box
	m_cpuComboBox = new QComboBox(topSubFrame);
	m_cpuComboBox->setObjectName(QStringLiteral("cpu"));
	m_cpuComboBox->setMinimumWidth(300);
	connect(m_cpuComboBox, &QComboBox::currentIndexChanged, this, &DasmWindow::cpuChanged);

	// The main disasm window
	m_dasmView = new DebuggerView(PINESY_DEBUG_DISASSEMBLY, this);

	// a recompute of the disassembly region
	pinesy_debug_view_set_expression(m_dasmView->view(), "curpc");

	// The combo box, at the CPU the debugger shows
	populateComboBox();
	setToCurrentCpu();

	// Layout
	QHBoxLayout *subLayout = new QHBoxLayout(topSubFrame);
	subLayout->addWidget(m_inputEdit);
	subLayout->addWidget(m_cpuComboBox);
	subLayout->setSpacing(3);
	subLayout->setContentsMargins(2, 2, 2, 2);

	QVBoxLayout *vLayout = new QVBoxLayout(mainWindowFrame);
	vLayout->setSpacing(3);
	vLayout->setContentsMargins(2, 2, 2, 2);
	vLayout->addWidget(topSubFrame);
	vLayout->addWidget(m_dasmView);

	setCentralWidget(mainWindowFrame);

	//
	// Menu bars
	//
	m_breakpointToggleAct = new QAction(QStringLiteral("Toggle Breakpoint at Cursor"), this);
	m_breakpointEnableAct = new QAction(QStringLiteral("Disable Breakpoint at Cursor"), this);
	m_runToCursorAct = new QAction(QStringLiteral("Run to Cursor"), this);
	m_breakpointToggleAct->setShortcut(Qt::Key_F9);
	m_breakpointEnableAct->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F9));
	m_runToCursorAct->setShortcut(Qt::Key_F4);
	connect(m_breakpointToggleAct, &QAction::triggered, this, &DasmWindow::toggleBreakpointAtCursor);
	connect(m_breakpointEnableAct, &QAction::triggered, this, &DasmWindow::enableBreakpointAtCursor);
	connect(m_runToCursorAct, &QAction::triggered, this, &DasmWindow::runToCursor);

	// Right bar options, MAME's disasm_right_column
	m_rightBarGroup = new QActionGroup(this);
	m_rightBarGroup->setObjectName(QStringLiteral("rightbargroup"));
	QAction *rightActRaw = new QAction(QStringLiteral("Raw Opcodes"), this);
	QAction *rightActEncrypted = new QAction(QStringLiteral("Encrypted Opcodes"), this);
	QAction *rightActComments = new QAction(QStringLiteral("Comments"), this);
	rightActRaw->setData(1);
	rightActEncrypted->setData(2);
	rightActComments->setData(3);
	for (QAction *action : { rightActRaw, rightActEncrypted, rightActComments }) {
		action->setCheckable(true);
		action->setActionGroup(m_rightBarGroup);
	}
	rightActRaw->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
	rightActEncrypted->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));
	rightActComments->setShortcut(QKeySequence(QStringLiteral("Ctrl+N")));
	rightActRaw->setChecked(true);
	connect(m_rightBarGroup, &QActionGroup::triggered, this, &DasmWindow::rightBarChanged);

	QMenu *optionsMenu = menuBar()->addMenu(QStringLiteral("&Options"));
	optionsMenu->addAction(m_breakpointToggleAct);
	optionsMenu->addAction(m_breakpointEnableAct);
	optionsMenu->addAction(m_runToCursorAct);
	optionsMenu->addSeparator();
	optionsMenu->addActions(m_rightBarGroup->actions());

	// the breakpoint items follow the view's cursor, from now on
	connect(m_dasmView, &DebuggerView::updated, this, &DasmWindow::dasmViewUpdated);
	dasmViewUpdated();
}

DasmWindow::~DasmWindow()
{
}

// A new disassembly window from this one shows the same CPU and address.
void DasmWindow::debugActOpenDasm()
{
	DasmWindow *foo = new DasmWindow(this);
	foo->m_cpuComboBox->setCurrentIndex(m_dasmView->sourceIndex());
	foo->m_inputEdit->setText(m_dasmView->expression());
	foo->expressionSubmitted();
	foo->show();
}

void DasmWindow::restoreConfiguration(const XmlNode &node)
{
	WindowQt::restoreConfiguration(node);

	const int cpu = node.number(QStringLiteral("cpu")).value_or(m_dasmView->sourceIndex());
	if ((0 <= cpu) && (m_cpuComboBox->count() > cpu))
		m_cpuComboBox->setCurrentIndex(cpu);

	const int rightbar = node.number(QStringLiteral("rightbar")).value_or(-1);
	for (QAction *action : m_rightBarGroup->actions()) {
		if (action->data().toInt() == rightbar) {
			action->trigger();
			break;
		}
	}

	if (const XmlNode *const expression = node.child(QStringLiteral("expression"))) {
		m_inputEdit->setText(expression->text);
		expressionSubmitted();
	}

	m_dasmView->restoreConfigurationFromNode(node);
	m_inputHistory.restoreConfigurationFromNode(node);
}

void DasmWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);
	node.set(QStringLiteral("cpu"), m_dasmView->sourceIndex());
	node.set(QStringLiteral("rightbar"), m_rightBarGroup->checkedAction() ? m_rightBarGroup->checkedAction()->data().toInt() : 1);
	node.add(QStringLiteral("expression"), m_dasmView->expression());

	m_dasmView->saveConfigurationToNode(node);
	m_inputHistory.saveConfigurationToNode(node);
}

bool DasmWindow::eventFilter(QObject *obj, QEvent *event)
{
	if (event->type() != QEvent::KeyPress)
		return WindowQt::eventFilter(obj, event);

	const QKeyEvent &keyEvent = *static_cast<QKeyEvent *>(event);
	if (keyEvent.key() == Qt::Key_Escape) {
		m_inputEdit->setText(m_dasmView->expression());
		m_inputEdit->selectAll();
		m_inputHistory.reset();
		return true;
	} else if (keyEvent.key() == Qt::Key_Up) {
		const QString *const hist = m_inputHistory.previous(m_inputEdit->text());
		if (hist) {
			m_inputEdit->setText(*hist);
			m_inputEdit->setSelection(hist->size(), 0);
		}
		return true;
	} else if (keyEvent.key() == Qt::Key_Down) {
		const QString *const hist = m_inputHistory.next(m_inputEdit->text());
		if (hist) {
			m_inputEdit->setText(*hist);
			m_inputEdit->setSelection(hist->size(), 0);
		}
		return true;
	}
	return WindowQt::eventFilter(obj, event);
}

void DasmWindow::cpuChanged(int index)
{
	if (pinesy_debug_view_set_source(m_dasmView->view(), index))
		m_dasmView->refresh();
}

void DasmWindow::expressionSubmitted()
{
	const QString expression = m_inputEdit->text();
	pinesy_debug_view_set_expression(m_dasmView->view(), expression.toUtf8().constData());
	m_dasmView->refresh();
	m_inputEdit->selectAll();

	if (!expression.isEmpty())
		m_inputHistory.add(expression);
}

void DasmWindow::expressionEdited(const QString &)
{
	m_inputHistory.edit();
}

// The breakpoint at the cursor, on this view's CPU
void DasmWindow::toggleBreakpointAtCursor()
{
	if (pinesy_debug_view_toggle_breakpoint(m_dasmView->view()))
		refreshAll();
}

void DasmWindow::enableBreakpointAtCursor()
{
	if (pinesy_debug_view_enable_breakpoint(m_dasmView->view()))
		refreshAll();
}

void DasmWindow::runToCursor()
{
	if (pinesy_debug_view_run_to_cursor(m_dasmView->view()))
		refreshAll();
}

void DasmWindow::rightBarChanged(QAction *changedTo)
{
	pinesy_debug_view_set_disassembly(m_dasmView->view(), changedTo->data().toInt());
	m_dasmView->refresh();
}

void DasmWindow::dasmViewUpdated()
{
	pinesy_debug_cursor_t at;
	const bool haveCursor = pinesy_debug_view_cursor(m_dasmView->view(), &at) && at.visible;
	const bool haveBreakpoint = haveCursor && (at.breakpoint >= 0);
	const bool breakpointEnabled = haveBreakpoint && at.breakpoint_enabled;

	m_breakpointToggleAct->setText(haveBreakpoint ? QStringLiteral("Clear Breakpoint at Cursor")
			: haveCursor ? QStringLiteral("Set Breakpoint at Cursor")
			: QStringLiteral("Toggle Breakpoint at Cursor"));
	m_breakpointEnableAct->setText((!haveBreakpoint || breakpointEnabled) ? QStringLiteral("Disable Breakpoint at Cursor")
			: QStringLiteral("Enable Breakpoint at Cursor"));
	m_breakpointToggleAct->setEnabled(haveCursor);
	m_breakpointEnableAct->setEnabled(haveBreakpoint);
	m_runToCursorAct->setEnabled(haveCursor);
}

void DasmWindow::populateComboBox()
{
	m_cpuComboBox->clear();
	m_cpuComboBox->addItems(m_dasmView->sources());
}

void DasmWindow::setToCurrentCpu()
{
	const QSignalBlocker blocker(m_cpuComboBox);
	if (pinesy_debug_view_set_source_for_cpu(m_dasmView->view()))
		m_cpuComboBox->setCurrentIndex(m_dasmView->sourceIndex());
}

} // namespace Debugger
