// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
#include "debugger.h"

#include "breakpointswindow.h"
#include "dasmwindow.h"
#include "debuggerview.h"
#include "deviceinformationwindow.h"
#include "deviceswindow.h"
#include "logwindow.h"
#include "mainwindow.h"
#include "memorywindow.h"

#include "pinesy.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace Debugger {

namespace {

QPointer<MainWindow> s_console;
QList<WindowQt *> s_windows;
// the saved layout, until the first stop opens its windows
std::optional<XmlNode> s_layout;
// the text of the last layout given to the engine
QByteArray s_saved;
QElapsedTimer s_lastUpdate;
// wakes the pump's wait for events after 10 ms
QTimer *s_wake = nullptr;

void receive(void *context, const char *received)
{
	*static_cast<QString *>(context) = QString::fromUtf8(received ? received : "");
}

// A CPU stopped. The first stop makes the console and the windows the
// layout has; each stop shows the windows Run And Hide Debugger hid, and
// sets the console to the CPU.
void onStop(void *, int first)
{
	if (!s_console) {
		std::optional<XmlNode> layout = std::move(s_layout);
		s_layout.reset();
		s_console = new MainWindow();
		if (layout) {
			for (const XmlNode &window : layout->children) {
				if (window.name != QLatin1String("window"))
					continue;
				WindowQt *opened = nullptr;
				switch (window.number(QStringLiteral("type")).value_or(-1)) {
				case MainWindow::Type:
					opened = s_console;
					break;
				case MemoryWindow::Type:
					opened = new MemoryWindow();
					break;
				case DasmWindow::Type:
					opened = new DasmWindow();
					break;
				case LogWindow::Type:
					opened = new LogWindow();
					break;
				case BreakpointsWindow::Type:
					opened = new BreakpointsWindow();
					break;
				case DevicesWindow::Type:
					opened = new DevicesWindow();
					break;
				case DeviceInformationWindow::Type:
					opened = new DeviceInformationWindow();
					break;
				}
				if (opened)
					opened->restoreConfiguration(window);
			}
		}
		s_console->show();
	}

	for (WindowQt *window : std::as_const(s_windows))
		window->show();

	if (first) {
		s_console->activateWindow();
		s_console->raise();
	}

	s_console->setProcessor();
	refreshAll();
}

// While a CPU is stopped: the app's events, then a wait for more of up
// to 10 ms, so a stopped machine takes no CPU time.
void onPump(void *)
{
	QCoreApplication::processEvents(QEventLoop::AllEvents);
	if (!pinesy_debug_stopped())
		return;
	if (!s_wake) {
		s_wake = new QTimer(QCoreApplication::instance());
		s_wake->setSingleShot(true);
	}
	s_wake->start(10);
	QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents);
	s_wake->stop();
}

// While the machine runs: the windows' views, about 20 times a second.
// With -video none no frame runs the app's events, so this does.
void onUpdate(void *)
{
	if (s_lastUpdate.isValid() && s_lastUpdate.elapsed() < 50)
		return;
	s_lastUpdate.start();
	refreshAll();
	QCoreApplication::processEvents(QEventLoop::AllEvents);
}

// The machine has gone, and its views go with it: each window is
// deleted, as MAME's Qt debugger deletes its windows.
void onEnd(void *)
{
	const QList<WindowQt *> windows = s_windows;
	for (WindowQt *window : windows)
		window->debuggerExit();
	s_windows.clear();
	DebuggerView::detachAll();
	s_console = nullptr;
	s_layout.reset();
	s_lastUpdate.invalidate();
}

// The saved layout, as MAME's configuration holds it: the windows open
// at the first stop. A layout that cannot be read opens the console
// alone.
void onRestoreLayout(void *, const char *xml)
{
	s_layout = xml ? XmlNode::read(QByteArray(xml)) : std::nullopt;
}

// The open windows' layout, the console first, for MAME to save.
const char *onSaveLayout(void *)
{
	XmlNode layout;
	layout.name = QStringLiteral("debugger");
	if (s_console)
		s_console->saveConfiguration(layout);
	for (WindowQt *window : std::as_const(s_windows)) {
		if (window != s_console)
			window->saveConfiguration(layout);
	}
	s_saved = layout.write();
	return s_saved.constData();
}

void writeNode(QXmlStreamWriter &writer, const XmlNode &node)
{
	writer.writeStartElement(node.name);
	for (const auto &[name, value] : node.attributes)
		writer.writeAttribute(name, value);
	if (!node.text.isEmpty())
		writer.writeCharacters(node.text);
	for (const XmlNode &child : node.children)
		writeNode(writer, child);
	writer.writeEndElement();
}

// The element the reader is at, with what is in it. MAME's configuration
// files put an element's text on a line of its own, so the text is
// trimmed.
XmlNode readNode(QXmlStreamReader &reader)
{
	XmlNode node;
	node.name = reader.name().toString();
	for (const QXmlStreamAttribute &attribute : reader.attributes())
		node.attributes.append({ attribute.name().toString(), attribute.value().toString() });
	while (reader.readNext() != QXmlStreamReader::EndElement && !reader.atEnd()) {
		if (reader.isStartElement())
			node.children.push_back(readNode(reader));
		else if (reader.isCharacters())
			node.text += reader.text();
	}
	node.text = node.text.trimmed();
	return node;
}

} // namespace

//------------------------------------------------------------
//  XmlNode
//------------------------------------------------------------

std::optional<int> XmlNode::number(const QString &attribute) const
{
	for (const auto &[name, value] : attributes) {
		if (name == attribute) {
			bool ok = false;
			const int result = value.trimmed().toInt(&ok);
			return ok ? std::optional<int>(result) : std::nullopt;
		}
	}
	return std::nullopt;
}

QString XmlNode::string(const QString &attribute, const QString &otherwise) const
{
	for (const auto &[name, value] : attributes) {
		if (name == attribute)
			return value;
	}
	return otherwise;
}

const XmlNode *XmlNode::child(const QString &childName) const
{
	for (const XmlNode &node : children) {
		if (node.name == childName)
			return &node;
	}
	return nullptr;
}

void XmlNode::set(const QString &attribute, const QString &value)
{
	for (auto &[name, current] : attributes) {
		if (name == attribute) {
			current = value;
			return;
		}
	}
	attributes.append({ attribute, value });
}

void XmlNode::set(const QString &attribute, int value)
{
	set(attribute, QString::number(value));
}

XmlNode &XmlNode::add(const QString &childName, const QString &childText)
{
	XmlNode &node = children.emplace_back();
	node.name = childName;
	node.text = childText;
	return node;
}

QByteArray XmlNode::write() const
{
	QByteArray xml;
	QXmlStreamWriter writer(&xml);
	writer.writeStartDocument();
	writeNode(writer, *this);
	writer.writeEndDocument();
	return xml;
}

std::optional<XmlNode> XmlNode::read(const QByteArray &xml)
{
	QXmlStreamReader reader(xml);
	while (!reader.atEnd()) {
		if (reader.readNext() == QXmlStreamReader::StartElement) {
			XmlNode node = readNode(reader);
			if (reader.hasError())
				return std::nullopt;
			return node;
		}
	}
	return std::nullopt;
}

//------------------------------------------------------------
//  The debugger
//------------------------------------------------------------

void install()
{
	pinesy_debugger_host host = {};
	host.stop = &onStop;
	host.pump = &onPump;
	host.update = &onUpdate;
	host.end = &onEnd;
	host.save_layout = &onSaveLayout;
	host.restore_layout = &onRestoreLayout;
	pinesy_set_debugger_host(&host);
}

void add(WindowQt *window)
{
	s_windows.append(window);
}

void remove(WindowQt *window)
{
	s_windows.removeAll(window);
}

void refreshAll()
{
	for (WindowQt *window : std::as_const(s_windows))
		window->refresh();
}

void command(const QString &text)
{
	pinesy_debug_command(text.toUtf8().constData());
	refreshAll();
}

void runAndHide()
{
	command(QStringLiteral("go"));
	for (WindowQt *window : std::as_const(s_windows))
		window->hide();
}

QString text(const std::function<void(void (*)(void *, const char *), void *)> &call)
{
	QString result;
	call(&receive, &result);
	return result;
}

QJsonValue json(const std::function<void(void (*)(void *, const char *), void *)> &call)
{
	const QJsonDocument document = QJsonDocument::fromJson(text(call).toUtf8());
	if (document.isArray())
		return document.array();
	if (document.isObject())
		return document.object();
	return QJsonValue();
}

QString cpuName()
{
	return text([](auto fn, void *context) { pinesy_debug_cpu_name(fn, context); });
}

QString consoleTitle()
{
	const QString tag = cpuName();
	const QByteArray cpuTag = tag.toUtf8();
	const QJsonObject system = json([](auto fn, void *context) { pinesy_debug_device(":", fn, context); }).toObject();
	const QJsonObject cpu = json([&cpuTag](auto fn, void *context) { pinesy_debug_device(cpuTag.constData(), fn, context); }).toObject();
	return QStringLiteral("Debug: %1 - %2 '%3'")
			.arg(system.value(QLatin1String("shortname")).toString(), cpu.value(QLatin1String("name")).toString(), tag);
}

} // namespace Debugger
