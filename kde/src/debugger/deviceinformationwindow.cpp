// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
#include "deviceinformationwindow.h"

#include "debugger.h"
#include "memorywindow.h"

#include "pinesy.h"

#include <QFrame>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QStandardItemModel>
#include <QTableView>
#include <QVBoxLayout>

namespace Debugger {

DeviceInformationWindow::DeviceInformationWindow(const QString &tag, QWidget *parent)
{
	placeBeside(parent, 600, 400);

	if (!tag.isEmpty())
		setDevice(tag);
}

DeviceInformationWindow::~DeviceInformationWindow()
{
}

void DeviceInformationWindow::setDevice(const QString &tag)
{
	m_tag = tag;
	fillDeviceInformation();
}

void DeviceInformationWindow::openAddressSpace(const QModelIndex &index)
{
	MemoryWindow *foo = new MemoryWindow(this);
	foo->selectSpace(m_tag, m_spaces.value(index.row()));
	foo->show();
}

void DeviceInformationWindow::restoreConfiguration(const XmlNode &node)
{
	WindowQt::restoreConfiguration(node);

	setDevice(node.string(QStringLiteral("device-tag"), QStringLiteral(":")));
}

void DeviceInformationWindow::saveConfigurationToNode(XmlNode &node)
{
	WindowQt::saveConfigurationToNode(node);

	node.set(QStringLiteral("type"), Type);
	node.set(QStringLiteral("device-tag"), m_tag);
}

void DeviceInformationWindow::fillDeviceInformation()
{
	const QByteArray tag = m_tag.toUtf8();
	const QJsonObject device = json([&tag](auto fn, void *context) { pinesy_debug_device(tag.constData(), fn, context); }).toObject();
	m_tag = device.value(QLatin1String("tag")).toString(m_tag);

	setWindowTitle(QStringLiteral("Debug: Device %1").arg(m_tag));

	QFrame *mainWindowFrame = new QFrame(this);
	QVBoxLayout *vLayout = new QVBoxLayout(mainWindowFrame);
	vLayout->setObjectName(QStringLiteral("vlayout"));
	vLayout->setSpacing(3);
	vLayout->setContentsMargins(2, 2, 2, 2);

	QFrame *primaryFrame = new QFrame(mainWindowFrame);
	primaryFrame->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
	QGridLayout *gl1 = new QGridLayout(primaryFrame);
	gl1->addWidget(new QLabel(QStringLiteral("Tag"), primaryFrame), 0, 0);
	gl1->addWidget(new QLabel(m_tag, primaryFrame), 0, 1);
	gl1->addWidget(new QLabel(QStringLiteral("Name"), primaryFrame), 1, 0);
	gl1->addWidget(new QLabel(device.value(QLatin1String("name")).toString(), primaryFrame), 1, 1);
	gl1->addWidget(new QLabel(QStringLiteral("Shortname"), primaryFrame), 2, 0);
	gl1->addWidget(new QLabel(device.value(QLatin1String("shortname")).toString(), primaryFrame), 2, 1);

	int cpos = 3;
	const QJsonArray interfaces = device.value(QLatin1String("interfaces")).toArray();
	if (!interfaces.isEmpty()) {
		gl1->addWidget(new QLabel(QStringLiteral("Interfaces"), primaryFrame), cpos, 0);
		for (const QJsonValue &intf : interfaces)
			gl1->addWidget(new QLabel(intf.toString(), primaryFrame), cpos++, 1);
	}

	vLayout->addWidget(primaryFrame);

	m_spaces.clear();
	const QJsonArray spaces = device.value(QLatin1String("spaces")).toArray();
	if (!spaces.isEmpty()) {
		QStandardItemModel *model = new QStandardItemModel(0, 6, mainWindowFrame);
		model->setHorizontalHeaderLabels({ QStringLiteral("Name"), QStringLiteral("Data width"), QStringLiteral("Address width"),
				QStringLiteral("Address shift"), QStringLiteral("Alignment"), QStringLiteral("Endianness") });
		QStringList numbers;
		for (const QJsonValue &value : spaces) {
			const QJsonObject space = value.toObject();
			const int index = space.value(QLatin1String("index")).toInt();
			m_spaces.append(index);
			numbers.append(QString::number(index));
			QList<QStandardItem *> row;
			row.append(new QStandardItem(space.value(QLatin1String("name")).toString()));
			for (const char *key : { "data_width", "address_width", "address_shift", "alignment" }) {
				QStandardItem *item = new QStandardItem();
				item->setData(space.value(QLatin1String(key)).toInt(), Qt::DisplayRole);
				row.append(item);
			}
			row.append(new QStandardItem(space.value(QLatin1String("endianness")).toString()));
			for (QStandardItem *item : row)
				item->setEditable(false);
			model->appendRow(row);
		}
		model->setVerticalHeaderLabels(numbers);

		QFrame *f = new QFrame(mainWindowFrame);
		f->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
		QVBoxLayout *vb = new QVBoxLayout(f);
		vb->addWidget(new QLabel(QStringLiteral("Address spaces")));
		QTableView *t = new QTableView;
		t->setModel(model);
		connect(t, &QTableView::doubleClicked, this, &DeviceInformationWindow::openAddressSpace);
		vb->addWidget(t);
		vLayout->addWidget(f);
	}

	vLayout->addStretch();

	setCentralWidget(mainWindowFrame);
}

} // namespace Debugger
