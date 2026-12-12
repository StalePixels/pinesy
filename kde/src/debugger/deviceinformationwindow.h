// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The Device Information Window: one device's tag, name, short name and
// interfaces, and its address spaces. A double click on a space opens a
// Memory Window on it.

#pragma once

#include "windowqt.h"

#include <QList>

namespace Debugger {

class DeviceInformationWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 7;

	// tag: the device, empty for the one the layout names; parent: the
	// window it is opened from, which it is placed beside
	explicit DeviceInformationWindow(const QString &tag = QString(), QWidget *parent = nullptr);
	~DeviceInformationWindow() override;

	// The device with the tag, or the root device.
	void setDevice(const QString &tag);

	void restoreConfiguration(const XmlNode &node) override;

protected:
	void saveConfigurationToNode(XmlNode &node) override;

private Q_SLOTS:
	void openAddressSpace(const QModelIndex &index);

private:
	void fillDeviceInformation();

	QString m_tag;
	// the space numbers, in the order of the table's rows
	QList<int> m_spaces;
};

} // namespace Debugger
