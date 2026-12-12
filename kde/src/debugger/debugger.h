// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// MAME's debugger in Qt windows: the debugger "windows", which the engine
// hands its stops to (pinesy_set_debugger_host()). The windows, their
// titles, menus, options and keys follow MAME's Qt debugger
// (src/osd/modules/debugger/qt), with Debug > Break besides. The console
// window has the registers and the disassembly at the program counter in
// docks, the console's output and a command line. Every window has the
// Debug menu, which opens memory, disassembly, log, points and devices
// windows, as many as are wanted, and every window closes with the
// machine.
//
// The windows' layout goes in MAME's debugger configuration, the
// <debugger> element of the machine's .cfg file, as MAME's own debuggers
// keep theirs: a <window> element for each window, with MAME's names
// (src/osd/modules/debugger/xmlconfig.cpp), and the console's docks in
// attributes of Pinesy's own (../../../engine/README.md, "Debugger
// windows").

#pragma once

#include <QJsonValue>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

namespace Debugger {

class WindowQt;

// An element of the debugger's configuration: a name, attributes in
// order, text, and child elements.
struct XmlNode
{
	QString name;
	QList<QPair<QString, QString>> attributes;
	QString text;
	std::vector<XmlNode> children;

	// An attribute as a whole number, when it is one.
	std::optional<int> number(const QString &attribute) const;
	QString string(const QString &attribute, const QString &otherwise = QString()) const;
	const XmlNode *child(const QString &childName) const;

	void set(const QString &attribute, const QString &value);
	void set(const QString &attribute, int value);
	XmlNode &add(const QString &childName, const QString &childText = QString());

	// The element as XML text, and back; null when the text holds no
	// element.
	QByteArray write() const;
	static std::optional<XmlNode> read(const QByteArray &xml);
};

// Sets the engine's debugger host, for every run that follows. Needs the
// QApplication.
void install();

// The open windows: each registers itself, and goes with the machine.
void add(WindowQt *window);
void remove(WindowQt *window);

// Every view of every window drawn again.
void refreshAll();

// A console command, as typed in the console, then every view drawn
// again.
void command(const QString &text);

// Run And Hide Debugger: the windows come back at the next stop.
void runAndHide();

// Text from one of the engine's text calls: call gets the callback and
// its context.
QString text(const std::function<void(void (*)(void *, const char *), void *)> &call);

// The same, read as JSON.
QJsonValue json(const std::function<void(void (*)(void *, const char *), void *)> &call);

// The tag of the CPU the debugger shows, such as ":maincpu".
QString cpuName();

// The console's title, as MAME's Qt debugger gives it: the system's short
// name, then the name and tag of the CPU the debugger shows.
QString consoleTitle();

} // namespace Debugger
