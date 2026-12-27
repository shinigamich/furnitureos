// SPDX-License-Identifier: AGPL-3.0-only
// Material ▸ and Edge bands ▸ submenus of the context menu (one panel or one cabinet part) and
// Close with edge band ▸ (any selection).
#include "context_menu.hpp"

#include "fos/app/generated_text.hpp"
#include "fos/app/session.hpp"
#include "fos/project/panel_ops.hpp"

#include <QAction>
#include <QMenu>

namespace fos::app::gui {

void ContextMenuController::addPanelSubmenu(QMenu* menu, ContextAction which) {
    const project::Project& project = session_.project();
    const domain::Part* part = session_.findPart(plan_.partId);
    const auto& libs = project.libraries;

    if (which == ContextAction::CloseEdges) {
        QMenu* sub = menu->addMenu(tr("Close with edge band"));
        sub->setObjectName(QStringLiteral("ctxCloseEdgesMenu"));
        sub->menuAction()->setObjectName(QStringLiteral("ctxCloseEdges"));
        sub->setToolTipsVisible(true);
        const std::pair<project::EdgeFilter, QString> filters[] = {
            {project::EdgeFilter::Visible, tr("Open visible edges")}, {project::EdgeFilter::All, tr("All open edges")}};
        for (const auto& [filter, title] : filters) {
            QMenu* bands = sub->addMenu(title);
            const QString key = filter == project::EdgeFilter::Visible ? QStringLiteral("visible") : QStringLiteral("all");
            bands->menuAction()->setObjectName(QStringLiteral("ctxCloseEdges:") + key);
            bands->menuAction()->setToolTip(filter == project::EdgeFilter::Visible
                                                ? tr("Edges without a band that no other part covers")
                                                : tr("Every edge without a band, also those against another part"));
            for (const auto& b : libs.edgeBands) {
                QAction* a = bands->addAction(
                    tr("%1 (%2 mm)").arg(generatedText(b.name), QString::number(b.thickness)));
                a->setObjectName(QStringLiteral("ctxCloseEdges:%1:%2").arg(key, QString::fromStdString(b.id.str())));
                connect(a, &QAction::triggered, this, [this, f = filter, id = b.id.str()] {
                    runCommand(tr("Close with edge band"), closeEdgesCommand(session_, id, f));
                });
            }
        }
        return;
    }

    if (which == ContextAction::Material) {
        QMenu* sub = menu->addMenu(tr("Material"));
        sub->setObjectName(QStringLiteral("ctxMaterialMenu"));
        sub->menuAction()->setObjectName(QStringLiteral("ctxMaterial"));
        for (const auto& m : libs.materials) {
            QAction* a = sub->addAction(
                tr("%1 (%2 mm)").arg(generatedText(m.name), QString::number(m.thickness)));
            a->setObjectName(QStringLiteral("ctxMaterial:") + QString::fromStdString(m.id.str()));
            a->setCheckable(true);
            a->setChecked(part != nullptr && part->material == m.id);
            connect(a, &QAction::triggered, this, [this, id = m.id.str()] {
                runCommand(tr("Material"), contextMaterialCommand(session_.project(), plan_, id));
            });
        }
        return;
    }

    QMenu* sub = menu->addMenu(tr("Edge bands"));
    sub->setObjectName(QStringLiteral("ctxEdgeBandsMenu"));
    sub->menuAction()->setObjectName(QStringLiteral("ctxEdgeBands"));
    auto apply = [this](EdgeBandChange change) {
        runCommand(tr("Edge bands"), contextEdgeBandCommand(session_.project(), plan_, change));
    };
    auto bandText = [](const domain::EdgeBand& b) {
        return tr("%1 (%2 mm)").arg(generatedText(b.name), QString::number(b.thickness));
    };
    QMenu* all = sub->addMenu(tr("All edges"));
    all->menuAction()->setObjectName(QStringLiteral("ctxEdgeAll"));
    for (const auto& b : libs.edgeBands) {
        QAction* a = all->addAction(bandText(b));
        a->setObjectName(QStringLiteral("ctxEdgeAll:") + QString::fromStdString(b.id.str()));
        connect(a, &QAction::triggered, this, [apply, id = b.id.str()] {
            apply({EdgeBandChange::Scope::All, domain::EdgeSide::L1, id});
        });
    }
    all->setEnabled(!libs.edgeBands.empty());
    QAction* none = sub->addAction(tr("No edge bands (raw edges)"));
    none->setObjectName(QStringLiteral("ctxEdgeNone"));
    connect(none, &QAction::triggered, this, [apply] { apply({EdgeBandChange::Scope::All, domain::EdgeSide::L1, {}}); });
    sub->addSeparator();
    const std::pair<domain::EdgeSide, QString> sides[] = {
        {domain::EdgeSide::L1, tr("Long edge L1")}, {domain::EdgeSide::L2, tr("Long edge L2")},
        {domain::EdgeSide::W1, tr("Short edge W1")}, {domain::EdgeSide::W2, tr("Short edge W2")}};
    for (const auto& [side, title] : sides) {
        const QString key = QString::fromLatin1(domain::toString(side));
        const std::optional<domain::EdgeBandId> current = part ? part->edge(side) : std::nullopt;
        QMenu* one = sub->addMenu(title);
        one->menuAction()->setObjectName(QStringLiteral("ctxEdge:") + key);
        for (const auto& b : libs.edgeBands) {
            QAction* a = one->addAction(bandText(b));
            a->setObjectName(QStringLiteral("ctxEdge:%1:%2").arg(key, QString::fromStdString(b.id.str())));
            a->setCheckable(true);
            a->setChecked(current && *current == b.id);
            connect(a, &QAction::triggered, this,
                    [apply, s = side, id = b.id.str()] { apply({EdgeBandChange::Scope::One, s, id}); });
        }
        QAction* raw = one->addAction(tr("Raw (no band)"));
        raw->setObjectName(QStringLiteral("ctxEdge:%1:raw").arg(key));
        raw->setCheckable(true);
        raw->setChecked(part != nullptr && !current);
        connect(raw, &QAction::triggered, this, [apply, s = side] { apply({EdgeBandChange::Scope::One, s, {}}); });
    }
}

} // namespace fos::app::gui
