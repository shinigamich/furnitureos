// SPDX-License-Identifier: AGPL-3.0-only
#include "view_navigation.hpp"

#include "icons.hpp"
#include "theme_manager.hpp"

#include "fos/app/session.hpp"
#include "fos/app/view_visibility.hpp"
#include "fos/viewport/viewport_widget.hpp"

#include <QAction>
#include <QActionGroup>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>

#include <functional>

namespace fos::app::gui {

namespace {
const char* const kProjectionKey = "view/orthographicDefault";
const char* const kPivotKey = "view/orbitPivot";

/// Pushes the hide/isolate state to the viewport.
void push(viewport::ViewportWidget& vp, const ViewVisibility& vis) {
    vp.setIsolatedParts(vis.isolated());
    vp.setHiddenParts(vis.hidden());
}

struct Toggle {
    const char* key;
    bool viewport::DisplayOptions::*member;
};
const Toggle kToggles[] = {{"view/grid", &viewport::DisplayOptions::showGrid},
                           {"view/viewCube", &viewport::DisplayOptions::showViewCube},
                           {"view/axisTriad", &viewport::DisplayOptions::showAxisTriad},
                           {"view/groundShadow", &viewport::DisplayOptions::groundShadow},
                           {"view/xray", &viewport::DisplayOptions::xray},
                           {"view/hoverHighlight", &viewport::DisplayOptions::hoverHighlight}};
} // namespace

void applyStoredViewSettings(viewport::ViewportWidget& vp) {
    QSettings s;
    // Orthographic is the CAD default (true dimensions, parallel edges); perspective on request.
    vp.setProjection(s.value(kProjectionKey, true).toBool() ? viewport::Projection::Orthographic
                                                            : viewport::Projection::Perspective);
    auto nav = vp.navigationOptions();
    const int pivot = s.value(kPivotKey, static_cast<int>(viewport::OrbitPivot::Cursor)).toInt();
    if (pivot >= 0 && pivot <= 2) nav.pivot = static_cast<viewport::OrbitPivot>(pivot);
    vp.setNavigationOptions(nav);
    auto opts = vp.displayOptions();
    for (const auto& t : kToggles) opts.*t.member = s.value(t.key, opts.*t.member).toBool();
    vp.setDisplayOptions(opts);
}

void installViewNavigation(QMainWindow& window, viewport::ViewportWidget& vp, Session& session, QMenu& view,
                           QActionGroup* displayModes, QList<QAction*>& allActions) {
    auto* vis = new ViewVisibility; // owned by the guard object below
    auto* owner = new QObject(&window);
    QObject::connect(owner, &QObject::destroyed, [vis] { delete vis; });
    // Background gradient from the theme (ThemeColors::viewTop / viewBottom), live on changes.
    auto applyTheme = [&vp] {
        const auto& c = ThemeManager::instance().colors();
        vp.setBackgroundGradient(c.viewTop, c.viewBottom);
    };
    applyTheme();
    QObject::connect(&ThemeManager::instance(), &ThemeManager::changed, owner, applyTheme);
    vp.setViewCubeLabels({QObject::tr("Front"), QObject::tr("Back"), QObject::tr("Left"), QObject::tr("Right"),
                          QObject::tr("Top"), QObject::tr("Bottom")});

    auto make = [&](const QString& text, const QKeySequence& key, const char* name, const std::function<void()>& f) {
        auto* a = new QAction(text, &window);
        a->setObjectName(QString::fromLatin1(name));
        if (!key.isEmpty()) a->setShortcut(key);
        QObject::connect(a, &QAction::triggered, owner, f);
        window.addAction(a);
        allActions.append(a);
        return a;
    };
    auto selected = [&session] {
        return session.resolved() ? selectedPartIds(session.selection(), session.resolved()->model)
                                  : std::vector<std::string>{};
    };

    QAction* zoomSel = make(QObject::tr("Zoom to &selection"), QKeySequence(Qt::Key_F), "actionZoomSelection",
                            [&vp] { vp.zoomToSelection(); });
    zoomSel->setToolTip(QObject::tr("Frame the selected parts (everything when nothing is selected)"));
    QAction* hide = make(QObject::tr("&Hide selected"), QKeySequence(Qt::Key_H), "actionHideSelected",
                         [&vp, vis, selected] { if (vis->hide(selected())) push(vp, *vis); });
    hide->setToolTip(QObject::tr("Hide the selection in the 3D view (the project is not changed)"));
    QAction* isolate = make(QObject::tr("&Isolate selected"), QKeySequence(Qt::SHIFT | Qt::Key_H), "actionIsolateSelected",
                            [&vp, vis, selected] { if (vis->isolate(selected())) push(vp, *vis); });
    isolate->setToolTip(QObject::tr("Show only the selection in the 3D view"));
    QAction* showAll = make(QObject::tr("Show &all"), QKeySequence(Qt::ALT | Qt::Key_H), "actionShowAll", [&vp, vis] {
        vis->showAll();
        push(vp, *vis);
    });
    QObject::connect(&session, &Session::projectChanged, owner, [&vp, &session, vis] {
        if (session.resolved() && vis->prune(session.resolved()->model)) push(vp, *vis);
    });
    QObject::connect(&session, &Session::documentReplaced, owner, [&vp, vis] {
        vis->showAll();
        push(vp, *vis);
    });

    QAction* hiddenLine = make(QObject::tr("&Hidden line"), QKeySequence(Qt::Key_5), "actionHiddenLine",
                               [&vp] { vp.setDisplayMode(viewport::DisplayMode::HiddenLine); });
    hiddenLine->setCheckable(true);
    if (displayModes) displayModes->addAction(hiddenLine);
    hiddenLine->setChecked(vp.displayMode() == viewport::DisplayMode::HiddenLine);

    const QString toggleTexts[] = {QObject::tr("&Grid"),          QObject::tr("View &cube"),
                                   QObject::tr("Axis &triad"),    QObject::tr("Ground &shadow"),
                                   QObject::tr("&X-ray"),         QObject::tr("Hover highlight")};
    const char* toggleNames[] = {"actionGrid", "actionViewCube", "actionAxisTriad", "actionGroundShadow", "actionXray",
                                 "actionHoverHighlight"};
    QList<QAction*> toggles;
    for (std::size_t i = 0; i < std::size(kToggles); ++i) {
        const Toggle t = kToggles[i];
        QAction* a = make(toggleTexts[i], i == 4 ? QKeySequence(Qt::ALT | Qt::Key_X) : QKeySequence(), toggleNames[i], [] {});
        a->setCheckable(true);
        a->setChecked(vp.displayOptions().*t.member);
        QObject::connect(a, &QAction::toggled, owner, [&vp, t](bool on) {
            auto o = vp.displayOptions();
            o.*t.member = on;
            vp.setDisplayOptions(o);
            QSettings().setValue(t.key, on);
        });
        toggles << a;
    }
    toggles[4]->setToolTip(QObject::tr("See-through faces"));

    QAction* orthoDefault = make(QObject::tr("Orthographic by &default"), QKeySequence(), "actionOrthographicDefault", [] {});
    orthoDefault->setCheckable(true);
    orthoDefault->setChecked(QSettings().value(kProjectionKey, true).toBool());
    QObject::connect(orthoDefault, &QAction::toggled, owner, [](bool on) { QSettings().setValue(kProjectionKey, on); });

    auto* pivotMenu = new QMenu(QObject::tr("&Orbit around"), &window);
    auto* pivotGroup = new QActionGroup(pivotMenu);
    const std::pair<QString, viewport::OrbitPivot> pivots[] = {
        {QObject::tr("Point under the cursor"), viewport::OrbitPivot::Cursor},
        {QObject::tr("Selection centre"), viewport::OrbitPivot::Selection},
        {QObject::tr("View centre"), viewport::OrbitPivot::Target}};
    for (const auto& [text, pivot] : pivots) {
        QAction* a = pivotMenu->addAction(text);
        a->setCheckable(true);
        a->setChecked(vp.navigationOptions().pivot == pivot);
        pivotGroup->addAction(a);
        QObject::connect(a, &QAction::triggered, owner, [&vp, p = pivot] {
            auto n = vp.navigationOptions();
            n.pivot = p;
            vp.setNavigationOptions(n);
            QSettings().setValue(kPivotKey, static_cast<int>(p));
        });
    }

    view.addSeparator();
    view.addAction(hiddenLine);
    view.addAction(zoomSel);
    view.addSeparator();
    view.addAction(hide);
    view.addAction(isolate);
    view.addAction(showAll);
    view.addSeparator();
    QMenu* show = view.addMenu(QObject::tr("Sho&w"));
    for (QAction* a : toggles) show->addAction(a);
    view.addMenu(pivotMenu);
    view.addAction(orthoDefault);

    // No toolbar of its own: the 3D workspace's context toolbar shows these actions (found by
    // object name, main_window_actions.cpp).
    setActionIcon(zoomSel, QStringLiteral("zoom-selection"));
    setActionIcon(toggles[4], QStringLiteral("xray"));
    setActionIcon(hide, QStringLiteral("hide"));
    setActionIcon(isolate, QStringLiteral("isolate"));
    setActionIcon(showAll, QStringLiteral("show-all"));
}

} // namespace fos::app::gui
