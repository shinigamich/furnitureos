// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: shelves and partitions by rule in the Interior tab, "Close with edge band" in the
// 3D context menu, "Shelves / partitions between…" and the joint / connector dialogs. main() is
// in gui_smoke_tests.cpp.
#include "context_menu.hpp"
#include "fos/app/interior_rows.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "inspector_panel.hpp"
#include "interior_editor.hpp"
#include "interior_hardware_dialogs.hpp"
#include "main_window.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTest>
#include <QTimer>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

template <class W> W* child(MainWindow& w, const char* name) {
    return w.inspector()->findChild<W*>(QString::fromLatin1(name));
}

void press(QPushButton* button) {
    ASSERT_NE(button, nullptr);
    ASSERT_TRUE(button->isEnabled()) << button->objectName().toStdString();
    button->click();
    settle();
}

void choose(QComboBox* combo, int value) {
    ASSERT_NE(combo, nullptr);
    const int index = combo->findData(value);
    ASSERT_GE(index, 0);
    combo->setCurrentIndex(index);
}

void select(MainWindow& w, const char* path) {
    ASSERT_NE(w.inspector()->interiorEditor(), nullptr);
    ASSERT_TRUE(w.inspector()->interiorEditor()->selectSection(QString::fromLatin1(path)));
}

project::Item freePanel(const std::string& id, furniture::PanelOrientation o, double length, double width,
                        geometry::Vec3 at) {
    auto panel = furniture::makePanel(domain::PartId(id + "/panel"), id,
                                      domain::MaterialId(project::defaults::kParticleboard18));
    panel.orientation = o;
    EXPECT_TRUE(panel.parameters.setValue("length", length).ok());
    EXPECT_TRUE(panel.parameters.setValue("width", width).ok());
    return project::Item{project::PanelItem{domain::AssemblyId(id), geometry::Transform::translation(at), std::move(panel)}};
}

QPoint pixelOf(const viewport::ViewportWidget& vp, const std::string& partId) {
    for (int y = 10; y < vp.height() - 10; y += 8)
        for (int x = 10; x < vp.width() - 10; x += 8)
            if (vp.partAt({x, y}) == partId) return {x, y};
    return {-1, -1};
}

} // namespace

/// Base cabinet (interior 564 x 684): shelves every 250 mm -> two shelves (top faces at 250 and
/// 500); then one partition by count, the shelf rule moves into "every compartment".
TEST(InteriorHardwareGui, ShelvesAndPartitionsByRule) {
    MainWindow w;
    w.show();
    ASSERT_TRUE(w.newFromTemplate(TemplateKind::BaseCabinet, std::nullopt));
    settle(200);
    Session& s = w.session();
    ASSERT_NE(w.inspector()->cabinetTabs(), nullptr);
    w.inspector()->cabinetTabs()->setCurrentIndex(2); // Interior
    settle();
    select(w, "");
    choose(child<QComboBox>(w, "shelfMode"), static_cast<int>(furniture::SpacingMode::Step));
    auto* value = child<QLineEdit>(w, "shelfValue");
    ASSERT_NE(value, nullptr);
    value->setText(QStringLiteral("250"));
    press(child<QPushButton>(w, "applyShelfRule"));
    const auto& interior = [&]() -> const furniture::Section& { return s.project().items[0].cabinet()->interior; };
    ASSERT_TRUE(interior().shelfRule.has_value());
    EXPECT_DOUBLE_EQ(interior().shelfRule->step, 250);
    ASSERT_NE(s.findPart("cab1/shelf.2"), nullptr);
    EXPECT_EQ(s.findPart("cab1/shelf.3"), nullptr);

    select(w, "");
    choose(child<QComboBox>(w, "dividerDirection"), static_cast<int>(furniture::SplitDirection::Vertical));
    choose(child<QComboBox>(w, "dividerMode"), static_cast<int>(furniture::SpacingMode::Count));
    child<QLineEdit>(w, "dividerValue")->setText(QStringLiteral("1"));
    press(child<QPushButton>(w, "applyDividerRule"));
    ASSERT_TRUE(interior().dividerRule.has_value());
    ASSERT_EQ(interior().children.size(), 1u);
    EXPECT_TRUE(interior().children[0].shelfRule.has_value());
    EXPECT_NE(s.findPart("cab1/partition.1"), nullptr);
    EXPECT_NE(s.findPart("cab1/shelf.2.2"), nullptr);
    // The template row has no size of its own.
    select(w, "1");
    EXPECT_FALSE(child<QLineEdit>(w, "sectionSize")->isEnabled());
    select(w, "");
    press(child<QPushButton>(w, "removeDividerRule"));
    EXPECT_FALSE(interior().dividerRule.has_value());
    EXPECT_TRUE(interior().shelfRule.has_value());
    // A bad value is shown, nothing changes.
    select(w, "");
    choose(child<QComboBox>(w, "shelfMode"), static_cast<int>(furniture::SpacingMode::Step));
    child<QLineEdit>(w, "shelfValue")->setText(QStringLiteral("10"));
    const auto steps = s.document().undoCount();
    child<QPushButton>(w, "applyShelfRule")->click();
    settle();
    EXPECT_EQ(s.document().undoCount(), steps);
    auto* error = w.inspector()->findChild<QLabel*>(QStringLiteral("interiorError"));
    ASSERT_NE(error, nullptr);
    EXPECT_FALSE(error->text().isEmpty());
}

TEST(InteriorHardwareGui, CloseEdgesFromTheContextMenu) {
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    Session& s = w.session();
    s.newProject();
    ASSERT_TRUE(s.execute(project::commands::addItem(
                              freePanel("p1", furniture::PanelOrientation::Horizontal, 600, 300, {0, 0, 300})))
                    .ok());
    auto* vp = w.findChild<viewport::ViewportWidget*>(QStringLiteral("viewport"));
    ASSERT_NE(vp, nullptr);
    vp->setAnimationDuration(0);
    vp->zoomExtents();
    settle(200);
    const QPoint at = pixelOf(*vp, "p1/panel");
    ASSERT_GE(at.x(), 0);
    bool shown = false;
    auto c = QObject::connect(w.contextMenus(), &ContextMenuController::menuAboutToShow, &w, [&shown](QMenu* menu) {
        shown = true;
        QTimer::singleShot(50, menu, [menu] {
            QAction* a = menu->findChild<QAction*>(QStringLiteral("ctxCloseEdges:visible:eb.generic.abs2"));
            EXPECT_NE(a, nullptr);
            if (a) a->trigger();
            menu->close();
        });
    });
    QTest::mouseClick(vp, Qt::RightButton, Qt::NoModifier, at);
    settle();
    QObject::disconnect(c);
    ASSERT_TRUE(shown);
    for (const auto& e : s.project().findItem("p1")->panel()->panel.edges)
        EXPECT_EQ(e.value_or(domain::EdgeBandId("-")).str(), project::defaults::kAbs2);
}

TEST(InteriorHardwareGui, PanelsBetweenAndConnectorDialogs) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    s.newProject();
    ASSERT_TRUE(s.execute(project::commands::addItem(
                              freePanel("left", furniture::PanelOrientation::VerticalSide, 720, 560, {0, 0, 0})))
                    .ok());
    ASSERT_TRUE(s.execute(project::commands::addItem(
                              freePanel("right", furniture::PanelOrientation::VerticalSide, 720, 560, {782, 0, 0})))
                    .ok());
    {
        PanelsBetweenDialog dialog(s, {"left", "right"}, &w);
        auto* preview = dialog.findChild<QLabel*>(QStringLiteral("boardPreview"));
        ASSERT_NE(preview, nullptr);
        EXPECT_TRUE(preview->text().contains(QStringLiteral("764"))) << preview->text().toStdString();
        dialog.accept();
    }
    ASSERT_EQ(s.project().items.size(), 4u); // two shelves (count 2 by default)

    // Connect the left side and the lower shelf, then replace confirmats by cam locks + dowels.
    ASSERT_TRUE(s.execute(project::commands::autoConnect({"left", s.project().items[2].id()}, {})).ok());
    ASSERT_EQ(s.project().joints.size(), 1u);
    {
        JointPatternDialog dialog(s, "joint.1", &w);
        dialog.findChild<QSpinBox*>(QStringLiteral("jointCount"))->setValue(4);
        dialog.accept();
    }
    EXPECT_EQ(s.project().joints[0].connector.count, 4);
    {
        ReplaceConnectorsDialog dialog(s, {}, &w);
        EXPECT_TRUE(dialog.findChild<QLabel*>(QStringLiteral("replaceUsage"))->text().contains(QStringLiteral("1")));
        dialog.accept();
    }
    EXPECT_EQ(s.project().joints[0].connector.type, project::ConnectorType::CamLock);
    EXPECT_TRUE(s.project().joints[0].connector.addDowels);
    EXPECT_NE(w.findChild<QAction*>(QStringLiteral("replaceConnectors")), nullptr);
}

} // namespace fos::app::gui
