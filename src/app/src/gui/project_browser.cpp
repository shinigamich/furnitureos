// SPDX-License-Identifier: AGPL-3.0-only
#include "project_browser.hpp"

#include "fos/app/browser_tree.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/group_actions.hpp"
#include "fos/app/session.hpp"
#include "fos/project/group_commands.hpp"

#include <QHeaderView>
#include <QKeyEvent>
#include <QTimer>
#include <QToolTip>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <map>
#include <set>

namespace fos::app::gui {
namespace {
constexpr int kKindRole = Qt::UserRole;
constexpr int kIdRole = Qt::UserRole + 1;
/// kKindRole value of group rows (groups are not BrowserNode kinds; group_actions.hpp).
constexpr int kGroupKind = 100;
/// Item rows of a one-part item (a free panel): the part id (the row stands for the part too).
constexpr int kSinglePartRole = Qt::UserRole + 2;

void addNode(QTreeWidgetItem* parent, QTreeWidget* tree, const BrowserNode& node) {
    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree);
    item->setData(0, kKindRole, static_cast<int>(node.kind));
    item->setData(0, kIdRole, QString::fromStdString(node.id));
    item->setText(0, QString::fromStdString(node.label));
    item->setText(1, QString::fromStdString(node.detail));
    switch (node.kind) {
    case BrowserNode::Kind::Item:
        item->setFlags(item->flags() | Qt::ItemIsEditable); // inline rename (double-click, F2)
        item->setToolTip(0, node.isCabinet ? ProjectBrowser::tr("Cabinet %1").arg(QString::fromStdString(node.id))
                                           : ProjectBrowser::tr("Panel %1").arg(QString::fromStdString(node.id)));
        // The item's description can be long: shown elided, in full as the tooltip.
        if (!node.detail.empty()) item->setToolTip(1, QString::fromStdString(node.detail));
        if (!node.singlePartId.empty()) item->setData(0, kSinglePartRole, QString::fromStdString(node.singlePartId));
        if (!node.generated) {
            item->setText(1, ProjectBrowser::tr("not generated - see Diagnostics"));
            item->setForeground(1, Qt::red);
        }
        break;
    case BrowserNode::Kind::Part:
        item->setToolTip(0, QString::fromStdString(node.id));
        item->setToolTip(1, ProjectBrowser::tr("Finished size L × W × T, mm"));
        break;
    }
    for (const auto& child : node.children) addNode(item, tree, child);
}

/// Group row with its members (nested groups and item nodes) below it.
void addGroup(QTreeWidgetItem* parent, QTreeWidget* tree, const project::Project& project, const std::string& groupId,
              const std::map<std::string, const BrowserNode*>& nodes) {
    const project::Group* g = project.findGroup(groupId);
    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree);
    item->setData(0, kKindRole, kGroupKind);
    item->setData(0, kIdRole, QString::fromStdString(groupId));
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    item->setText(0, QString::fromStdString(g->name));
    item->setText(1, ProjectBrowser::tr("group, %1 items").arg(project::groupItems(project, groupId).size()));
    item->setToolTip(0, ProjectBrowser::tr("Group %1: selecting it selects all its items").arg(QString::fromStdString(groupId)));
    QFont font = item->font(0);
    font.setBold(true);
    item->setFont(0, font);
    for (const auto& m : g->members) {
        if (project.findGroup(m) != nullptr) addGroup(item, tree, project, m, nodes);
        else if (auto it = nodes.find(m); it != nodes.end()) addNode(item, tree, *it->second);
    }
}
} // namespace

ProjectBrowser::ProjectBrowser(Session& session, QWidget* parent) : QTreeWidget(parent), session_(session) {
    setObjectName(QStringLiteral("projectBrowser"));
    setColumnCount(2);
    setHeaderLabels({tr("Name"), tr("Size (mm)")});
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    // Sized to the W × D × H / L × W × T texts in rebuild(); a long item description in this
    // column must not squeeze the names to nothing (it is elided instead).
    header()->setSectionResizeMode(1, QHeaderView::Interactive);
    setTextElideMode(Qt::ElideRight);
    header()->setStretchLastSection(false);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    // Only item and group rows are editable (their names); parts are generated.
    setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    setContextMenuPolicy(Qt::CustomContextMenu); // ContextMenuController shows the menu
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* row, int column) {
        if (!syncing_ && column == 0) commitRename(row);
    });
    connect(&session_, &Session::projectChanged, this, &ProjectBrowser::rebuild);
    connect(&session_, &Session::selectionChanged, this, &ProjectBrowser::syncFromSession);
    connect(this, &QTreeWidget::itemSelectionChanged, this, &ProjectBrowser::pushToSession);
    rebuild();
}

int ProjectBrowser::partCount() const {
    int n = 0;
    for (QTreeWidgetItemIterator it(const_cast<ProjectBrowser*>(this)); *it; ++it)
        if ((*it)->data(0, kKindRole).toInt() == static_cast<int>(BrowserNode::Kind::Part) ||
            !(*it)->data(0, kSinglePartRole).toString().isEmpty())
            ++n;
    return n;
}

bool ProjectBrowser::renameSelected() {
    const Selection& sel = session_.selection();
    const std::string group = sel.partIds.empty() ? selectedGroup(session_.project(), sel.allItems()) : std::string{};
    const int kind = group.empty() ? static_cast<int>(BrowserNode::Kind::Item) : kGroupKind;
    const QString id = QString::fromStdString(group.empty() ? sel.itemId : group);
    if (id.isEmpty()) return false;
    for (QTreeWidgetItemIterator it(this); *it; ++it) {
        if ((*it)->data(0, kKindRole).toInt() == kind && (*it)->data(0, kIdRole).toString() == id) {
            scrollToItem(*it);
            setCurrentItem(*it, 0, QItemSelectionModel::NoUpdate);
            editItem(*it, 0);
            return true;
        }
    }
    return false;
}

void ProjectBrowser::commitRename(QTreeWidgetItem* row) {
    const int kind = row->data(0, kKindRole).toInt();
    const std::string id = row->data(0, kIdRole).toString().toStdString();
    const std::string text = row->text(0).trimmed().toStdString();
    const auto& project = session_.project();
    std::string current;
    if (kind == kGroupKind) {
        if (const project::Group* g = project.findGroup(id)) current = g->name;
    } else if (kind == static_cast<int>(BrowserNode::Kind::Item)) {
        if (const project::Item* item = project.findItem(id)) current = item->name();
    } else {
        return;
    }
    if (text == current) return;
    // Executed after the editor has closed: the change rebuilds the tree (also restoring the old
    // name when the command is refused, e.g. for an empty name).
    QTimer::singleShot(0, this, [this, kind, id, text] {
        const auto command = kind == kGroupKind ? project::commands::renameGroup(id, text)
                                                : project::commands::renameItem(id, text);
        if (auto r = session_.execute(command); !r) {
            rebuild();
            QToolTip::showText(mapToGlobal(QPoint(0, 0)), engineText(r.error().message), this);
        }
    });
}

void ProjectBrowser::keyPressEvent(QKeyEvent* event) {
    if (state() != QAbstractItemView::EditingState) {
        if (event->matches(QKeySequence::SelectAll)) {
            std::vector<std::string> ids;
            for (const auto& item : session_.project().items) ids.push_back(item.id());
            session_.selectItems(ids);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
            session_.setSelection({});
            event->accept();
            return;
        }
    }
    QTreeWidget::keyPressEvent(event);
}

void ProjectBrowser::rebuild() {
    syncing_ = true;
    clear();
    const auto& project = session_.project();
    const auto nodes = buildBrowserTree(project, session_.resolved());
    std::map<std::string, const BrowserNode*> byId;
    for (const auto& node : nodes) byId[node.id] = &node;
    std::set<std::string> emitted; // top-level groups appear at the position of their first item
    for (const auto& node : nodes) {
        const std::string top = project::topLevelGroupOf(project, node.id);
        if (top.empty()) addNode(nullptr, this, node);
        else if (emitted.insert(top).second) addGroup(nullptr, this, project, top, byId);
    }
    // Groups open down to their members; items with several parts stay closed (one row each).
    for (QTreeWidgetItemIterator it(this); *it; ++it)
        if ((*it)->data(0, kKindRole).toInt() == kGroupKind) (*it)->setExpanded(true);
    int sizeWidth = header()->sectionSizeHint(1);
    for (QTreeWidgetItemIterator it(this); *it; ++it)
        if ((*it)->data(0, kKindRole).toInt() != kGroupKind)
            sizeWidth = std::max(sizeWidth, fontMetrics().horizontalAdvance((*it)->text(1)) + 16);
    // At most the width of a large size text: longer descriptions are elided, the names keep room.
    const int widest = fontMetrics().horizontalAdvance(QStringLiteral("0000 × 0000 × 0000")) + 16;
    header()->resizeSection(1, std::min(sizeWidth, std::max(widest, header()->sectionSizeHint(1))));
    syncing_ = false;
    syncFromSession();
}

void ProjectBrowser::syncFromSession() {
    syncing_ = true;
    clearSelection();
    const Selection& sel = session_.selection();
    const std::string group = sel.partIds.empty() ? selectedGroup(session_.project(), sel.allItems()) : std::string{};
    QTreeWidgetItem* current = nullptr;
    for (QTreeWidgetItemIterator it(this); *it; ++it) {
        if ((*it)->data(0, kKindRole).toInt() == kGroupKind) {
            if (!group.empty() && (*it)->data(0, kIdRole).toString().toStdString() == group) {
                (*it)->setSelected(true);
                current = *it;
            }
            continue;
        }
        const auto kind = static_cast<BrowserNode::Kind>((*it)->data(0, kKindRole).toInt());
        const std::string id = (*it)->data(0, kIdRole).toString().toStdString();
        const bool selected =
            (kind == BrowserNode::Kind::Part &&
             std::find(sel.partIds.begin(), sel.partIds.end(), id) != sel.partIds.end()) ||
            (kind == BrowserNode::Kind::Item && sel.partIds.empty() && id == sel.itemId) ||
            (kind == BrowserNode::Kind::Item &&
             std::find(sel.partIds.begin(), sel.partIds.end(),
                       (*it)->data(0, kSinglePartRole).toString().toStdString()) != sel.partIds.end()) ||
            (kind == BrowserNode::Kind::Item &&
             std::find(sel.extraItemIds.begin(), sel.extraItemIds.end(), id) != sel.extraItemIds.end());
        if (selected) {
            (*it)->setSelected(true);
            if (!current) current = *it;
        }
    }
    if (current) scrollToItem(current);
    syncing_ = false;
}

void ProjectBrowser::pushToSession() {
    if (syncing_) return;
    Selection sel;
    std::vector<std::string> items; // Ctrl+clicked item / assembly rows, in tree order
    for (QTreeWidgetItem* item : selectedItems()) {
        const std::string id = item->data(0, kIdRole).toString().toStdString();
        if (item->data(0, kKindRole).toInt() == kGroupKind) { // a group row selects all its items
            for (const auto& member : project::groupItems(session_.project(), id))
                if (std::find(items.begin(), items.end(), member) == items.end()) items.push_back(member);
            continue;
        }
        const auto kind = static_cast<BrowserNode::Kind>(item->data(0, kKindRole).toInt());
        if (kind == BrowserNode::Kind::Part) sel.partIds.push_back(id);
        else if (std::find(items.begin(), items.end(), id) == items.end()) items.push_back(id); // item or assembly
    }
    if (!sel.partIds.empty()) {
        // Parts determine the primary item; whole item rows of other items join the selection.
        sel.itemId = session_.itemOfPart(sel.partIds.front());
        for (const auto& id : items)
            if (id != sel.itemId) sel.extraItemIds.push_back(id);
    } else if (!items.empty()) {
        sel.itemId = items.front();
        sel.extraItemIds.assign(items.begin() + 1, items.end());
    }
    session_.setSelection(sel);
}

} // namespace fos::app::gui
