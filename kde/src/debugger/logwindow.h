// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The Error Log Window: the machine's log.

#pragma once

#include "windowqt.h"

namespace Debugger {

class DebuggerView;

class LogWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 4;

	// parent: the window it is opened from, which it is placed beside
	explicit LogWindow(QWidget *parent = nullptr);
	~LogWindow() override;

	void restoreConfiguration(const XmlNode &node) override;

protected:
	void saveConfigurationToNode(XmlNode &node) override;

private:
	DebuggerView *m_logView = nullptr;
};

} // namespace Debugger
