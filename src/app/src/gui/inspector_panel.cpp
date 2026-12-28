// SPDX-License-Identifier: AGPL-3.0-only
#include "inspector_panel.hpp"
#include <QAction>
#include <QMainWindow>
#include "fos/project/explode.hpp"
#include "theme_manager.hpp"

#include "collapsible_section.hpp"
#include "enum_text.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/generated_text.hpp"
#include "fos/app/group_actions.hpp"
#include "group_controller.hpp"
#include "fos/app/session.hpp"
#include "fos/app/contour_rows.hpp"
#include "fos/core/units.hpp"
#include "fos/domain/model.hpp"
#include "interior_editor.hpp"
#include "joint_inspector.hpp"
#include "panel_ops_properties.hpp"
#include "bend_editor.hpp"
#include "profile_editor.hpp"
#include "shape_editor.hpp"

#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace fos::app::gui {

QLabel* makeErrorLabel(QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setWordWrap(true);
    setTextRole(label, TextRole::Error);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->hide();
    return label;
}

void showError(QLabel* label, const QString& message) {
    if (!label) return;
    label->setText(message);
    label->setVisible(!message.isEmpty());
}

namespace {
QString mm(double v) { return QString::fromStdString(core::formatLength(v)); }
} // namespace

InspectorPanel::InspectorPanel(Session& session, QWidget* parent) : QScrollArea(parent), session_(session) {
    setObjectName(QStringLiteral("inspector"));
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(&session_, &Session::projectChanged, this, &InspectorPanel::rebuild);
    connect(&session_, &Session::selectionChanged, this, &InspectorPanel::rebuild);
    rebuild();
}

void InspectorPanel::setMultiSelectionActions(QList<QAction*> actions) {
    multiActions_ = std::move(actions);
    rebuild();
}

void InspectorPanel::rebuild() {
    // The editor that triggered a change may still be inside its signal: delete later.
    if (QWidget* old = takeWidget()) old->deleteLater();
    editors_.clear();
    groupBuilt_ = false;
    cabinetTabs_ = nullptr;
    interior_ = nullptr;
    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    const Selection& sel = session_.selection();
    // A whole group selected: its parameters come first (the group is what is being edited).
    const bool wholeGroup = sel.partIds.empty() && !selectedGroup(session_.project(), sel.allItems()).empty();
    if (wholeGroup) buildGroup(layout);
    if (const auto items = sel.allItems(); items.size() > 1) {
        // Multi-selection: the common editing tools; the property editors work on one item.
        auto* box = new QGroupBox(tr("%1 items selected").arg(items.size()), content);
        box->setObjectName(QStringLiteral("multiSelection"));
        auto* boxLayout = new QVBoxLayout(box);
        for (QAction* action : multiActions_) {
            auto* button = new QToolButton(box);
            button->setDefaultAction(action);
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
            button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            boxLayout->addWidget(button);
        }
        auto* hint = new QLabel(tr("Ctrl+click an item to add it to or remove it from the selection. Align uses the "
                                   "first selected item as reference."),
                                box);
        hint->setWordWrap(true);
        boxLayout->addWidget(hint);
        // Under the group's parameters the editing tools start folded.
        layout->addWidget(wholeGroup ? collapsibleSection(box, QStringLiteral("multiSelection"), false) : box);
    } else if (const project::Item* owner = session_.project().findItem(sel.itemId);
               sel.partIds.size() == 1 && owner != nullptr && owner->panel() != nullptr) {
        buildPanelItem(layout, sel.itemId); // a free panel (also one of a converted cabinet): full Properties
    } else if (owner != nullptr && owner->isProfile() && sel.partIds.size() <= 1) {
        buildProfileItem(layout, sel.itemId); // a profile (ADR-0010): its one part is the item
    } else if (sel.partIds.size() == 1) {
        buildPart(layout, sel.partIds.front());
    } else if (sel.partIds.size() > 1) {
        layout->addWidget(new QLabel(tr("%1 parts selected.").arg(sel.partIds.size()), content));
    } else if (const project::Item* item = session_.project().findItem(sel.itemId)) {
        if (item->isCabinet()) buildCabinet(layout, sel.itemId);
        else if (item->isProfile()) buildProfileItem(layout, sel.itemId);
        else buildPanelItem(layout, sel.itemId);
    } else {
        auto* hint = new QLabel(tr("Select a cabinet or a part in the project browser or the 3D view."), content);
        hint->setWordWrap(true);
        layout->addWidget(hint);
    }
    if (!wholeGroup &&
        (session_.project().findItem(sel.itemId) == nullptr || sel.allItems().size() > 1 || !sel.partIds.empty()))
        buildGroup(layout); // a single item shows it under its name (buildNameEditor)
    layout->addStretch(1);
    setWidget(content);
}

bool InspectorPanel::run(const project::Command& command, QLabel* errorLabel) {
    auto r = session_.execute(command);
    if (!r) {
        showError(errorLabel, engineText(r.error().message));
        return false;
    }
    return true;
}

void InspectorPanel::buildNameEditor(QVBoxLayout* layout, const std::string& itemId) {
    const project::Item* item = session_.project().findItem(itemId);
    const auto* cab = item->cabinet();
    const QString heading = item->isProfile()    ? tr("Profile")
                            : !item->isCabinet() ? tr("Panel")
                            : cab && cab->desk   ? tr("Desk / table")
                                                 : tr("Cabinet");
    auto* box = new QGroupBox(heading, layout->parentWidget());
    auto* form = new QFormLayout(box);
    auto* name = new QLineEdit(QString::fromStdString(item->name()), box);
    name->setObjectName(QStringLiteral("itemName"));
    auto* error = makeErrorLabel(box);
    form->addRow(tr("Name:"), name);
    form->addRow(error);
    form->addRow(tr("Id:"), new QLabel(QString::fromStdString(itemId), box));
    connect(name, &QLineEdit::editingFinished, this, [this, itemId, name, error] {
        const std::string text = name->text().trimmed().toStdString();
        const project::Item* current = session_.project().findItem(itemId);
        if (!current || text == current->name()) return;
        run(project::commands::renameItem(itemId, text), error);
    });
    layout->addWidget(box);
    buildGroup(layout);
}

void InspectorPanel::buildParameters(QVBoxLayout* layout, const std::string& itemId,
                                     const std::vector<ParameterGroup>& groups, bool cabinet) {
    QWidget* parent = layout->parentWidget();
    auto* filter = new QLineEdit(filter_, parent);
    filter->setObjectName(QStringLiteral("parameterFilter"));
    filter->setPlaceholderText(tr("Filter parameters"));
    filter->setClearButtonEnabled(true);
    layout->addWidget(filter);
    auto* note = new QLabel(tr("Enter a number or an expression (e.g. “width / 2”) and press Enter."), parent);
    note->setWordWrap(true);
    setTextRole(note, TextRole::Muted);
    layout->addWidget(note);

    std::vector<std::pair<QWidget*, QString>> rowsForFilter;
    std::vector<std::pair<QWidget*, QString>> boxesForFilter; // a group without a match is hidden
    for (const auto& group : groups) {
        auto* box = new QGroupBox(kindTitle(group.kind), parent);
        auto* form = new QFormLayout(box);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        QString boxText;
        for (const auto& row : group.rows) {
            const QString name = QString::fromStdString(row.name);
            auto* field = new QWidget(box);
            auto* v = new QVBoxLayout(field);
            v->setContentsMargins(0, 0, 0, 0);
            v->setSpacing(1);
            auto* line = new QHBoxLayout;
            auto* edit = new QLineEdit(editText(row), field);
            edit->setObjectName(QStringLiteral("param:") + name);
            line->addWidget(edit, 1);
            const QString unit = unitSuffix(row.kind);
            if (!row.expression.empty()) line->addWidget(new QLabel(QStringLiteral("= ") + valueText(row), field));
            else if (!unit.isEmpty()) line->addWidget(new QLabel(unit, field));
            if (QToolButton* fx = makeBindButton(session_, itemId, row.name, field)) line->addWidget(fx); // groups
            if (cabinet && row.pinned) {
                auto* reset = new QPushButton(tr("Reset"), field);
                reset->setToolTip(tr("Pinned: overrides the standard formula. Reset restores it."));
                line->addWidget(reset);
                connect(reset, &QPushButton::clicked, this, [this, itemId, n = row.name] {
                    auto r = session_.execute(project::commands::resetParameter(itemId, n));
                    if (!r) showError(editors_[n].error, engineText(r.error().message));
                });
            }
            v->addLayout(line);
            auto* error = makeErrorLabel(field);
            v->addWidget(error);
            // The title in words, below it the name used in expressions.
            const QString title = parameterTitle(row.name);
            QString caption = title.toHtmlEscaped();
            const QString state = !row.derived ? QString() : row.pinned ? tr(" (pinned)") : tr(" (derived)");
            if (title != name && title.compare(name, Qt::CaseInsensitive) != 0)
                caption += QStringLiteral("<br><small>%1</small>").arg((name + state).toHtmlEscaped());
            else
                caption += state;
            auto* label = new QLabel(caption, box);
            label->setTextFormat(Qt::RichText);
            label->setWordWrap(true); // long titles must not squeeze the value field
            QString tip = descriptionText(row);
            if (row.derived && !row.pinned) tip += (tip.isEmpty() ? QString() : QStringLiteral("\n")) +
                                                   tr("Derived from other parameters; entering a value pins it.");
            label->setToolTip(tip);
            edit->setToolTip(tip);
            if (row.derived) {
                QFont f = label->font();
                f.setItalic(true);
                label->setFont(f);
            }
            form->addRow(label, field);
            editors_[row.name] = {edit, error};
            connect(edit, &QLineEdit::returnPressed, this, [this, itemId, n = row.name, edit] {
                commitParameter(itemId, n, edit);
            });
            const QString searched = title + QLatin1Char('\n') + name + QLatin1Char('\n') + descriptionText(row);
            boxText += searched + QLatin1Char('\n');
            rowsForFilter.emplace_back(field, searched);
            rowsForFilter.emplace_back(label, searched);
        }
        layout->addWidget(box);
        boxesForFilter.emplace_back(box, boxText);
    }
    auto apply = [this, rowsForFilter, boxesForFilter](const QString& text) {
        filter_ = text;
        const QString wanted = text.trimmed();
        for (const auto* list : {&rowsForFilter, &boxesForFilter})
            for (const auto& [w, n] : *list) w->setVisible(wanted.isEmpty() || n.contains(wanted, Qt::CaseInsensitive));
    };
    apply(filter_);
    connect(filter, &QLineEdit::textChanged, this, apply);
}

bool InspectorPanel::commitParameter(const std::string& itemId, const std::string& name, QLineEdit* editor) {
    auto r = applyParameterInput(session_, itemId, name, editor->text());
    if (!r) {
        // The project is unchanged; keep the typed text so the user can correct it.
        showError(editors_[name].error, engineText(r.error().message));
        return false;
    }
    return true;
}

bool InspectorPanel::submitParameter(const QString& name, const QString& text) {
    const auto it = editors_.find(name.toStdString());
    if (it == editors_.end() || !it->second.edit) return false;
    it->second.edit->setText(text);
    const std::string itemId = session_.selection().itemId;
    return commitParameter(itemId, name.toStdString(), it->second.edit);
}

InteriorEditor* InspectorPanel::interiorEditor() const { return interior_; }
QTabWidget* InspectorPanel::cabinetTabs() const { return cabinetTabs_; }

QString InspectorPanel::parameterError(const QString& name) const {
    const auto it = editors_.find(name.toStdString());
    if (it == editors_.end() || !it->second.error || it->second.error->isHidden()) return {};
    return it->second.error->text();
}

void InspectorPanel::buildPanelItem(QVBoxLayout* layout, const std::string& itemId) {
    buildNameEditor(layout, itemId);
    buildPlacement(layout, itemId);
    const project::Item* item = session_.project().findItem(itemId);
    buildParameters(layout, itemId, parameterGroups(item->panel()->panel), false);
    auto* props = new PanelPropertiesBox(session_, itemId, layout->parentWidget()); // role, material, edges, grain
    layout->addWidget(collapsibleSection(props, QStringLiteral("materialEdges")));
    layout->addWidget(collapsibleSection(props->machiningBox(), QStringLiteral("machining")));
    buildShape(layout, itemId, {});
    layout->addWidget(collapsibleSection(new BendEditor(session_, itemId, layout->parentWidget()), // ADR-0009
                                         QStringLiteral("bend"), false));
    layout->addWidget(collapsibleSection(new JointsBox(session_, itemId, layout->parentWidget()), // joints of the panel
                                         QStringLiteral("joints")));
}

void InspectorPanel::buildProfileItem(QVBoxLayout* layout, const std::string& itemId) {
    buildNameEditor(layout, itemId);
    buildPlacement(layout, itemId);
    layout->addWidget(collapsibleSection(new ProfileEditor(session_, itemId, layout->parentWidget()),
                                         QStringLiteral("profile")));
}

void InspectorPanel::buildShape(QVBoxLayout* layout, const std::string& itemId, const std::string& partId) {
    const auto target = contourTarget(session_.project(), itemId, partId);
    if (!target) return;
    layout->addWidget(collapsibleSection(new ShapeEditor(session_, *target, layout->parentWidget()),
                                         QStringLiteral("shape")));
}

void InspectorPanel::buildGroup(QVBoxLayout* layout) {
    const Selection& sel = session_.selection();
    if (groupBuilt_ || contextGroup(session_.project(), sel.allItems()).empty()) return;
    groupBuilt_ = true;
    // The group of the selection (or of the selected member): its own section, shown only then.
    auto* box = new QGroupBox(tr("Group"), layout->parentWidget());
    box->setObjectName(QStringLiteral("groupSection"));
    auto* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->addWidget(new GroupInspector(session_, box));
    layout->addWidget(collapsibleSection(box, QStringLiteral("group")));
}

ShapeEditor* InspectorPanel::shapeEditor() const { return widget() ? widget()->findChild<ShapeEditor*>() : nullptr; }

void InspectorPanel::buildPart(QVBoxLayout* layout, const std::string& partId) {
    const domain::Part* part = session_.findPart(partId);
    const project::Resolved* resolved = session_.resolved();
    if (!part || !resolved) return;
    const auto& model = resolved->model;
    auto* box = new QGroupBox(tr("Part (read-only, generated)"), layout->parentWidget());
    auto* form = new QFormLayout(box);
    auto label = [box](const QString& text) {
        auto* l = new QLabel(text, box);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->setWordWrap(true);
        return l;
    };
    form->addRow(tr("Name:"), label(QString::fromStdString(part->name)));
    form->addRow(tr("Id:"), label(QString::fromStdString(part->id.str())));
    form->addRow(tr("Role:"), label(roleText(part->role)));
    form->addRow(tr("Finished size:"),
                 label(tr("%1 × %2 × %3 mm").arg(mm(part->length), mm(part->width), mm(part->thickness))));
    const auto cut = domain::cutSize(*part, model);
    form->addRow(domain::hasShape(*part) ? tr("Cut size (blank):") : tr("Cut size:"),
                 label(tr("%1 × %2 mm").arg(mm(cut.length), mm(cut.width))));
    const domain::Material* material = model.findMaterial(part->material);
    form->addRow(tr("Material:"), label(material ? generatedText(material->name)
                                                 : tr("%1 (missing)").arg(QString::fromStdString(part->material.str()))));
    form->addRow(tr("Grain:"), label(grainText(part->grain)));
    const ShapeFacts facts = shapeFacts(*part);
    auto* shapeLabel = label(shapeSummary(facts));
    shapeLabel->setObjectName(QStringLiteral("partShape"));
    form->addRow(tr("Shape:"), shapeLabel);
    if (facts.shaped) {
        auto* area = label(tr("%1 mm² (%2 m²)").arg(QString::number(facts.outlineArea, 'f', 1),
                                                    QString::number(facts.outlineArea / 1e6, 'f', 4)));
        area->setObjectName(QStringLiteral("partOutlineArea"));
        form->addRow(tr("Outline area:"), area);
        form->addRow(tr("Outline segments:"), label(QString::number(facts.segments)));
        form->addRow(tr("Cut-outs:"), label(QString::number(facts.cutouts)));
        form->addRow(tr("Edge banding:"), label(tr("%1 of %2 outline segments banded")
                                                    .arg(facts.bandedSegments)
                                                    .arg(facts.segments)));
    }
    for (domain::EdgeSide side : {domain::EdgeSide::L1, domain::EdgeSide::L2, domain::EdgeSide::W1, domain::EdgeSide::W2}) {
        if (facts.shaped) break; // bands follow the outline segments (above)
        const auto& edge = part->edge(side);
        QString text = tr("raw");
        if (edge) {
            const domain::EdgeBand* band = model.findEdgeBand(*edge);
            text = band ? tr("%1 (%2 mm)").arg(generatedText(band->name), mm(band->thickness))
                        : tr("%1 (missing)").arg(QString::fromStdString(edge->str()));
        }
        form->addRow(tr("Edge %1:").arg(QString::fromLatin1(domain::toString(side))), label(text));
    }
    form->addRow(tr("Operations:"), label(QString::number(part->operations.size())));
    layout->addWidget(box);
    auto* hint = new QLabel(tr("Part sizes follow from the cabinet parameters; select the cabinet to edit them."),
                            layout->parentWidget());
    hint->setWordWrap(true);
    layout->addWidget(hint);
    const std::string itemId = session_.itemOfPart(partId);
    if (project::canExplode(session_.project(), itemId)) {
        // A part of a template cabinet: its parameters are the cabinet's; free editing needs panels.
        auto* convert = new QGroupBox(tr("Edit this part freely"), layout->parentWidget());
        auto* convertLayout = new QVBoxLayout(convert);
        auto* text = new QLabel(tr("This part belongs to a template cabinet. Convert the cabinet to panels to move, "
                                   "resize or delete single parts; sizes, edge bands, machining and the cut list stay "
                                   "the same."),
                                convert);
        text->setWordWrap(true);
        convertLayout->addWidget(text);
        auto* button = new QPushButton(tr("Convert to panels"), convert);
        button->setObjectName(QStringLiteral("convertToPanels"));
        connect(button, &QPushButton::clicked, this, [this] {
            for (QWidget* w = parentWidget(); w != nullptr; w = w->parentWidget())
                if (qobject_cast<QMainWindow*>(w) != nullptr) {
                    if (auto* a = w->findChild<QAction*>(QStringLiteral("actionConvertToPanels"))) a->trigger();
                    return;
                }
        });
        convertLayout->addWidget(button);
        layout->addWidget(convert);
    }
    buildPartOverride(layout, itemId, partId);
    buildShape(layout, itemId, partId);
}

} // namespace fos::app::gui
