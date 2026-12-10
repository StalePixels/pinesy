#include "runner.h"

#include "core.h"
#include "runwindow.h"

#include <QCoreApplication>
#include <QTimer>

MachineRunner::MachineRunner(QObject *parent)
	: QObject(parent)
{
}

MachineRunner *MachineRunner::instance()
{
	static MachineRunner *runner = new MachineRunner(QCoreApplication::instance());
	return runner;
}

MachineRunner *MachineRunner::create(QQmlEngine *, QJSEngine *)
{
	MachineRunner *runner = instance();
	QJSEngine::setObjectOwnership(runner, QJSEngine::CppOwnership);
	return runner;
}

bool MachineRunner::start(const QString &title, const QStringList &arguments, bool debug, int windowSize, bool takesMouse,
		bool mouse, bool piPaused)
{
	if (!m_running.isEmpty() || arguments.isEmpty())
		return false;
	m_running = title;
	Q_EMIT runningChanged();

	m_window = new RunWindow(windowSize);
	m_window->setTitle(title);
	connect(m_window, &RunWindow::pointerHeldChanged, this, [this](bool held) { setPointerHeld(held); });
	m_window->show();
	m_window->requestActivate();

	// pinesy_run() keeps its own loop; start it from the event loop, so the
	// action that started it returns first.
	QTimer::singleShot(0, this, [this, arguments, debug, takesMouse, mouse, piPaused] {
		run(arguments, debug, takesMouse, mouse, piPaused);
	});
	return true;
}

void MachineRunner::run(const QStringList &arguments, bool debug, bool takesMouse, bool mouse, bool piPaused)
{
	m_window->prepare();
	const int code = pinesy_core_run(Core::instance()->handle(), Core::toJson(arguments).constData(),
			debug ? 1 : 0, takesMouse ? 1 : 0, mouse ? 1 : 0, piPaused ? 1 : 0, m_window->host());

	const QString title = m_running;
	const QString errors = m_window->errors().join(QString()).trimmed();
	m_window->closeAfterRun();
	m_window->deleteLater();
	m_window = nullptr;
	setPointerHeld(false);
	m_running.clear();
	Q_EMIT runningChanged();

	if (m_quitAfterRun) {
		QCoreApplication::quit();
		return;
	}
	Q_EMIT finished(title, code, code != 0 ? errors : QString());
}

void MachineRunner::stop()
{
	pinesy_request_exit();
}

void MachineRunner::reset(bool hard)
{
	pinesy_reset(hard ? 1 : 0);
}

void MachineRunner::togglePointer()
{
	pinesy_toggle_pointer();
}

void MachineRunner::setPointerHeld(bool held)
{
	if (held == m_pointerHeld)
		return;
	m_pointerHeld = held;
	Q_EMIT pointerHeldChanged();
}

bool MachineRunner::quitWhenStopped()
{
	if (m_running.isEmpty())
		return false;
	m_quitAfterRun = true;
	pinesy_request_exit();
	return true;
}
