// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The Disassembly Window: a disassembly of a CPU from an expression,
// with the breakpoint and right column options of the console.

#pragma once

#include "windowqt.h"

class QActionGroup;
class QComboBox;
class QLineEdit;

namespace Debugger {

class DebuggerView;

class DasmWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 3;

	// parent: the window it is opened from, which it is placed beside
	explicit DasmWindow(QWidget *parent = nullptr);
	~DasmWindow() override;

	void restoreConfiguration(const XmlNode &node) override;

protected:
	void debugActOpenDasm() override;

	void saveConfigurationToNode(XmlNode &node) override;

	// The expression line's keys
	bool eventFilter(QObject *obj, QEvent *event) override;

private Q_SLOTS:
	void cpuChanged(int index);
	void expressionSubmitted();
	void expressionEdited(const QString &text);

	void toggleBreakpointAtCursor();
	void enableBreakpointAtCursor();
	void runToCursor();
	void rightBarChanged(QAction *changedTo);

	void dasmViewUpdated();

private:
	void populateComboBox();
	void setToCurrentCpu();

	QLineEdit *m_inputEdit = nullptr;
	QComboBox *m_cpuComboBox = nullptr;
	DebuggerView *m_dasmView = nullptr;

	QAction *m_breakpointToggleAct = nullptr;
	QAction *m_breakpointEnableAct = nullptr;
	QAction *m_runToCursorAct = nullptr;
	QActionGroup *m_rightBarGroup = nullptr;

	CommandHistory m_inputHistory;
};

} // namespace Debugger
