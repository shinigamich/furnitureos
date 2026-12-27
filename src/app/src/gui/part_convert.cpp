// SPDX-License-Identifier: AGPL-3.0-only
#include "part_convert.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/part_editing.hpp"

#include <QAction>
#include <QCoreApplication>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QStatusBar>

namespace fos::app::gui {
namespace {

class PartConvertText {
    Q_DECLARE_TR_FUNCTIONS(PartConvertText)
};

QStatusBar* statusBarOf(QWidget* w) {
    for (QObject* o = w; o != nullptr; o = o->parent())
        if (auto* m = qobject_cast<QMainWindow*>(o)) return m->statusBar();
    return nullptr;
}

} // namespace

bool runConvertToPanels(QWidget* parent, Session& session, const std::string& itemId) {
    auto r = convertToPanels(session, itemId);
    if (!r) {
        if (QStatusBar* bar = statusBarOf(parent))
            bar->showMessage(PartConvertText::tr("Convert to panels refused: %1").arg(engineText(r.error().message)),
                             10000);
        QMessageBox::warning(parent, PartConvertText::tr("Convert to panels"), engineText(r.error().message));
        return false;
    }
    if (QStatusBar* bar = statusBarOf(parent)) bar->showMessage(convertReport(r.value()), 10000);
    return true;
}

bool offerConvertToPanels(QWidget* parent, Session& session, const std::string& itemId) {
    QMessageBox box(QMessageBox::Question, PartConvertText::tr("Convert to panels"),
                    PartConvertText::tr("This part belongs to a template cabinet — convert to panels to edit it freely?"),
                    QMessageBox::Yes | QMessageBox::No, parent);
    box.setObjectName(QStringLiteral("convertToPanelsOffer"));
    box.setInformativeText(PartConvertText::tr(
        "The cabinet becomes a group of free panels with exactly the same sizes, edge bands, machining and "
        "fittings, so the cut list does not change. Its template parameters are no longer available "
        "(Undo restores them)."));
    box.setDefaultButton(QMessageBox::Yes);
    if (box.exec() != QMessageBox::Yes) return false;
    return runConvertToPanels(parent, session, itemId);
}

QAction* addConvertToPanelsAction(QMenu* menu, Session& session, QWidget* window, QList<QAction*>& allActions) {
    auto* action = new QAction(PartConvertText::tr("Convert to &panels"), window);
    action->setObjectName(QStringLiteral("actionConvertToPanels"));
    action->setToolTip(PartConvertText::tr("Turn the selected cabinet into a group of free panels, one per part, so "
                                           "every part can be moved, resized or deleted by hand (Explode)"));
    action->setStatusTip(action->toolTip());
    QObject::connect(action, &QAction::triggered, window, [&session, window] {
        const std::string id = convertibleSelection(session);
        if (!id.empty()) runConvertToPanels(window, session, id);
    });
    const auto update = [action, &session] { action->setEnabled(!convertibleSelection(session).empty()); };
    QObject::connect(&session, &Session::selectionChanged, action, update);
    QObject::connect(&session, &Session::projectChanged, action, update);
    update();
    window->addAction(action);
    if (menu != nullptr) menu->addAction(action);
    allActions << action;
    return action;
}

} // namespace fos::app::gui
