// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The (Break|Watch)points Window: breakpoints, watchpoints,
// registerpoints or exception points, one kind at a time.

#pragma once

#include "windowqt.h"

class QVBoxLayout;

namespace Debugger {

class DebuggerView;

class BreakpointsWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 5;

	// parent: the window it is opened from, which it is placed beside
	explicit BreakpointsWindow(QWidget *parent = nullptr);
	~BreakpointsWindow() override;

	void restoreConfiguration(const XmlNode &node) override;

protected:
	void saveConfigurationToNode(XmlNode &node) override;

private Q_SLOTS:
	void typeChanged(QAction *changedTo);

private:
	DebuggerView *m_breakpointsView = nullptr;
	QVBoxLayout *m_layout = nullptr;
	QActionGroup *m_typeGroup = nullptr;
};

} // namespace Debugger
