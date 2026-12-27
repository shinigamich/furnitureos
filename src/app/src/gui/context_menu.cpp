// SPDX-License-Identifier: AGPL-3.0-only
#include "context_menu.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/item_clipboard.hpp"
#include "fos/app/session.hpp"
#include "fos/viewport/camera.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "inspector_panel.hpp"
#include "interior_editor.hpp"
#include "interior_hardware_dialogs.hpp"
#include "panel_ops_dialog.hpp"
#include "project_browser.hpp"
#include "tool_draw_panel.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDockWidget>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolButton>

#include <algorithm>

namespace fos::app::gui {

ContextMenuController::ContextMenuController(QMainWindow& window, Session& session, viewport::ViewportWidget& viewport,
                                             ProjectBrowser& browser, InspectorPanel& inspector,
                                             std::function<void(TemplateKind)> addFromTemplate,
                                             QList<QAction*>& allActions)
    : QObject(&window), window_(window), session_(session), viewport_(viewport), browser_(browser),
      inspector_(inspector), addFromTemplate_(std::move(addFromTemplate)) {
    auto make = [&](const QString& text, const char* name, const QKeySequence& key) {
        auto* a = new QAction(text, &window);
        a->setObjectName(QString::fromLatin1(name));
        a->setShortcut(key);
        window.addAction(a);
        allActions.append(a);
        return a;
    };
    connect(make(tr("Re&name"), "actionRename", QKeySequence(Qt::Key_F2)), &QAction::triggered, this,
            [this] { renameSelected(); });
    connect(make(tr("Select &all"), "actionSelectAll", QKeySequence::SelectAll), &QAction::triggered, this,
            &ContextMenuController::selectAll);
    connect(&viewport_, &viewport::ViewportWidget::contextMenuRequested, this,
            &ContextMenuController::showViewportMenu);
    connect(&viewport_, &viewport::ViewportWidget::partDoubleClicked, this, &ContextMenuController::editPart);
    connect(&browser_, &QWidget::customContextMenuRequested, this, &ContextMenuController::showBrowserMenu);
    viewport_.installEventFilter(this);
}

QAction* ContextMenuController::named(const char* objectName) const {
    return window_.findChild<QAction*>(QString::fromLatin1(objectName));
}

std::string ContextMenuController::clipboardText() const {
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime) return {};
    const QString type = QString::fromLatin1(kItemsMimeType);
    return (mime->hasFormat(type) ? mime->data(type) : mime->text().toUtf8()).toStdString();
}

void ContextMenuController::runCommand(const QString& title, const core::Result<project::Command>& command) {
    core::Result<void> r = command ? session_.execute(command.value()) : core::Result<void>(command.error());
    if (!r) QMessageBox::warning(&window_, title, engineText(r.error().message));
}

bool ContextMenuController::eventFilter(QObject* watched, QEvent* event) {
    // Esc in the 3D view clears the selection once nothing else uses it (tool, measuring, handle drag).
    if (watched == &viewport_ && event->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(event);
        if (k->key() == Qt::Key_Escape && k->modifiers() == Qt::NoModifier && !viewport_.activeTool() &&
            !viewport_.measureMode() && !viewport_.resizeDrag() && !session_.selection().allItems().empty()) {
            session_.setSelection({});
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void ContextMenuController::selectAll() {
    std::vector<std::string> ids;
    for (const auto& item : session_.project().items) ids.push_back(item.id());
    session_.selectItems(ids);
}

bool ContextMenuController::renameSelected() {
    if (auto* dock = window_.findChild<QDockWidget*>(QStringLiteral("browserDock"))) {
        dock->show();
        dock->raise();
    }
    return browser_.renameSelected();
}

bool ContextMenuController::openProperties(bool focusSize) {
    auto* dock = window_.findChild<QDockWidget*>(QStringLiteral("inspectorDock"));
    if (dock) {
        dock->show();
        dock->raise();
    }
    if (!focusSize) {
        inspector_.setFocus(Qt::OtherFocusReason);
        return dock != nullptr;
    }
    const project::Item* item = session_.project().findItem(session_.selection().itemId);
    if (item == nullptr || !session_.selection().partIds.empty()) return false;
    QWidget* content = inspector_.widget();
    if (!content) return false;
    const QString names[] = {QStringLiteral("param:") + QString::fromLatin1(item->isCabinet() ? "width" : "length"),
                             QStringLiteral("placement:length")};
    QLineEdit* edit = nullptr;
    for (const QString& n : names)
        if (!edit) edit = content->findChild<QLineEdit*>(n);
    if (!edit) return false;
    // Make the field visible: its tab current and its collapsible section open.
    for (QWidget* w = edit; w && w != content; w = w->parentWidget()) {
        if (auto* tabs = qobject_cast<QTabWidget*>(w->parentWidget() ? w->parentWidget()->parentWidget() : nullptr))
            if (tabs->indexOf(w) >= 0) tabs->setCurrentWidget(w);
        if (w->objectName().startsWith(QStringLiteral("section:"))) {
            const QString key = w->objectName().mid(8);
            if (auto* header = w->findChild<QToolButton*>(QStringLiteral("sectionHeader:") + key)) header->setChecked(true);
        }
    }
    inspector_.ensureWidgetVisible(edit);
    edit->setFocus(Qt::OtherFocusReason);
    edit->selectAll();
    return true;
}

void ContextMenuController::editPart(const QString& partId) {
    const std::string itemId = session_.itemOfPart(partId.toStdString());
    if (itemId.empty()) return;
    session_.selectItem(itemId);
    openProperties(true);
}

void ContextMenuController::showViewportMenu(const QString& partId, const QPoint& position) {
    if (viewport_.activeTool() || viewport_.measureMode()) return; // right click belongs to them
    session_.setSelection(contextSelection(session_, partId.toStdString()));
    // Floor point (z = 0) under the cursor for "Paste here".
    std::optional<geometry::Vec3> floor;
    viewport::Camera camera = viewport_.camera();
    camera.setViewportSize(viewport_.width(), viewport_.height());
    menuRay_ = camera.rayThroughPixel(position.x(), position.y());
    menuPartId_ = partId.toStdString();
    floor = viewport::intersectRayPlane(menuRay_, {0, 0, 0}, {0, 0, 1});
    execMenu(buildMenu(&viewport_, floor), viewport_.mapToGlobal(position));
}

void ContextMenuController::showBrowserMenu(const QPoint& position) {
    if (browser_.itemAt(position) == nullptr) session_.setSelection({});
    execMenu(buildMenu(&browser_), browser_.viewport()->mapToGlobal(position));
}

void ContextMenuController::execMenu(QMenu* menu, const QPoint& globalPos) {
    emit menuAboutToShow(menu);
    menu->exec(globalPos);
    menu->deleteLater();
}

QMenu* ContextMenuController::buildMenu(QWidget* parent, std::optional<geometry::Vec3> floorPoint) {
    ContextQuery query;
    query.clipboardHasItems = itemsFromClipboard(clipboardText()).ok();
    query.viewHasHidden = true; // the hide / isolate state lives in the View actions; Show all is harmless
    plan_ = planContextMenu(session_, query);
    auto* menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("contextMenu"));
    for (std::size_t i = 0; i < plan_.actions.size(); ++i) {
        if (std::find(plan_.separators.begin(), plan_.separators.end(), i) != plan_.separators.end())
            menu->addSeparator();
        addEntry(menu, plan_.actions[i], floorPoint);
    }
    return menu;
}

void ContextMenuController::addEntry(QMenu* menu, ContextAction action, const std::optional<geometry::Vec3>& floorPoint) {
    using A = ContextAction;
    auto entry = [menu](const QString& text, const char* name, const std::function<void()>& run) {
        QAction* a = menu->addAction(text);
        a->setObjectName(QString::fromLatin1(name));
        QObject::connect(a, &QAction::triggered, menu, run);
        return a;
    };
    // An entry that triggers an existing action of the main window (same command, same checks).
    auto reuse = [&](const QString& text, const char* name, const char* source) {
        QAction* original = named(source);
        if (!original) return;
        QAction* a = entry(text, name, [original] { original->trigger(); });
        a->setShortcut(original->shortcut());
        a->setEnabled(original->isEnabled());
    };
    const project::Item* item = session_.project().findItem(plan_.itemId);
    const QString itemName = item ? QString::fromStdString(item->name()) : QString();
    const bool single = session_.selection().allItems().size() == 1;
    switch (action) {
    case A::Properties: entry(tr("Properties"), "ctxProperties", [this] { openProperties(false); }); break;
    case A::EditSize: entry(tr("Edit size…"), "ctxEditSize", [this] { openProperties(true); }); break;
    case A::Rename:
        entry(tr("Rename"), "ctxRename", [this] { renameSelected(); })->setShortcut(QKeySequence(Qt::Key_F2));
        break;
    case A::Move: reuse(tr("Move…"), "ctxMove", "actionTransform"); break;
    case A::Rotate90: reuse(tr("Rotate 90°"), "ctxRotate90", "actionRotate90"); break;
    case A::Copy: reuse(tr("Copy"), "ctxCopy", "actionCopyItems"); break;
    case A::Cut: reuse(tr("Cut"), "ctxCut", "actionCutItems"); break;
    case A::Paste:
        if (floorPoint) {
            entry(tr("Paste here"), "ctxPaste", [this, p = *floorPoint] {
                const auto r = pasteItemsAt(session_, clipboardText(), p);
                if (!r) QMessageBox::warning(&window_, tr("Paste"), engineText(r.error().message));
            })->setShortcut(QKeySequence::Paste);
        } else {
            reuse(tr("Paste"), "ctxPaste", "actionPasteItems");
        }
        break;
    case A::Duplicate: reuse(tr("Duplicate"), "ctxDuplicate", "actionDuplicateItem"); break;
    case A::MirrorCopy: {
        QMenu* sub = menu->addMenu(tr("Mirror copy"));
        sub->menuAction()->setObjectName(QStringLiteral("ctxMirrorCopy"));
        for (const char* name : {"actionMirror0", "actionMirror1", "actionMirror2"})
            if (QAction* original = named(name)) sub->addAction(original);
        break;
    }
    case A::Array: reuse(tr("Array…"), "ctxArray", "actionArray"); break;
    case A::Delete:
        reuse(single ? tr("Delete “%1”").arg(itemName) : tr("Delete %n items", nullptr,
                                                             static_cast<int>(session_.selection().allItems().size())),
              "ctxDelete", "actionDeleteItem");
        break;
    case A::Material:
    case A::EdgeBands:
    case A::CloseEdges: addPanelSubmenu(menu, action); break;
    case A::PanelsBetween:
        entry(tr("Shelves / partitions between…"), "ctxPanelsBetween", [this] {
            PanelsBetweenDialog dialog(session_, session_.selection().allItems(), &window_);
            dialog.exec();
        })->setToolTip(tr("Free panels in the gap between the two selected panels: a count, a fixed step, as many "
                          "as fit or at positions"));
        break;
    case A::Machining:
        entry(tr("Machining…"), "ctxMachining", [this, id = plan_.itemId] {
            PanelMachiningDialog dialog(session_, id, &window_);
            dialog.exec();
        });
        break;
    case A::ConnectNeighbours: reuse(tr("Connect to neighbours…"), "ctxConnectNeighbours", "connectPanels"); break;
    case A::Group: reuse(tr("Group"), "ctxGroup", "actionGroup"); break;
    case A::Ungroup: reuse(tr("Ungroup"), "ctxUngroup", "actionUngroup"); break;
    case A::Hide: reuse(tr("Hide"), "ctxHide", "actionHideSelected"); break;
    case A::Isolate: reuse(tr("Isolate"), "ctxIsolate", "actionIsolateSelected"); break;
    case A::ShowAll: reuse(tr("Show all"), "ctxShowAll", "actionShowAll"); break;
    case A::Interior:
        entry(tr("Interior…"), "ctxInterior", [this] {
            openProperties(false);
            if (QTabWidget* tabs = inspector_.cabinetTabs())
                if (InteriorEditor* interior = inspector_.interiorEditor())
                    for (int i = 0; i < tabs->count(); ++i)
                        if (tabs->widget(i)->isAncestorOf(interior) || tabs->widget(i) == interior) tabs->setCurrentIndex(i);
        });
        break;
    case A::AddShelf:
        entry(tr("Add shelf"), "ctxAddShelf", [this, id = plan_.itemId] {
            runCommand(tr("Add shelf"), addShelfCommand(session_.project(), id));
        })->setToolTip(tr("One more adjustable shelf; the shelves stay evenly spaced"));
        break;
    case A::AddDivider:
        entry(tr("Add divider"), "ctxAddDivider", [this, id = plan_.itemId] {
            runCommand(tr("Add divider"), addDividerCommand(session_.project(), id));
        })->setToolTip(tr("Divide the interior into two equal columns with a vertical partition"));
        break;
    case A::ConvertToPanels: reuse(tr("Convert to panels"), "ctxConvertToPanels", "actionConvertToPanels"); break;
    case A::SaveAsComponent: reuse(tr("Save as component…"), "ctxSaveAsComponent", "actionSaveAsComponent"); break;
    case A::DrawPanelHere:
        if (floorPoint) { // from the 3D view: the first corner at the clicked point
            entry(tr("Draw panel here"), "ctxDrawPanelHere", [this, ray = menuRay_, part = menuPartId_] {
                if (QAction* tool = named("actionToolDrawPanel")) tool->trigger();
                if (auto* draw = dynamic_cast<DrawPanelTool*>(viewport_.activeTool())) {
                    viewport_.setFocus(Qt::OtherFocusReason);
                    if (draw->beginAt(ray, part)) viewport_.update();
                }
            })->setShortcut(QKeySequence(Qt::Key_P));
        } else {
            reuse(tr("Draw panel"), "ctxDrawPanelHere", "actionToolDrawPanel");
        }
        break;
    case A::AddFromTemplate: {
        QMenu* sub = menu->addMenu(tr("Add from template"));
        sub->menuAction()->setObjectName(QStringLiteral("ctxAddFromTemplate"));
        for (TemplateKind kind : allTemplates())
            sub->addAction(templateTitle(kind) + QStringLiteral("…"), this, [this, kind] {
                if (addFromTemplate_) addFromTemplate_(kind);
            });
        break;
    }
    case A::ZoomExtents:
        entry(tr("Zoom extents"), "ctxZoomExtents", [this] { viewport_.zoomExtents(); })
            ->setShortcut(QKeySequence(Qt::Key_Home));
        break;
    case A::SelectAll:
        entry(tr("Select all"), "ctxSelectAll", [this] { selectAll(); })->setShortcut(QKeySequence::SelectAll);
        break;
    }
}

} // namespace fos::app::gui
