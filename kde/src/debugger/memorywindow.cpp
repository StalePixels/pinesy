// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "memorywindow.h"

#include "debugger.h"

#include "pinesy.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QVBoxLayout>

namespace Debugger {

namespace {

// MAME's debug_view_memory::data_format numbers
enum : int
{
	HEX_8BIT = 1,
	HEX_16BIT = 2,
	HEX_32BIT = 4,
	HEX_64BIT = 8,
	FLOAT_32BIT = 9,
	FLOAT_64BIT = 10,
	FLOAT_80BIT = 11,
	OCTAL_8BIT = 12,
	OCTAL_16BIT = 13,
	OCTAL_32BIT = 14,
	OCTAL_64BIT = 15,
};

// The action of a group with the value, checked or triggered.
QAction *actionFor(QActionGroup *group, const QVariant &value)
{
	for (QAction *action : group->actions()) {
		if (action->data() == value)
			return action;
	}
	return nullptr;
}

} // namespace

MemoryWindow::MemoryWindow(QWidget *parent)
{
	setWindowTitle(QStringLiteral("Debug: Memory View"));
	placeBeside(parent, 800, 400);

	//
	// The main frame and its input and log widgets
	//
	QFrame *mainWindowFrame = new QFrame(this);

	// The top frame & groupbox that contains the input widgets
	QFrame *topSubFrame = new QFrame(mainWindowFrame);

	// The input edit
	m_inputEdit = new QLineEdit(topSubFrame);
	connect(m_inputEdit, &QLineEdit::returnPressed, this, &MemoryWindow::expressionSubmitted);
	connect(m_inputEdit, &QLineEdit::textEdited, this, &MemoryWindow::expressionEdited);
	m_inputEdit->installEventFilter(this);

	// The memory space combo box
	m_memoryComboBox = new QComboBox(topSubFrame);
	m_memoryComboBox->setObjectName(QStringLiteral("memoryregion"));
	m_memoryComboBox->setMinimumWidth(300);
	connect(m_memoryComboBox, &QComboBox::currentIndexChanged, this, &MemoryWindow::memoryRegionChanged);

	// The main memory window
	m_memTable = new DebuggerMemView(this);

	// Layout
	QHBoxLayout *subLayout = new QHBoxLayout(topSubFrame);
	subLayout->addWidget(m_inputEdit);
	subLayout->addWidget(m_memoryComboBox);
	subLayout->setSpacing(3);
	subLayout->setContentsMargins(2, 2, 2, 2);

	QVBoxLayout *vLayout = new QVBoxLayout(mainWindowFrame);
	vLayout->setSpacing(3);
	vLayout->setContentsMargins(2, 2, 2, 2);
	vLayout->addWidget(topSubFrame);
	vLayout->addWidget(m_memTable);

	setCentralWidget(mainWindowFrame);

	//
	// Menu bars
	//

	// The data formats
	m_dataFormat = new QActionGroup(this);
	m_dataFormat->setObjectName(QStringLiteral("dataformat"));
	struct Format
	{
		const char *text;
		int format;
		const char *key;
	};
	static constexpr Format formats[] = {
		{ "1-byte Chunks (Hex)", HEX_8BIT, "Ctrl+1" },
		{ "2-byte Chunks (Hex)", HEX_16BIT, "Ctrl+2" },
		{ "4-byte Chunks (Hex)", HEX_32BIT, "Ctrl+4" },
		{ "8-byte Chunks (Hex)", HEX_64BIT, "Ctrl+8" },
		{ "1-byte Chunks (Octal)", OCTAL_8BIT, "Ctrl+3" },
		{ "2-byte Chunks (Octal)", OCTAL_16BIT, "Ctrl+5" },
		{ "4-byte Chunks (Octal)", OCTAL_32BIT, "Ctrl+7" },
		{ "8-byte Chunks (Octal)", OCTAL_64BIT, "Ctrl+9" },
		{ "32-bit Floating Point", FLOAT_32BIT, "Ctrl+Shift+F" },
		{ "64-bit Floating Point", FLOAT_64BIT, "Ctrl+Shift+D" },
		{ "80-bit Floating Point", FLOAT_80BIT, "Ctrl+Shift+E" },
	};
	for (const Format &format : formats) {
		QAction *action = new QAction(QString::fromLatin1(format.text), this);
		action->setData(format.format);
		action->setCheckable(true);
		action->setActionGroup(m_dataFormat);
		action->setShortcut(QKeySequence(QString::fromLatin1(format.key)));
	}
	m_dataFormat->actions().constFirst()->setChecked(true);
	connect(m_dataFormat, &QActionGroup::triggered, this, &MemoryWindow::formatChanged);

	// The address mode
	m_addressGroup = new QActionGroup(this);
	m_addressGroup->setObjectName(QStringLiteral("addressgroup"));
	QAction *addressActLogical = new QAction(QStringLiteral("Logical Addresses"), this);
	QAction *addressActPhysical = new QAction(QStringLiteral("Physical Addresses"), this);
	addressActLogical->setData(false);
	addressActPhysical->setData(true);
	addressActLogical->setCheckable(true);
	addressActPhysical->setCheckable(true);
	addressActLogical->setActionGroup(m_addressGroup);
	addressActPhysical->setActionGroup(m_addressGroup);
	addressActLogical->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
	addressActPhysical->setShortcut(QKeySequence(QStringLiteral("Ctrl+Y")));
	addressActLogical->setChecked(true);
	connect(m_addressGroup, &QActionGroup::triggered, this, &MemoryWindow::addressChanged);

	// The address radix
	m_radixGroup = new QActionGroup(this);
	m_radixGroup->setObjectName(QStringLiteral("radixgroup"));
	QAction *radixActHexadecimal = new QAction(QStringLiteral("Hexadecimal Addresses"), this);
	QAction *radixActDecimal = new QAction(QStringLiteral("Decimal Addresses"), this);
	QAction *radixActOctal = new QAction(QStringLiteral("Octal Addresses"), this);
	radixActHexadecimal->setData(16);
	radixActDecimal->setData(10);
	radixActOctal->setData(8);
	for (QAction *action : { radixActHexadecimal, radixActDecimal, radixActOctal }) {
		action->setCheckable(true);
		action->setActionGroup(m_radixGroup);
	}
	radixActHexadecimal->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+H")));
	radixActOctal->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")));
	radixActHexadecimal->setChecked(true);
	connect(m_radixGroup, &QActionGroup::triggered, this, &MemoryWindow::radixChanged);

	// Reverse view
	m_reverseAct = new QAction(QStringLiteral("Reverse View"), this);
	m_reverseAct->setObjectName(QStringLiteral("reverse"));
	m_reverseAct->setCheckable(true);
	m_reverseAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
	connect(m_reverseAct, &QAction::toggled, this, &MemoryWindow::reverseChanged);

	// Bytes per line
	QAction *increaseBplAct = new QAction(QStringLiteral("Increase Bytes Per Line"), this);
	QAction *decreaseBplAct = new QAction(QStringLiteral("Decrease Bytes Per Line"), this);
	increaseBplAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+P")));
	decreaseBplAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
	connect(increaseBplAct, &QAction::triggered, this, &MemoryWindow::increaseBytesPerLine);
	connect(decreaseBplAct, &QAction::triggered, this, &MemoryWindow::decreaseBytesPerLine);

	QMenu *optionsMenu = menuBar()->addMenu(QStringLiteral("&Options"));
	optionsMenu->addActions(m_dataFormat->actions());
	optionsMenu->addSeparator();
	optionsMenu->addActions(m_addressGroup->actions());
	optionsMenu->addSeparator();
	optionsMenu->addActions(m_radixGroup->actions());
	optionsMenu->addSeparator();
	optionsMenu->addAction(m_reverseAct);
	optionsMenu->addSeparator();
	optionsMenu->addAction(increaseBplAct);
	optionsMenu->addAction(decreaseBplAct);

	// The spaces, at the CPU the debugger shows
	populateComboBox();
	setToCurrentCpu();
}

MemoryWindow::~MemoryWindow()
{
}

pinesy_debug_memory_t MemoryWindow::memory() const
{
	pinesy_debug_memory_t result;
	pinesy_debug_view_memory(m_memTable->view(), &result);
	return result;
}

// chunks: the chunks per row changed too
void MemoryWindow::setMemory(const pinesy_debug_memory_t &memory, bool chunks)
{
	pinesy_debug_view_set_memory(m_memTable->view(), memory.format, chunks ? memory.chunks_per_row : 0, memory.reverse, memory.physical);
	m_memTable->refresh();
}

bool MemoryWindow::selectSpace(const QString &tag, int space)
{
	const int index = pinesy_debug_view_source_for_space(m_memTable->view(), tag.toUtf8().constData(), space);
	if (index < 0)
		return false;
	if (index != m_memTable->sourceIndex())
		m_memoryComboBox->setCurrentIndex(index);
	return true;
}

// A new memory window from this one shows the same space and address.
void MemoryWindow::debugActOpenMemory()
{
	MemoryWindow *foo = new MemoryWindow(this);
	foo->m_memoryComboBox->setCurrentIndex(m_memTable->sourceIndex());
	foo->m_inputEdit->setText(m_memTable->expression());
	foo->expressionSubmitted();
	foo->show();
}

// In the order MAME's Qt debugger restores it: each setting as if
// chosen in the menu.
void MemoryWindow::restoreConfiguration(const XmlNode &node)
{
	WindowQt::restoreConfiguration(node);

	const int region = node.number(QStringLiteral("memoryregion")).value_or(m_memTable->sourceIndex());
	if ((0 <= region) && (m_memoryComboBox->count() > region))
		m_memoryComboBox->setCurrentIndex(region);

	pinesy_debug_memory_t current = memory();
	const bool reverse = node.number(QStringLiteral("reverse")).value_or(current.reverse) != 0;
	if (bool(current.reverse) != reverse) {
		current.reverse = reverse ? 1 : 0;
		setMemory(current, false);
		const QSignalBlocker blocker(m_reverseAct);
		m_reverseAct->setChecked(reverse);
	}

	const bool mode = node.number(QStringLiteral("addressmode")).value_or(memory().physical) != 0;
	if (QAction *action = actionFor(m_addressGroup, mode))
		action->trigger();

	const int radix = node.number(QStringLiteral("addressradix")).value_or(memory().radix);
	if (QAction *action = actionFor(m_radixGroup, radix))
		action->trigger();

	const int format = node.number(QStringLiteral("dataformat")).value_or(memory().format);
	if (QAction *action = actionFor(m_dataFormat, format))
		action->trigger();

	current = memory();
	current.chunks_per_row = node.number(QStringLiteral("rowchunks")).value_or(current.chunks_per_row);
	setMemory(current, true);

	if (const XmlNode *const expression = node.child(QStringLiteral("expression"))) {
		m_inputEdit->setText(expression->text);
		expressionSubmitted();
	}

	m_memTable->restoreConfigurationFromNode(node);
	m_inputHistory.restoreConfigurationFromNode(node);
}

void MemoryWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);

	const pinesy_debug_memory_t current = memory();
	node.set(QStringLiteral("memoryregion"), m_memTable->sourceIndex());
	node.set(QStringLiteral("reverse"), current.reverse ? 1 : 0);
	node.set(QStringLiteral("addressmode"), current.physical ? 1 : 0);
	node.set(QStringLiteral("addressradix"), current.radix);
	node.set(QStringLiteral("dataformat"), current.format);
	node.set(QStringLiteral("rowchunks"), current.chunks_per_row);
	node.add(QStringLiteral("expression"), m_memTable->expression());

	m_memTable->saveConfigurationToNode(node);
	m_inputHistory.saveConfigurationToNode(node);
}

// A new space has a format and a radix of its own, which the menu shows.
void MemoryWindow::memoryRegionChanged(int index)
{
	if (!pinesy_debug_view_set_source(m_memTable->view(), index))
		return;
	m_memTable->refresh();

	const pinesy_debug_memory_t current = memory();
	if (QAction *action = actionFor(m_dataFormat, current.format))
		action->setChecked(true);
	if (QAction *action = actionFor(m_radixGroup, current.radix))
		action->setChecked(true);
}

bool MemoryWindow::eventFilter(QObject *obj, QEvent *event)
{
	if (event->type() != QEvent::KeyPress)
		return WindowQt::eventFilter(obj, event);

	const QKeyEvent &keyEvent = *static_cast<QKeyEvent *>(event);
	if (keyEvent.key() == Qt::Key_Escape) {
		m_inputEdit->setText(m_memTable->expression());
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

void MemoryWindow::expressionSubmitted()
{
	const QString expression = m_inputEdit->text();
	pinesy_debug_view_set_expression(m_memTable->view(), expression.toUtf8().constData());
	m_memTable->refresh();
	m_inputEdit->selectAll();

	if (!expression.isEmpty())
		m_inputHistory.add(expression);
}

void MemoryWindow::expressionEdited(const QString &)
{
	m_inputHistory.edit();
}

void MemoryWindow::formatChanged(QAction *changedTo)
{
	pinesy_debug_memory_t current = memory();
	current.format = changedTo->data().toInt();
	setMemory(current, false);
}

void MemoryWindow::addressChanged(QAction *changedTo)
{
	pinesy_debug_memory_t current = memory();
	current.physical = changedTo->data().toBool() ? 1 : 0;
	setMemory(current, false);
}

void MemoryWindow::radixChanged(QAction *changedTo)
{
	pinesy_debug_view_set_address_radix(m_memTable->view(), changedTo->data().toInt());
	m_memTable->refresh();
}

void MemoryWindow::reverseChanged(bool changedTo)
{
	pinesy_debug_memory_t current = memory();
	current.reverse = changedTo ? 1 : 0;
	setMemory(current, false);
}

void MemoryWindow::increaseBytesPerLine()
{
	pinesy_debug_memory_t current = memory();
	current.chunks_per_row++;
	setMemory(current, true);
}

void MemoryWindow::decreaseBytesPerLine()
{
	pinesy_debug_memory_t current = memory();
	current.chunks_per_row--;
	setMemory(current, true);
}

void MemoryWindow::populateComboBox()
{
	m_memoryComboBox->clear();
	m_memoryComboBox->addItems(m_memTable->sources());
}

void MemoryWindow::setToCurrentCpu()
{
	if (pinesy_debug_view_set_source_for_cpu(m_memTable->view()))
		m_memoryComboBox->setCurrentIndex(m_memTable->sourceIndex());
}

//------------------------------------------------------------
//  DebuggerMemView
//------------------------------------------------------------

void DebuggerMemView::addItemsToContextMenu(QMenu *menu)
{
	DebuggerView::addItemsToContextMenu(menu);

	int known = -1;
	m_lastPc = text([this, &known](auto fn, void *context) { known = pinesy_debug_view_memory_last_pc(view(), fn, context); });
	if (known < 0)
		return;
	if (!menu->isEmpty())
		menu->addSeparator();
	QAction *const act = new QAction(m_lastPc, menu);
	act->setEnabled(known > 0);
	connect(act, &QAction::triggered, this, &DebuggerMemView::copyLastPc);
	menu->addAction(act);
}

void DebuggerMemView::copyLastPc()
{
	QApplication::clipboard()->setText(m_lastPc);
}

} // namespace Debugger
