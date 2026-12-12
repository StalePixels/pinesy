// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The Memory Window: a memory space from an expression, in the data
// format, address mode and radix the Options menu chooses.

#pragma once

#include "debuggerview.h"
#include "windowqt.h"

class QActionGroup;
class QComboBox;
class QLineEdit;

namespace Debugger {

class DebuggerMemView;

class MemoryWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 2;

	// parent: the window it is opened from, which it is placed beside
	explicit MemoryWindow(QWidget *parent = nullptr);
	~MemoryWindow() override;

	void restoreConfiguration(const XmlNode &node) override;

	// The space of a device, by its tag and space number, when the list
	// has it.
	bool selectSpace(const QString &tag, int space);

protected:
	void debugActOpenMemory() override;

	void saveConfigurationToNode(XmlNode &node) override;

	// The expression line's keys
	bool eventFilter(QObject *obj, QEvent *event) override;

private Q_SLOTS:
	void memoryRegionChanged(int index);
	void expressionSubmitted();
	void expressionEdited(const QString &text);

	void formatChanged(QAction *changedTo);
	void addressChanged(QAction *changedTo);
	void radixChanged(QAction *changedTo);
	void reverseChanged(bool changedTo);
	void increaseBytesPerLine();
	void decreaseBytesPerLine();

private:
	void populateComboBox();
	void setToCurrentCpu();

	// The view's layout, and one setting of it changed.
	pinesy_debug_memory_t memory() const;
	void setMemory(const pinesy_debug_memory_t &memory, bool chunks);

	QLineEdit *m_inputEdit = nullptr;
	QComboBox *m_memoryComboBox = nullptr;
	DebuggerMemView *m_memTable = nullptr;
	QActionGroup *m_dataFormat = nullptr;
	QActionGroup *m_addressGroup = nullptr;
	QActionGroup *m_radixGroup = nullptr;
	QAction *m_reverseAct = nullptr;

	CommandHistory m_inputHistory;
};

// The memory view, with the last PC that wrote the memory at the cursor
// in its context menu.
class DebuggerMemView : public DebuggerView
{
	Q_OBJECT

public:
	explicit DebuggerMemView(QWidget *parent = nullptr)
		: DebuggerView(PINESY_DEBUG_MEMORY, parent)
	{
	}

protected:
	void addItemsToContextMenu(QMenu *menu) override;

private Q_SLOTS:
	void copyLastPc();

private:
	QString m_lastPc;
};

} // namespace Debugger
