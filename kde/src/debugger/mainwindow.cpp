// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "mainwindow.h"

#include "debugger.h"
#include "debuggerview.h"

#include "pinesy.h"

#include <QActionGroup>
#include <QCloseEvent>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QTimer>
#include <QVBoxLayout>

namespace Debugger {

namespace {

// A dock's frame: its view, with the margins of MAME's Qt debugger, and
// its sizes.
class DockFrame : public QWidget
{
public:
	DockFrame(DebuggerView *view, QMargins margins, QSize minimum, QSize hint, QWidget *parent)
		: QWidget(parent)
		, m_minimum(minimum)
		, m_hint(hint)
	{
		QVBoxLayout *layout = new QVBoxLayout(this);
		layout->addWidget(view);
		layout->setContentsMargins(margins);
	}

	QSize minimumSizeHint() const override { return m_minimum; }
	QSize sizeHint() const override { return m_hint; }

private:
	QSize m_minimum;
	QSize m_hint;
};

// Pinesy's attribute for a dock: pinesy<dock>dock<what>.
QString dockAttribute(const QString &dock, const char *what)
{
	return QStringLiteral("pinesy") + dock + QStringLiteral("dock") + QLatin1String(what);
}

// Wayland gives a window no place on the screen that a client can read
// or set.
bool placesWindows()
{
	return !QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
}

} // namespace

MainWindow::MainWindow()
{
	setGeometry(300, 300, 1000, 600);

	//
	// The main frame and its input and log widgets
	//
	QFrame *mainWindowFrame = new QFrame(this);

	// The input line
	m_inputEdit = new QLineEdit(mainWindowFrame);
	connect(m_inputEdit, &QLineEdit::returnPressed, this, &MainWindow::executeCommandSlot);
	connect(m_inputEdit, &QLineEdit::textEdited, this, &MainWindow::commandEditedSlot);
	m_inputEdit->installEventFilter(this);

	// The log view
	m_consoleView = new DebuggerView(PINESY_DEBUG_CONSOLE, mainWindowFrame);
	m_consoleView->setFocusPolicy(Qt::NoFocus);
	m_consoleView->setPreferBottom(true);

	QVBoxLayout *vLayout = new QVBoxLayout(mainWindowFrame);
	vLayout->addWidget(m_consoleView);
	vLayout->addWidget(m_inputEdit);
	vLayout->setSpacing(3);
	vLayout->setContentsMargins(4, 0, 4, 2);

	setCentralWidget(mainWindowFrame);

	//
	// Options Menu
	//
	m_breakpointToggleAct = new QAction(QStringLiteral("Toggle Breakpoint at Cursor"), this);
	m_breakpointEnableAct = new QAction(QStringLiteral("Disable Breakpoint at Cursor"), this);
	m_runToCursorAct = new QAction(QStringLiteral("Run to Cursor"), this);
	m_breakpointToggleAct->setShortcut(Qt::Key_F9);
	m_breakpointEnableAct->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F9));
	m_runToCursorAct->setShortcut(Qt::Key_F4);
	connect(m_breakpointToggleAct, &QAction::triggered, this, &MainWindow::toggleBreakpointAtCursor);
	connect(m_breakpointEnableAct, &QAction::triggered, this, &MainWindow::enableBreakpointAtCursor);
	connect(m_runToCursorAct, &QAction::triggered, this, &MainWindow::runToCursor);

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
	connect(m_rightBarGroup, &QActionGroup::triggered, this, &MainWindow::rightBarChanged);

	QMenu *optionsMenu = menuBar()->addMenu(QStringLiteral("&Options"));
	optionsMenu->addAction(m_breakpointToggleAct);
	optionsMenu->addAction(m_breakpointEnableAct);
	optionsMenu->addAction(m_runToCursorAct);
	optionsMenu->addSeparator();
	optionsMenu->addActions(m_rightBarGroup->actions());

	//
	// Images menu
	//
	createImagesMenu();

	//
	// Dock window menu
	//
	QMenu *dockMenu = menuBar()->addMenu(QStringLiteral("Doc&ks"));

	setCorner(Qt::TopRightCorner, Qt::TopDockWidgetArea);
	setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);

	// The processor dock
	QDockWidget *cpuDock = new QDockWidget(QStringLiteral("processor"), this);
	cpuDock->setObjectName(QStringLiteral("cpudock"));
	cpuDock->setAllowedAreas(Qt::LeftDockWidgetArea);
	m_procView = new DebuggerView(PINESY_DEBUG_STATE);
	m_procView->setFocusPolicy(Qt::NoFocus);
	cpuDock->setWidget(new DockFrame(m_procView, QMargins(4, 0, 4, 2), QSize(150, 300), QSize(200, 300), cpuDock));
	addDockWidget(Qt::LeftDockWidgetArea, cpuDock);
	dockMenu->addAction(cpuDock->toggleViewAction());

	// The disassembly dock
	QDockWidget *dasmDock = new QDockWidget(QStringLiteral("dasm"), this);
	dasmDock->setObjectName(QStringLiteral("dasmdock"));
	dasmDock->setAllowedAreas(Qt::TopDockWidgetArea);
	m_dasmView = new DebuggerView(PINESY_DEBUG_DISASSEMBLY);
	// a recompute of the disassembly region
	pinesy_debug_view_set_expression(m_dasmView->view(), "curpc");
	dasmDock->setWidget(new DockFrame(m_dasmView, QMargins(4, 0, 4, 0), QSize(150, 150), QSize(150, 200), dasmDock));
	connect(m_dasmView, &DebuggerView::updated, this, &MainWindow::dasmViewUpdated);
	addDockWidget(Qt::TopDockWidgetArea, dasmDock);
	dockMenu->addAction(dasmDock->toggleViewAction());

	m_processorDock.widget = cpuDock;
	m_processorDock.name = QStringLiteral("processor");
	m_processorDock.orientation = Qt::Horizontal;
	m_dasmDock.widget = dasmDock;
	m_dasmDock.name = QStringLiteral("dasm");
	m_dasmDock.orientation = Qt::Vertical;

	// A floating dock takes the console's keys: each of the console's
	// actions with a key also belongs to the dock, so its key works in
	// the dock's own window.
	QList<QAction *> keyed;
	const QList<QAction *> actions = findChildren<QAction *>();
	for (QAction *action : actions) {
		if (!action->shortcuts().isEmpty())
			keyed.append(action);
	}
	for (Dock *dock : { &m_processorDock, &m_dasmDock }) {
		dock->widget->addActions(keyed);
		dock->widget->installEventFilter(this);
		// a dock docked again, or shown again, takes its kept size
		connect(dock->widget, &QDockWidget::topLevelChanged, this, [this, dock](bool floating) {
			if (!floating)
				applyDockSize(*dock);
		});
		connect(dock->widget, &QDockWidget::visibilityChanged, this, [this, dock](bool visible) {
			if (visible && !dock->widget->isFloating() && !m_applyingSize)
				applyDockSize(*dock);
		});
	}
}

MainWindow::~MainWindow()
{
}

void MainWindow::setProcessor()
{
	// the CPU swap
	pinesy_debug_view_set_source_for_cpu(m_procView->view());
	pinesy_debug_view_set_source_for_cpu(m_dasmView->view());
	m_procView->refresh();
	m_dasmView->refresh();

	setWindowTitle(consoleTitle());
}

void MainWindow::restoreConfiguration(const XmlNode &node)
{
	WindowQt::restoreConfiguration(node);

	const int rightbar = node.number(QStringLiteral("rightbar")).value_or(-1);
	for (QAction *action : m_rightBarGroup->actions()) {
		if (action->data().toInt() == rightbar) {
			action->trigger();
			break;
		}
	}

	restoreDock(m_processorDock, node);
	restoreDock(m_dasmDock, node);

	m_dasmView->restoreConfigurationFromNode(node);
	m_inputHistory.restoreConfigurationFromNode(node);
}

void MainWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);
	node.set(QStringLiteral("rightbar"), m_rightBarGroup->checkedAction() ? m_rightBarGroup->checkedAction()->data().toInt() : 1);
	saveDock(m_processorDock, node);
	saveDock(m_dasmDock, node);

	m_dasmView->saveConfigurationToNode(node);
	m_inputHistory.saveConfigurationToNode(node);
}

// shown, size, floating, floatsize and floatposition, each when the
// configuration has it
void MainWindow::restoreDock(Dock &dock, const XmlNode &node)
{
	const QString &name = dock.name;
	if (const std::optional<int> size = node.number(dockAttribute(name, "size")); size && (*size > 0))
		dock.size = *size;
	const std::optional<int> width = node.number(dockAttribute(name, "floatsize_x"));
	const std::optional<int> height = node.number(dockAttribute(name, "floatsize_y"));
	if (width && height && (*width > 0) && (*height > 0))
		dock.floatSize = QSize(*width, *height);
	const std::optional<int> x = node.number(dockAttribute(name, "floatposition_x"));
	const std::optional<int> y = node.number(dockAttribute(name, "floatposition_y"));
	if (x && y) {
		dock.floatPosition = QPoint(*x, *y);
		dock.floatPositionKnown = true;
	}
	if (const std::optional<int> floating = node.number(dockAttribute(name, "floating"))) {
		dock.floatPending = (*floating != 0) && (dock.floatSize.isValid() || dock.floatPositionKnown);
		dock.widget->setFloating(*floating != 0);
	}
	const bool shown = node.number(dockAttribute(name, "")).value_or(dock.widget->isHidden() ? 0 : 1) != 0;
	if (dock.widget->isFloating() && !isVisible()) {
		// a floating dock shows with the console
		dock.widget->hide();
		dock.hiddenWithConsole = shown;
	} else {
		dock.widget->setVisible(shown);
	}
	dock.widget->toggleViewAction()->setChecked(shown);
	applyDockSize(dock);
	if (dock.widget->isFloating() && dock.widget->isVisible())
		applyFloatGeometry(dock);
}

void MainWindow::saveDock(const Dock &dock, XmlNode &node) const
{
	const QString &name = dock.name;
	const bool shown = !dock.widget->isHidden() || dock.hiddenWithConsole;
	node.set(dockAttribute(name, ""), shown ? 1 : 0);
	if (dock.size > 0)
		node.set(dockAttribute(name, "size"), dock.size);
	node.set(dockAttribute(name, "floating"), dock.widget->isFloating() ? 1 : 0);
	if (dock.floatSize.isValid()) {
		node.set(dockAttribute(name, "floatsize_x"), dock.floatSize.width());
		node.set(dockAttribute(name, "floatsize_y"), dock.floatSize.height());
	}
	if (dock.floatPositionKnown) {
		node.set(dockAttribute(name, "floatposition_x"), dock.floatPosition.x());
		node.set(dockAttribute(name, "floatposition_y"), dock.floatPosition.y());
	}
}

// After the layout has placed the dock: a later event, so the size the
// main window's layout gives first does not undo it. Until then the dock's
// size is not kept.
void MainWindow::applyDockSize(Dock &dock)
{
	if (dock.size <= 0)
		return;
	dock.sizePending = true;
	QTimer::singleShot(0, this, [this, &dock] {
		if (!dock.sizePending || dock.widget->isHidden() || dock.widget->isFloating() || !isVisible())
			return;
		m_applyingSize = true;
		resizeDocks({ dock.widget }, { dock.size }, dock.orientation);
		m_applyingSize = false;
		dock.sizePending = false;
		dock.size = (dock.orientation == Qt::Horizontal) ? dock.widget->width() : dock.widget->height();
	});
}

void MainWindow::applyFloatGeometry(Dock &dock)
{
	if (!dock.floatPending)
		return;
	if (dock.floatSize.isValid())
		dock.widget->resize(dock.floatSize);
	if (dock.floatPositionKnown && placesWindows())
		dock.widget->move(dock.floatPosition);
	dock.floatPending = false;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
	if (!m_exiting) {
		// not closed: it comes back at the next stop
		debugActRunAndHide();
		event->ignore();
	}
}

// A floating dock hides and shows with the console.
void MainWindow::hideEvent(QHideEvent *event)
{
	WindowQt::hideEvent(event);
	if (event->spontaneous())
		return;
	for (Dock *dock : { &m_processorDock, &m_dasmDock }) {
		if (dock->widget->isFloating() && !dock->widget->isHidden()) {
			dock->hiddenWithConsole = true;
			dock->widget->hide();
		}
	}
}

void MainWindow::showEvent(QShowEvent *event)
{
	WindowQt::showEvent(event);
	if (event->spontaneous())
		return;
	for (Dock *dock : { &m_processorDock, &m_dasmDock }) {
		if (dock->hiddenWithConsole) {
			dock->hiddenWithConsole = false;
			dock->widget->show();
			applyFloatGeometry(*dock);
		}
		applyDockSize(*dock);
	}
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
	// the docks: the docked size while docked and shown, the floating
	// window's size and place while floating
	for (Dock *dock : { &m_processorDock, &m_dasmDock }) {
		if (obj != dock->widget)
			continue;
		if ((event->type() == QEvent::Resize) || (event->type() == QEvent::Move)) {
			if (dock->widget->isFloating()) {
				if (!dock->floatPending) {
					dock->floatSize = dock->widget->size();
					if (placesWindows()) {
						dock->floatPosition = dock->widget->geometry().topLeft();
						dock->floatPositionKnown = true;
					}
				}
			} else if ((event->type() == QEvent::Resize) && dock->widget->isVisible() && !m_applyingSize && !dock->sizePending) {
				dock->size = (dock->orientation == Qt::Horizontal) ? dock->widget->width() : dock->widget->height();
			}
		}
		return WindowQt::eventFilter(obj, event);
	}

	// the command line's keys
	if (event->type() != QEvent::KeyPress)
		return WindowQt::eventFilter(obj, event);

	const QKeyEvent &keyEvent = *static_cast<QKeyEvent *>(event);
	if (keyEvent.key() == Qt::Key_Escape) {
		m_inputEdit->clear();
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
	} else if (keyEvent.key() == Qt::Key_Enter) {
		// the keypad's Enter keeps the command on the line
		executeCommand(false);
		return true;
	}
	return WindowQt::eventFilter(obj, event);
}

bool MainWindow::cursor(pinesy_debug_cursor_t &cursor) const
{
	return pinesy_debug_view_cursor(m_dasmView->view(), &cursor) && cursor.visible && cursor.visible_cpu;
}

void MainWindow::toggleBreakpointAtCursor()
{
	pinesy_debug_cursor_t at;
	if (cursor(at)) {
		command((at.breakpoint < 0)
				? QStringLiteral("bpset 0x%1").arg(at.address, 0, 16).toUpper()
				: QStringLiteral("bpclear 0x%1").arg(at.breakpoint, 0, 16).toUpper());
	}
}

void MainWindow::enableBreakpointAtCursor()
{
	pinesy_debug_cursor_t at;
	if (cursor(at) && (at.breakpoint >= 0)) {
		command((at.breakpoint_enabled ? QStringLiteral("bpdisable 0x%1") : QStringLiteral("bpenable 0x%1"))
				.arg(at.breakpoint, 0, 16).toUpper());
	}
}

void MainWindow::runToCursor()
{
	pinesy_debug_cursor_t at;
	if (cursor(at))
		command(QStringLiteral("go 0x%1").arg(at.address, 0, 16).toUpper());
}

void MainWindow::rightBarChanged(QAction *changedTo)
{
	pinesy_debug_view_set_disassembly(m_dasmView->view(), changedTo->data().toInt());
	m_dasmView->refresh();
}

void MainWindow::executeCommandSlot()
{
	executeCommand(true);
}

void MainWindow::commandEditedSlot(const QString &)
{
	m_inputHistory.edit();
}

// An empty line steps, as in MAME's own debuggers.
void MainWindow::executeCommand(bool withClear)
{
	const QString text = m_inputEdit->text();
	if (text.isEmpty()) {
		command(QStringLiteral("step"));
		m_inputHistory.reset();
		return;
	}

	command(text);
	m_inputHistory.add(text);
	if (withClear) {
		m_inputEdit->clear();
		m_inputHistory.edit();
	}
}

//------------------------------------------------------------
//  The Images menu: a submenu for each media device
//------------------------------------------------------------

void MainWindow::createImagesMenu()
{
	const QJsonArray images = json([](auto fn, void *context) { pinesy_debug_images(fn, context); }).toArray();
	if (images.isEmpty())
		return;

	QMenu *imagesMenu = menuBar()->addMenu(QStringLiteral("&Images"));
	for (int interfaceIndex = 0; interfaceIndex < images.size(); interfaceIndex++) {
		const QString name = images[interfaceIndex].toObject().value(QLatin1String("name")).toString();
		QMenu *interfaceMenu = imagesMenu->addMenu(name);
		interfaceMenu->setObjectName(name);

		QAction *mountAct = new QAction(QStringLiteral("Mount..."), interfaceMenu);
		QAction *unmountAct = new QAction(QStringLiteral("Unmount"), interfaceMenu);
		mountAct->setObjectName(QStringLiteral("mount"));
		mountAct->setData(interfaceIndex);
		unmountAct->setObjectName(QStringLiteral("unmount"));
		unmountAct->setData(interfaceIndex);
		connect(mountAct, &QAction::triggered, this, &MainWindow::mountImage);
		connect(unmountAct, &QAction::triggered, this, &MainWindow::unmountImage);

		interfaceMenu->addAction(mountAct);
		interfaceMenu->addAction(unmountAct);
		m_imageMenus.append(interfaceMenu);
		m_unmountActs.append(unmountAct);
	}
	updateImagesMenu();
}

// Each device as "<name> : <file>", or "[empty slot]".
void MainWindow::updateImagesMenu()
{
	const QJsonArray images = json([](auto fn, void *context) { pinesy_debug_images(fn, context); }).toArray();
	for (int i = 0; (i < m_imageMenus.size()) && (i < images.size()); i++) {
		const QJsonObject image = images[i].toObject();
		const QJsonValue file = image.value(QLatin1String("file"));
		m_imageMenus[i]->setTitle(image.value(QLatin1String("name")).toString() + QStringLiteral(" : ")
				+ (file.isString() ? file.toString() : QStringLiteral("[empty slot]")));
		m_unmountActs[i]->setEnabled(file.isString());
	}
}

// The dialog opens in the current directory. A dismissed dialog mounts
// no file, and the console says so, as in MAME's own debuggers.
void MainWindow::mountImage()
{
	const int imageIndex = qobject_cast<QAction *>(sender())->data().toInt();
	const QString filename = QFileDialog::getOpenFileName(this, QStringLiteral("Select an image file"), QDir::currentPath(),
			QStringLiteral("All files (*.*)"));
	pinesy_debug_image_mount(imageIndex, filename.toUtf8().constData());
	updateImagesMenu();
	refreshAll();
}

void MainWindow::unmountImage()
{
	const int imageIndex = qobject_cast<QAction *>(sender())->data().toInt();
	pinesy_debug_image_unmount(imageIndex);
	updateImagesMenu();
	refreshAll();
}

void MainWindow::dasmViewUpdated()
{
	pinesy_debug_cursor_t at;
	const bool haveCursor = cursor(at);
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

void MainWindow::debugActClose()
{
	pinesy_request_exit();
}

} // namespace Debugger
