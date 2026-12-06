#include "errorviewer.h"

#include "pinesy.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextCursor>

ErrorViewer::ErrorViewer(QObject *parent)
	: QObject(parent)
{
}

ErrorViewer *ErrorViewer::instance()
{
	static ErrorViewer *viewer = new ErrorViewer(QCoreApplication::instance());
	return viewer;
}

ErrorViewer *ErrorViewer::create(QQmlEngine *, QJSEngine *)
{
	ErrorViewer *viewer = instance();
	QJSEngine::setObjectOwnership(viewer, QJSEngine::CppOwnership);
	return viewer;
}

void ErrorViewer::start()
{
	if (pinesy_stderr_capture())
		pinesy_stderr_listen(&ErrorViewer::listener, nullptr);
}

// The engine calls on its capture thread; the piece goes to the main
// thread's event loop, which MAME's pump also runs while a machine runs.
void ErrorViewer::listener(void *, const char *text, int length, unsigned long long total)
{
	const QByteArray piece(text, length);
	QMetaObject::invokeMethod(instance(), [piece, total] { instance()->add(piece, total); }, Qt::QueuedConnection);
}

void ErrorViewer::show()
{
	if (!m_window) {
		auto *window = new QPlainTextEdit;
		window->setAttribute(Qt::WA_DeleteOnClose);
		window->setWindowTitle(i18nc("@title:window", "Error Viewer"));
		window->setReadOnly(true);
		window->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
		window->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
		window->setLineWrapMode(QPlainTextEdit::WidgetWidth);
		window->resize(720, 420);
		m_window = window;
		reload();
	}
	m_window->show();
	m_window->raise();
	m_window->activateWindow();
}

// Shows the engine's kept text, in place of what the window has.
void ErrorViewer::reload()
{
	QByteArray text;
	m_shown = pinesy_stderr_text([](void *context, const char *kept) { *static_cast<QByteArray *>(context) = kept; }, &text);
	m_window->setPlainText(QString::fromUtf8(text));
	m_window->moveCursor(QTextCursor::End);
	m_window->verticalScrollBar()->setValue(m_window->verticalScrollBar()->maximum());
}

// A piece the window's text already has, from a reload after the piece
// came, is left out. When the window's text grows past the engine's
// limit, it reloads, so it keeps no more than the engine does.
void ErrorViewer::add(const QByteArray &piece, unsigned long long total)
{
	if (!m_window || total <= m_shown)
		return;
	const qsizetype count = qsizetype(qMin<unsigned long long>(total - m_shown, piece.size()));
	m_shown = total;
	m_window->moveCursor(QTextCursor::End);
	m_window->insertPlainText(QString::fromUtf8(piece.right(count)));
	if (m_window->document()->characterCount() > PINESY_STDERR_LIMIT) {
		reload();
		return;
	}
	m_window->verticalScrollBar()->setValue(m_window->verticalScrollBar()->maximum());
}
