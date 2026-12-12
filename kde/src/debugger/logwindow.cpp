// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "logwindow.h"

#include "debugger.h"
#include "debuggerview.h"

#include "pinesy.h"

#include <QFrame>
#include <QVBoxLayout>

namespace Debugger {

LogWindow::LogWindow(QWidget *parent)
{
	setWindowTitle(QStringLiteral("Debug: Machine Log"));
	placeBeside(parent, 800, 400);

	QFrame *mainWindowFrame = new QFrame(this);

	m_logView = new DebuggerView(PINESY_DEBUG_LOG, this);

	QVBoxLayout *vLayout = new QVBoxLayout(mainWindowFrame);
	vLayout->setSpacing(3);
	vLayout->setContentsMargins(2, 2, 2, 2);
	vLayout->addWidget(m_logView);

	setCentralWidget(mainWindowFrame);
}

LogWindow::~LogWindow()
{
}

void LogWindow::restoreConfiguration(const XmlNode &node)
{
	WindowQt::restoreConfiguration(node);

	m_logView->restoreConfigurationFromNode(node);
}

void LogWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);

	m_logView->saveConfigurationToNode(node);
}

} // namespace Debugger
