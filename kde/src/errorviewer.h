// The Error Viewer: a window with everything the app writes to stderr,
// from its start (pinesy_stderr_capture in pinesy.h). MAME's messages,
// the nextpi card's and its Pi's (QEMU's) all go there. The window is
// read-only; its text can be selected and copied. It shows new text as
// it comes, and scrolls to the end.

#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>

class QPlainTextEdit;

class ErrorViewer : public QObject
{
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON

public:
	static ErrorViewer *instance();
	static ErrorViewer *create(QQmlEngine *, QJSEngine *);

	// Starts keeping stderr, at the start of the app. A headless run
	// does not call it, and keeps stderr as it is.
	static void start();

	// Opens the window, or brings it to the front.
	Q_INVOKABLE void show();

private:
	explicit ErrorViewer(QObject *parent = nullptr);
	static void listener(void *context, const char *text, int length, unsigned long long total);
	void reload();
	void add(const QByteArray &piece, unsigned long long total);

	// the open window; null while it is closed
	QPointer<QPlainTextEdit> m_window;
	// the engine's total at the end of the text the window shows
	unsigned long long m_shown = 0;
};
