// license:BSD-3-Clause
// copyright-holders:Andrew Gardner, D. Rimron-Soutter
//
// The Devices Window: the machine's devices, as a tree from the root
// device, with each device's tag and name. Activating a device opens its
// Device Information Window.

#pragma once

#include "windowqt.h"

class QStandardItemModel;
class QTreeView;

namespace Debugger {

class DevicesWindow : public WindowQt
{
	Q_OBJECT

public:
	static constexpr int Type = 6;

	// parent: the window it is opened from, which it is placed beside
	explicit DevicesWindow(QWidget *parent = nullptr);
	~DevicesWindow() override;

protected:
	void saveConfigurationToNode(XmlNode &node) override;

private Q_SLOTS:
	void activated(const QModelIndex &index);

private:
	QTreeView *m_devicesView = nullptr;
	QStandardItemModel *m_devicesModel = nullptr;
};

} // namespace Debugger
