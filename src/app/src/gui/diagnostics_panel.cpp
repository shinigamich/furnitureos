// SPDX-License-Identifier: AGPL-3.0-only
#include "diagnostics_panel.hpp"

#include "enum_text.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/app/worktop_form.hpp"
#include "theme_manager.hpp"

#include <QHeaderView>

namespace fos::app::gui {
namespace {
constexpr int kPartRole = Qt::UserRole;
constexpr int kItemRole = Qt::UserRole + 1;

QColor severityColor(core::Severity s) {
    switch (s) {
    // Readable in light and dark themes (ThemeManager status colours).
    case core::Severity::Error: return ThemeManager::instance().errorText();
    case core::Severity::Warning: return ThemeManager::instance().warningText();
    case core::Severity::Info: break;
    }
    return ThemeManager::instance().mutedText();
}
} // namespace

DiagnosticsPanel::DiagnosticsPanel(Session& session, QWidget* parent) : QTreeWidget(parent), session_(session) {
    setObjectName(QStringLiteral("diagnostics"));
    setRootIsDecorated(false);
    setColumnCount(5);
    setHeaderLabels({tr("Severity"), tr("Source"), tr("Message"), tr("Entity"), tr("Code")});
    header()->setSectionResizeMode(2, QHeaderView::Stretch);
    header()->setStretchLastSection(false);
    setWordWrap(true);
    setToolTip(tr("Some messages from the engineering core are in English."));
    connect(&session_, &Session::projectChanged, this, &DiagnosticsPanel::rebuild);
    connect(&session_, &Session::validationChanged, this, &DiagnosticsPanel::rebuild);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &DiagnosticsPanel::rebuild);
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const std::string part = item->data(0, kPartRole).toString().toStdString();
        const std::string owner = item->data(0, kItemRole).toString().toStdString();
        if (!part.empty()) session_.selectPart(part);
        else if (!owner.empty()) session_.selectItem(owner);
    });
    rebuild();
}

void DiagnosticsPanel::rebuild() {
    clear();
    std::vector<DiagnosticRow> rows;
    if (const project::Resolved* r = session_.resolved()) {
        rows = diagnosticRows(*r, session_.validationReport());
        for (auto& row : kitchenDiagnosticRows(session_.project())) rows.push_back(std::move(row));
    } else if (!session_.resolveError().empty()) {
        rows.push_back({core::Severity::Error, DiagnosticSource::Generation, "project.structure",
                        session_.resolveError(), {}, {}, {}});
    }
    for (const auto& row : rows) {
        auto* item = new QTreeWidgetItem(this);
        item->setText(0, severityText(row.severity));
        item->setForeground(0, severityColor(row.severity));
        if (row.severity == core::Severity::Info) // notes recede: the whole row in the muted colour
            for (int c = 1; c < columnCount(); ++c) item->setForeground(c, severityColor(row.severity));
        item->setText(1, row.source == DiagnosticSource::Generation ? tr("Generation")
                         : isEngineeringFinding(row)                ? tr("Engineering (heuristic)")
                                                                    : tr("Validation"));
        item->setText(2, engineText(row.message));
        item->setToolTip(2, engineText(row.message));
        item->setText(3, QString::fromStdString(row.partId.empty() ? row.entityId : row.partId));
        item->setText(4, QString::fromStdString(row.code));
        item->setData(0, kPartRole, QString::fromStdString(row.partId));
        item->setData(0, kItemRole, QString::fromStdString(row.itemId));
    }
    resizeColumnToContents(0);
    resizeColumnToContents(1);
    summary_ = summarize(rows);
    emit summaryChanged();
}

} // namespace fos::app::gui
