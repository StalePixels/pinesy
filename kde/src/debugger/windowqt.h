// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// A window of the debugger, as MAME's Qt debugger makes it: a top-level
// main window with the Debug menu. Every debugger window is top-level; a
// window opened from another is placed beside it.

#pragma once

#include <QMainWindow>
#include <QString>

#include <deque>
#include <memory>

namespace Debugger {

struct XmlNode;

class WindowQt : public QMainWindow
{
	Q_OBJECT

public:
	~WindowQt() override;

	virtual void restoreConfiguration(const XmlNode &node);

	// The window's <window> element, added to the <debugger> element.
	void saveConfiguration(XmlNode &parent);

	// Every view of the window drawn again.
	void refresh();

	// The machine has gone: the window goes at once.
	virtual void debuggerExit();

protected Q_SLOTS:
	virtual void debugActOpenMemory();
	virtual void debugActOpenDasm();
	void debugActOpenLog();
	void debugActOpenPoints();
	void debugActOpenDevices();
	void debugActRun();
	void debugActRunAndHide();
	void debugActRunToNextCpu();
	void debugActRunNextInt();
	void debugActRunNextVBlank();
	void debugActStepInto();
	void debugActStepOver();
	void debugActStepOut();
	void debugActBreak();
	void debugActSoftReset();
	void debugActHardReset();
	virtual void debugActClose();
	void debugActQuit();

protected:
	WindowQt();

	// 100 pixels right of and below parent, at a size, as MAME's Qt
	// debugger places a window opened from another.
	void placeBeside(QWidget *parent, int width, int height);

	void closeEvent(QCloseEvent *event) override;

	virtual void saveConfigurationToNode(XmlNode &node);
};

// The commands or expressions typed before, newest first: at most 100,
// and never the newest twice in a row. Up and Down go through them, and
// Down past the newest gives back what was typed before Up.
class CommandHistory
{
public:
	void add(const QString &entry);
	const QString *previous(const QString &current);
	const QString *next(const QString &current);
	void edit();
	void reset();
	void clear();

	void restoreConfigurationFromNode(const XmlNode &node);
	void saveConfigurationToNode(XmlNode &node);

private:
	static constexpr unsigned CAPACITY = 100U;

	std::deque<QString> m_history;
	std::unique_ptr<QString> m_current;
	int m_position = -1;
};

} // namespace Debugger
