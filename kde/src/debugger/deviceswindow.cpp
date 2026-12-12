// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "deviceswindow.h"

#include "debugger.h"
#include "deviceinformationwindow.h"

#include "pinesy.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStandardItemModel>
#include <QTreeView>

namespace Debugger {

namespace {

// The role that holds a device's full tag.
constexpr int TagRole = Qt::UserRole + 1;

// A device's row, its tag (the root device's is <root>) and its name, with
// its children's rows under it.
QList<QStandardItem *> deviceRow(const QJsonObject &device, bool root)
{
	QStandardItem *tag = new QStandardItem(root ? QStringLiteral("<root>") : device.value(QLatin1String("basetag")).toString());
	QStandardItem *name = new QStandardItem(device.value(QLatin1String("name")).toString());
	for (QStandardItem *item : { tag, name }) {
		item->setEditable(false);
		item->setData(device.value(QLatin1String("tag")).toString(), TagRole);
	}
	const QJsonArray children = device.value(QLatin1String("children")).toArray();
	for (const QJsonValue &child : children)
		tag->appendRow(deviceRow(child.toObject(), false));
	return { tag, name };
}

} // namespace

DevicesWindow::DevicesWindow(QWidget *parent)
{
	setWindowTitle(QStringLiteral("Debug: All Devices"));
	placeBeside(parent, 600, 400);

	m_devicesModel = new QStandardItemModel(this);
	m_devicesModel->setHorizontalHeaderLabels({ QStringLiteral("Tag"), QStringLiteral("Name") });
	const QJsonObject root = json([](auto fn, void *context) { pinesy_debug_devices(fn, context); }).toObject();
	if (root.contains(QLatin1String("tag")))
		m_devicesModel->appendRow(deviceRow(root, true));

	m_devicesView = new QTreeView(this);
	m_devicesView->setModel(m_devicesModel);
	m_devicesView->expandAll();
	m_devicesView->resizeColumnToContents(0);
	connect(m_devicesView, &QTreeView::activated, this, &DevicesWindow::activated);
	setCentralWidget(m_devicesView);
}

DevicesWindow::~DevicesWindow()
{
}

void DevicesWindow::activated(const QModelIndex &index)
{
	(new DeviceInformationWindow(index.data(TagRole).toString(), this))->show();
}

void DevicesWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);
}

} // namespace Debugger
