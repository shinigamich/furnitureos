// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Joints" group of the panel inspector: the saved joints of a panel item with their state
/// (generated or the resolve diagnostic), Show (highlights both panels), Remove, More (Edit
/// pattern…, Same on the opposite end, Mirror to the symmetric panel) and "Connect panels…".
#include <QGroupBox>

#include <string>

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class JointsBox : public QGroupBox {
    Q_OBJECT
public:
    JointsBox(Session& session, std::string itemId, QWidget* parent = nullptr);

private:
    Session& session_;
    std::string itemId_;
};

} // namespace fos::app::gui
