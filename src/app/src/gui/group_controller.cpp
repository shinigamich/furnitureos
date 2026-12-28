// SPDX-License-Identifier: AGPL-3.0-only
#include "group_controller.hpp"

#include "component_browser.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/parameter_rows.hpp"
#include "fos/app/group_actions.hpp"
#include "fos/app/session.hpp"
#include "fos/parametric/expression.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace fos::app::gui {
namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

/// Shows every row of a short table without an inner scroll bar (at least two rows high).
void fitHeight(QTableWidget* table) {
    const int rowHeight = table->verticalHeader()->defaultSectionSize();
    const int rows = std::max(2, table->rowCount());
    table->setFixedHeight(table->horizontalHeader()->sizeHint().height() + rows * rowHeight + 2 * table->frameWidth() + 2);
}

/// Parameter command for `text`: a number gives a constant, anything else an expression.
project::Command parameterCommand(const project::Project& p, const std::string& groupId, const std::string& name,
                                  const QString& text) {
    const std::optional<double> number = parsePlainNumber(text); // also "812,5" and "600 mm"
    const project::Group* g = p.findGroup(groupId);
    parametric::ParameterDef def;
    if (g != nullptr)
        if (const auto* existing = g->parameters.find(name)) def = *existing;
    def.name = name;
    if (number) {
        def.expression.clear();
        def.value = *number;
    } else {
        def.expression = text.trimmed().toStdString();
    }
    return project::commands::setGroupParameter(groupId, def);
}

std::string bindingOf(const project::Project& p, const std::string& groupId, const std::string& target,
                      const std::string& parameter) {
    if (const project::Group* g = p.findGroup(groupId))
        for (const auto& b : g->bindings)
            if (b.target == target && b.parameter == parameter) return b.expression;
    return {};
}

} // namespace

// --- GroupInspector ----------------------------------------------------------------------

GroupInspector::GroupInspector(Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName(QStringLiteral("groupInspector"));
    auto* layout = new QVBoxLayout(this);
    title_ = new QLabel(this);
    title_->setWordWrap(true);
    layout->addWidget(title_);
    auto* form = new QFormLayout;
    name_ = new QLineEdit(this);
    name_->setObjectName(QStringLiteral("groupName"));
    form->addRow(tr("Name:"), name_);
    layout->addLayout(form);
    connect(name_, &QLineEdit::editingFinished, this, [this] {
        const project::Group* g = session_.project().findGroup(groupId_);
        if (g && name_->text().toStdString() != g->name)
            run(project::commands::renameGroup(groupId_, name_->text().toStdString()));
    });

    // Parameters: heading with the add / remove buttons, then the table edited in place (one
    // click on a value starts editing, Enter applies it as ONE undo step).
    auto* paramHeader = new QHBoxLayout;
    auto* parametersLabel = new QLabel(tr("Parameters"), this);
    QFont bold = parametersLabel->font();
    bold.setBold(true);
    parametersLabel->setFont(bold);
    paramHeader->addWidget(parametersLabel);
    paramHeader->addStretch(1);
    auto* add = new QPushButton(tr("Add parameter…"), this);
    add->setObjectName(QStringLiteral("groupAddParameter"));
    add->setToolTip(tr("A new group parameter (e.g. thickness) that bound member parameters can use"));
    auto* remove = new QPushButton(tr("Remove"), this);
    remove->setObjectName(QStringLiteral("groupRemoveParameter"));
    remove->setToolTip(tr("Removes the parameter of the current row"));
    paramHeader->addWidget(add);
    paramHeader->addWidget(remove);
    layout->addLayout(paramHeader);
    auto* parametersHint =
        new QLabel(tr("Click a value, type a number or an expression (e.g. “width - 2 * thickness”) and press Enter."),
                   this);
    parametersHint->setWordWrap(true);
    setTextRole(parametersHint, TextRole::Muted);
    layout->addWidget(parametersHint);
    parameters_ = new QTableWidget(0, 3, this);
    parameters_->setObjectName(QStringLiteral("groupParameters"));
    parameters_->setHorizontalHeaderLabels({tr("Name"), tr("Value or expression"), tr("Current value")});
    parameters_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    parameters_->verticalHeader()->hide();
    parameters_->setEditTriggers(QAbstractItemView::AllEditTriggers);
    parameters_->setSelectionMode(QAbstractItemView::SingleSelection);
    parameters_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout->addWidget(parameters_);
    connect(parameters_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* cell) {
        if (filling_ || cell->column() != 1) return;
        const QString name = parameters_->item(cell->row(), 0)->text();
        // After the editor has closed: the change rebuilds the table.
        QTimer::singleShot(0, this, [this, name, text = cell->text()] {
            if (!submitParameter(name, text)) rebuild();
        });
    });
    connect(add, &QPushButton::clicked, this, [this] {
        if (groupId_.empty()) return;
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Add parameter"), tr("Name (e.g. thickness):"),
                                                   QLineEdit::Normal, {}, &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        const QString value = QInputDialog::getText(this, tr("Add parameter"), tr("Value or expression:"),
                                                    QLineEdit::Normal, QStringLiteral("0"), &ok);
        if (!ok) return;
        run(parameterCommand(session_.project(), groupId_, name.trimmed().toStdString(), value));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = parameters_->currentRow();
        if (groupId_.empty() || row < 0) return;
        run(project::commands::removeGroupParameter(groupId_, parameters_->item(row, 0)->text().toStdString()));
    });

    auto* bindingsLabel = new QLabel(tr("Bound member parameters"), this);
    bindingsLabel->setFont(bold);
    bindingsLabel->setWordWrap(true);
    layout->addWidget(bindingsLabel);
    bindings_ = new QTableWidget(0, 3, this);
    bindings_->setObjectName(QStringLiteral("groupBindings"));
    bindings_->setHorizontalHeaderLabels({tr("Member"), tr("Parameter"), tr("Expression")});
    bindings_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    bindings_->verticalHeader()->hide();
    bindings_->setMinimumHeight(110);
    layout->addWidget(bindings_, 1);
    connect(bindings_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* cell) {
        if (filling_ || cell->column() != 2) return;
        const auto target = bindings_->item(cell->row(), 0)->data(Qt::UserRole).toString().toStdString();
        const auto parameter = bindings_->item(cell->row(), 1)->text().toStdString();
        if (!run(project::commands::setGroupBinding(groupId_, {target, parameter, cell->text().toStdString()})))
            rebuild();
    });
    auto* bindButtons = new QHBoxLayout;
    auto* bind = new QPushButton(tr("Add binding…"), this);
    auto* unbind = new QPushButton(tr("Remove binding"), this);
    auto* apply = new QPushButton(tr("Re-apply"), this);
    apply->setToolTip(tr("Writes every bound expression into its member again (after edits made outside the group)."));
    bindButtons->addWidget(bind);
    bindButtons->addWidget(unbind);
    bindButtons->addWidget(apply);
    bindButtons->addStretch(1);
    layout->addLayout(bindButtons);
    connect(bind, &QPushButton::clicked, this, [this] {
        const auto& p = session_.project();
        if (groupId_.empty()) return;
        QStringList targets;
        std::vector<std::string> ids = project::groupItems(p, groupId_);
        for (const auto& g : project::nestedGroups(p, groupId_)) ids.push_back(g);
        for (const auto& id : ids) {
            const project::Item* item = p.findItem(id);
            targets << QStringLiteral("%1 (%2)").arg(q(item ? item->name() : p.findGroup(id)->name), q(id));
        }
        bool ok = false;
        const QString chosen = QInputDialog::getItem(this, tr("Add binding"), tr("Member:"), targets, 0, false, &ok);
        if (!ok) return;
        const std::string target = ids[static_cast<std::size_t>(targets.indexOf(chosen))];
        QStringList params;
        for (const auto& n : project::bindableParameters(p, target)) params << q(n);
        const QString parameter = QInputDialog::getItem(this, tr("Add binding"), tr("Parameter:"), params, 0, false, &ok);
        if (!ok) return;
        const QString expression = QInputDialog::getText(this, tr("Add binding"), tr("Expression of group parameters:"),
                                                         QLineEdit::Normal, {}, &ok);
        if (!ok || expression.trimmed().isEmpty()) return;
        run(project::commands::setGroupBinding(groupId_, {target, parameter.toStdString(), expression.toStdString()}));
    });
    connect(unbind, &QPushButton::clicked, this, [this] {
        const int row = bindings_->currentRow();
        if (groupId_.empty() || row < 0) return;
        run(project::commands::removeGroupBinding(groupId_, bindings_->item(row, 0)->data(Qt::UserRole).toString().toStdString(),
                                                  bindings_->item(row, 1)->text().toStdString()));
    });
    connect(apply, &QPushButton::clicked, this, [this] {
        if (!groupId_.empty()) run(project::commands::applyGroupParameters(groupId_));
    });
    error_ = new QLabel(this);
    error_->setWordWrap(true);
    error_->setStyleSheet(QStringLiteral("color: #c62828;"));
    error_->hide();
    layout->addWidget(error_);
    connect(&session_, &Session::projectChanged, this, &GroupInspector::rebuild);
    connect(&session_, &Session::selectionChanged, this, &GroupInspector::rebuild);
    rebuild();
}

bool GroupInspector::run(const project::Command& command) {
    auto r = session_.execute(command);
    if (!r) {
        error_->setText(engineText(r.error().message));
        error_->show();
        return false;
    }
    error_->hide();
    return true;
}

bool GroupInspector::submitParameter(const QString& name, const QString& text) {
    if (groupId_.empty()) return false;
    return run(parameterCommand(session_.project(), groupId_, name.toStdString(), text));
}

void GroupInspector::rebuild() {
    filling_ = true;
    const auto& p = session_.project();
    groupId_ = contextGroup(p, session_.selection().allItems());
    const project::Group* g = p.findGroup(groupId_);
    setEnabled(g != nullptr);
    parameters_->setRowCount(0);
    bindings_->setRowCount(0);
    if (g == nullptr) {
        title_->setText(tr("Select a group (or one of its items) to edit its parameters. Group items with Ctrl+G."));
        name_->clear();
        filling_ = false;
        return;
    }
    title_->setText(tr("Group “%1”: %n item(s)", nullptr, static_cast<int>(project::groupItems(p, groupId_).size()))
                        .arg(q(g->name)));
    if (!name_->hasFocus()) name_->setText(q(g->name));
    for (const auto& def : g->parameters.definitions()) {
        const int row = parameters_->rowCount();
        parameters_->insertRow(row);
        auto* nameCell = new QTableWidgetItem(q(def.name));
        nameCell->setFlags(nameCell->flags() & ~Qt::ItemIsEditable);
        parameters_->setItem(row, 0, nameCell);
        parameters_->setItem(row, 1, new QTableWidgetItem(def.isExpression() ? q(def.expression)
                                                                               : q(parametric::formatNumber(def.value))));
        auto value = g->parameters.value(def.name);
        auto* valueCell = new QTableWidgetItem(value ? q(parametric::formatNumber(value.value())) : QString());
        valueCell->setFlags(valueCell->flags() & ~Qt::ItemIsEditable);
        parameters_->setItem(row, 2, valueCell);
    }
    fitHeight(parameters_);
    for (const auto& b : g->bindings) {
        const int row = bindings_->rowCount();
        bindings_->insertRow(row);
        const project::Item* item = p.findItem(b.target);
        const project::Group* child = p.findGroup(b.target);
        auto* target = new QTableWidgetItem(item ? q(item->name()) : child ? q(child->name) : q(b.target));
        target->setData(Qt::UserRole, q(b.target));
        target->setFlags(target->flags() & ~Qt::ItemIsEditable);
        auto* param = new QTableWidgetItem(q(b.parameter));
        param->setFlags(param->flags() & ~Qt::ItemIsEditable);
        bindings_->setItem(row, 0, target);
        bindings_->setItem(row, 1, param);
        bindings_->setItem(row, 2, new QTableWidgetItem(q(b.expression)));
    }
    filling_ = false;
}

// --- GroupController ---------------------------------------------------------------------

GroupController::GroupController(Session& session, QMainWindow* window, QList<QAction*>& allActions)
    : QObject(window), session_(session), window_(window) {
    auto make = [&](const QString& text, const char* name, const QKeySequence& key = {}) {
        auto* a = new QAction(text, window);
        a->setObjectName(QString::fromLatin1(name));
        if (!key.isEmpty()) a->setShortcut(key);
        allActions << a;
        return a;
    };
    group_ = make(tr("&Group"), "actionGroup", QKeySequence(tr("Ctrl+G")));
    group_->setToolTip(tr("Groups the selected items into one assembly (nested groups allowed)."));
    ungroup_ = make(tr("&Ungroup"), "actionUngroup", QKeySequence(tr("Ctrl+Shift+G")));
    saveComponent_ = make(tr("Save group as c&omponent…"), "actionSaveGroupAsComponent");
    production_ = make(tr("Group &production list…"), "actionGroupProduction");
    connect(group_, &QAction::triggered, this, &GroupController::groupSelected);
    connect(ungroup_, &QAction::triggered, this, &GroupController::ungroupSelected);
    connect(saveComponent_, &QAction::triggered, this, &GroupController::saveGroupAsComponent);
    connect(production_, &QAction::triggered, this, &GroupController::showProductionList);
    connect(&session_, &Session::selectionChanged, this, &GroupController::updateActions);
    connect(&session_, &Session::projectChanged, this, &GroupController::updateActions);

    updateActions();
}

void GroupController::populateMenu(QMenu* edit) {
    edit->addSeparator();
    edit->addAction(group_);
    edit->addAction(ungroup_);
    edit->addAction(saveComponent_);
    edit->addAction(production_);
}

void GroupController::setComponentContext(std::function<ComponentContext()> context,
                                          std::function<void(const std::filesystem::path&)> saved) {
    context_ = std::move(context);
    saved_ = std::move(saved);
}

void GroupController::updateActions() {
    const auto items = session_.selection().allItems();
    const auto& p = session_.project();
    group_->setEnabled(!items.empty());
    const std::string context = contextGroup(p, items);
    ungroup_->setEnabled(!context.empty());
    saveComponent_->setEnabled(!context.empty());
    production_->setEnabled(!context.empty());
}

void GroupController::groupSelected() {
    auto r = groupSelection(session_);
    if (!r) QMessageBox::warning(window_, tr("Group"), engineText(r.error().message));
}

void GroupController::ungroupSelected() {
    auto r = ungroupSelection(session_);
    if (!r) QMessageBox::warning(window_, tr("Ungroup"), engineText(r.error().message));
}

void GroupController::saveGroupAsComponent() {
    const std::string groupId = contextGroup(session_.project(), session_.selection().allItems());
    const project::Group* g = session_.project().findGroup(groupId);
    if (g == nullptr) return;
    const ComponentContext ctx = context_ ? context_() : ComponentContext{};
    SaveComponentDialog dialog(q(g->name), ctx.categories, ctx.folders, window_);
    if (dialog.exec() != QDialog::Accepted) return;
    auto r = fos::app::saveGroupAsComponent(session_.project(), groupId, dialog.meta(), dialog.folder());
    if (!r && r.error().code == core::ErrorCode::AlreadyExists) {
        if (QMessageBox::question(window_, tr("Save group as component"),
                                  tr("%1\nReplace it?").arg(engineText(r.error().message))) != QMessageBox::Yes)
            return;
        r = fos::app::saveGroupAsComponent(session_.project(), groupId, dialog.meta(), dialog.folder(), true);
    }
    if (!r) {
        QMessageBox::warning(window_, tr("Save group as component"), engineText(r.error().message));
        return;
    }
    if (saved_) saved_(dialog.folder());
    window_->statusBar()->showMessage(tr("Component saved to %1").arg(q(r.value().string())), 8000);
}

void GroupController::showProductionList() {
    const std::string groupId = contextGroup(session_.project(), session_.selection().allItems());
    if (groupId.empty() || session_.resolved() == nullptr) return;
    auto text = groupProductionText(session_.project(), *session_.resolved(), groupId);
    if (!text) {
        QMessageBox::warning(window_, tr("Group production list"), engineText(text.error().message));
        return;
    }
    QDialog dialog(window_);
    dialog.setWindowTitle(tr("Group production list"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* view = new QPlainTextEdit(text.value(), &dialog);
    view->setReadOnly(true);
    view->setLineWrapMode(QPlainTextEdit::NoWrap);
    layout->addWidget(view);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(720, 420);
    dialog.exec();
}

// --- fx button ---------------------------------------------------------------------------

QToolButton* makeBindButton(Session& session, const std::string& itemId, const std::string& parameter,
                            QWidget* parent) {
    const auto& p = session.project();
    const auto chain = project::groupChain(p, project::parentGroupOf(p, itemId));
    if (chain.empty()) return nullptr;
    std::string bound;
    std::string boundGroup;
    for (const auto& g : chain)
        if (auto e = bindingOf(p, g, itemId, parameter); !e.empty()) {
            bound = e;
            boundGroup = g;
            break;
        }
    auto* button = new QToolButton(parent);
    button->setText(QStringLiteral("fx"));
    button->setObjectName(QStringLiteral("bind:") + q(parameter));
    button->setCheckable(true);
    button->setChecked(!bound.empty());
    button->setToolTip(bound.empty()
                           ? GroupInspector::tr("Bind to an expression of the group parameters")
                           : GroupInspector::tr("Bound by group “%1”: %2").arg(q(p.findGroup(boundGroup)->name), q(bound)));
    QObject::connect(button, &QToolButton::clicked, button, [&session, itemId, parameter, chain, bound, boundGroup, button] {
        const auto& project = session.project();
        QStringList groups;
        for (const auto& g : chain) groups << QStringLiteral("%1 (%2)").arg(q(project.findGroup(g)->name), q(g));
        std::string groupId = boundGroup.empty() ? chain.front() : boundGroup;
        bool ok = true;
        if (chain.size() > 1) {
            const auto index = static_cast<int>(std::find(chain.begin(), chain.end(), groupId) - chain.begin());
            const QString chosen = QInputDialog::getItem(button, GroupInspector::tr("Bind parameter"),
                                                         GroupInspector::tr("Group:"), groups, index, false, &ok);
            if (!ok) {
                button->setChecked(!bound.empty());
                return;
            }
            groupId = chain[static_cast<std::size_t>(groups.indexOf(chosen))];
        }
        const project::Group* g = project.findGroup(groupId);
        QString names;
        for (const auto& n : g->parameters.names()) names += (names.isEmpty() ? QString() : QStringLiteral(", ")) + q(n);
        const QString text = QInputDialog::getText(
            button, GroupInspector::tr("Bind %1").arg(q(parameter)),
            GroupInspector::tr("Expression of the parameters of “%1” (%2).\nLeave empty to remove the binding.")
                .arg(q(g->name), names.isEmpty() ? GroupInspector::tr("none yet") : names),
            QLineEdit::Normal, q(bindingOf(project, groupId, itemId, parameter)), &ok);
        if (!ok) {
            button->setChecked(!bound.empty());
            return;
        }
        core::Result<void> r;
        if (text.trimmed().isEmpty()) {
            if (!bindingOf(project, groupId, itemId, parameter).empty())
                r = session.execute(project::commands::removeGroupBinding(groupId, itemId, parameter));
        } else {
            r = session.execute(project::commands::setGroupBinding(groupId, {itemId, parameter, text.trimmed().toStdString()}));
        }
        if (!r) {
            QMessageBox::warning(button, GroupInspector::tr("Bind parameter"), engineText(r.error().message));
            button->setChecked(!bound.empty());
        }
    });
    return button;
}

} // namespace fos::app::gui
