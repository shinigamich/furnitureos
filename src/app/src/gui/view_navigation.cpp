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

#include <algorithm>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace fos::app::gui {

namespace {
const char* const kProjectionKey = "view/orthographicDefault";
const char* const kPivotKey = "view/orbitPivot";

std::vector<std::string> modelPartIds(const Session& session) {
    std::vector<std::string> ids;
    if (session.resolved())
        for (const auto& a : session.resolved()->model.assemblies)
            for (const auto& p : a.parts) ids.push_back(p.id.str());
    std::sort(ids.begin(), ids.end());
    return ids;
}

/// Parts added while something is isolated (drawn, copied, ...) are shown too: they were just made.
bool isolateNewParts(ViewVisibility& vis, const std::vector<std::string>& before, const std::vector<std::string>& now) {
    if (vis.isolated().empty()) return false;
    std::vector<std::string> shown = vis.isolated();
    const auto old = shown.size();
    std::set_difference(now.begin(), now.end(), before.begin(), before.end(), std::back_inserter(shown));
    if (shown.size() == old) return false;
    const std::vector<std::string> hidden = vis.hidden();
    vis.isolate(shown); // clears the hidden set
    vis.hide(hidden);
    return true;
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
                           QActionGroup* displayModes, QList<QAction*>& allActions,
                           const std::function<void(const ViewVisibility&)>& visibilityChanged) {
    auto* vis = new ViewVisibility; // owned by the guard object below
    auto* owner = new QObject(&window);
    QObject::connect(owner, &QObject::destroyed, [vis] { delete vis; });
    // Pushes the hide / isolate state to the viewport and the other views.
    auto push = [&vp, vis, visibilityChanged] {
        vp.setIsolatedParts(vis->isolated());
        vp.setHiddenParts(vis->hidden());
        if (visibilityChanged) visibilityChanged(*vis);
    };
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
                         [vis, push, selected] { if (vis->hide(selected())) push(); });
    hide->setToolTip(QObject::tr("Hide the selection in the 3D view and in Projections (the project is not changed)"));
    QAction* isolate = make(QObject::tr("&Isolate selected"), QKeySequence(Qt::SHIFT | Qt::Key_H), "actionIsolateSelected",
                            [vis, push, selected] { if (vis->isolate(selected())) push(); });
    isolate->setToolTip(QObject::tr("Show only the selection in the 3D view and in Projections"));
    QAction* showAll = make(QObject::tr("Show &all"), QKeySequence(Qt::ALT | Qt::Key_H), "actionShowAll", [vis, push] {
        vis->showAll();
        push();
    });
    QObject::connect(&session, &Session::projectChanged, owner,
                     [&session, vis, push, known = modelPartIds(session)]() mutable {
                         if (!session.resolved()) return;
                         std::vector<std::string> now = modelPartIds(session);
                         const bool added = isolateNewParts(*vis, known, now);
                         known = std::move(now);
                         if (vis->prune(session.resolved()->model) || added) push();
                     });
    QObject::connect(&session, &Session::documentReplaced, owner, [vis, push] {
        vis->showAll();
        push();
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
