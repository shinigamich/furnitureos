// SPDX-License-Identifier: AGPL-3.0-only
#include "joint_inspector.hpp"

#include "fos/app/joint_rows.hpp"
#include "fos/app/session.hpp"
#include "joint_dialog.hpp"

#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace fos::app::gui {

JointsBox::JointsBox(Session& session, std::string itemId, QWidget* parent)
    : QGroupBox(tr("Joints"), parent), session_(session), itemId_(std::move(itemId)) {
    setObjectName(QStringLiteral("jointsBox"));
    auto* layout = new QVBoxLayout(this);
    const auto rows = itemJointRows(session_.project(), session_.resolved(), itemId_);
    if (rows.empty()) layout->addWidget(new QLabel(tr("No joints. Use \"Connect panels…\" to add connectors."), this));
    auto* grid = new QGridLayout;
    int r = 0;
    for (const auto& row : rows) {
        auto* label = new QLabel(row.status.isEmpty() ? row.text : row.text + QStringLiteral("\n⚠ ") + row.status, this);
        label->setWordWrap(true);
        label->setToolTip(QString::fromStdString(row.jointId));
        grid->addWidget(label, r, 0);
        auto* show = new QPushButton(tr("Show"), this);
        show->setToolTip(tr("Select both panels of the joint"));
        grid->addWidget(show, r, 1);
        auto* remove = new QPushButton(tr("Remove"), this);
        grid->addWidget(remove, r, 2);
        const std::string other = row.otherItem, id = row.jointId;
        connect(show, &QPushButton::clicked, this, [this, other] {
            Selection sel;
            sel.itemId = itemId_;
            if (other != itemId_) sel.extraItemIds = {other};
            session_.setSelection(sel);
        });
        connect(remove, &QPushButton::clicked, this, [this, id] {
            if (auto res = session_.execute(project::commands::removeJoint(id)); !res)
                QMessageBox::warning(this, tr("Remove joint"), QString::fromStdString(res.error().message));
        });
        ++r;
    }
    layout->addLayout(grid);
    auto* connectButton = new QPushButton(tr("Connect panels…"), this);
    layout->addWidget(connectButton);
    connect(connectButton, &QPushButton::clicked, this, [this] {
        const auto items = session_.selection().allItems();
        ConnectPanelsDialog dialog(session_, items.size() >= 2 ? items : std::vector<std::string>{}, window());
        dialog.exec();
    });
}

} // namespace fos::app::gui
