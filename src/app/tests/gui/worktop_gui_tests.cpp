// SPDX-License-Identifier: AGPL-3.0-only
// GUI: L-shaped worktop dialog, Edit worktop and Update worktops and plinths. main() is in
// gui_smoke_tests.cpp. FOS_APP_SHOT_DIR=<dir> saves w3-worktop-corner.png / -update.png.
#include "fos/app/worktop_form.hpp"
#include "main_window.hpp"
#include "worktop_dialog.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTest>
#include <QTreeWidget>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void shot(QWidget& w, const char* name) {
    QApplication::processEvents();
    QTest::qWait(150);
    const QString dir = qEnvironmentVariable("FOS_APP_SHOT_DIR");
    if (!dir.isEmpty()) w.grab().save(QDir(dir).filePath(QLatin1String(name)));
}

/// Three base cabinets along the back wall and two turned ones against the right-hand wall.
void cornerKitchen(Session& s) {
    const TemplateSize size{600, 720, 560};
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, size).ok());
    for (int i = 0; i < 4; ++i) ASSERT_TRUE(s.addFromTemplate(TemplateKind::BaseCabinet, size).ok());
    const auto id = [&](std::size_t i) { return s.project().items[i].id(); };
    for (std::size_t i = 0; i < 3; ++i)
        ASSERT_TRUE(s.execute(project::commands::setPlacement(
                                  id(i), geometry::Transform::translation({600.0 * static_cast<double>(i), 0, 0})))
                        .ok());
    for (std::size_t i = 0; i < 2; ++i)
        ASSERT_TRUE(s.execute(project::commands::setPlacement(
                                  id(3 + i), {{0, -1, 0}, {1, 0, 0}, {0, 0, 1},
                                              {1840, -60 - 600.0 * static_cast<double>(i), 0}}))
                        .ok());
}

QAction* action(MainWindow& w, const char* name) { return w.findChild<QAction*>(QString::fromLatin1(name)); }

} // namespace

TEST(WorktopGui, CornerDialogEditAndUpdate) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    cornerKitchen(s);
    ASSERT_NE(action(w, "actionEditWorktop"), nullptr);
    ASSERT_NE(action(w, "actionUpdateKitchen"), nullptr);
    EXPECT_FALSE(action(w, "actionEditWorktop")->isEnabled());

    WorktopDialog dialog(s.project(), Selection{}, &w);
    dialog.show();
    auto* table = dialog.findChild<QTableWidget*>(QStringLiteral("worktopCutouts"));
    ASSERT_NE(table, nullptr);
    ASSERT_TRUE(dialog.request().corner.has_value());
    EXPECT_EQ(dialog.request().itemIds.size(), 3u);
    EXPECT_EQ(dialog.request().corner->itemIds.size(), 2u);
    EXPECT_FALSE(table->isColumnHidden(6)); // the run of each cut-out
    ASSERT_TRUE(dialog.preview().ok) << dialog.preview().error.toStdString();
    ASSERT_EQ(dialog.preview().pieceIds.size(), 2u);
    shot(dialog, "w3-worktop-corner.png");
    ASSERT_TRUE(applyWorktop(s, dialog.request()).ok());
    EXPECT_TRUE(action(w, "actionEditWorktop")->isEnabled());

    // Edit: the same values come back; a second run through is applied as one step.
    auto stored = selectedWorktop(s.project(), s.selection());
    ASSERT_TRUE(stored.ok()) << stored.error().message;
    WorktopDialog edit(s.project(), s.selection(), &w, &stored.value());
    EXPECT_EQ(edit.request().itemIds, stored.value().worktop->itemIds);
    ASSERT_TRUE(edit.preview().ok) << edit.preview().error.toStdString();
    auto* through = edit.findChild<QComboBox*>(QStringLiteral("worktopThrough"));
    ASSERT_NE(through, nullptr);
    through->setCurrentIndex(1);
    ASSERT_TRUE(edit.preview().ok) << edit.preview().error.toStdString();
    const auto steps = s.document().undoCount();
    ASSERT_TRUE(applyWorktopEdit(s, stored.value().key, edit.request()).ok());
    EXPECT_EQ(s.document().undoCount(), steps + 1);

    // A piece changed by hand and a wider cabinet: the update asks before overwriting.
    const std::string piece = stored.value().key;
    ASSERT_TRUE(s.execute(project::commands::setParameter(piece, "length", 1500)).ok());
    ASSERT_TRUE(s.execute(project::commands::setParameter(s.project().items[4].id(), "width", 700)).ok());
    KitchenUpdateDialog update(s.project(), &w);
    update.show();
    auto* ok = update.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    EXPECT_FALSE(ok->isEnabled());
    shot(update, "w3-worktop-update.png");
    auto* tree = update.findChild<QTreeWidget*>(QStringLiteral("kitchenUpdateTree"));
    ASSERT_NE(tree, nullptr);
    ASSERT_EQ(tree->topLevelItemCount(), 1);
    QTreeWidgetItem* top = tree->topLevelItem(0);
    top->child(top->childCount() - 1)->setCheckState(0, Qt::Checked);
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(update.overwrite(), std::set<std::string>{piece});
}

TEST(WorktopGui, UpdateOffersCabinetsBesideTheRun) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    const TemplateSize size{600, 720, 560};
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, size).ok());
    ASSERT_TRUE(s.addFromTemplate(TemplateKind::BaseCabinet, size).ok());
    std::vector<std::string> ids;
    for (const auto& item : s.project().items) ids.push_back(item.id());
    ASSERT_TRUE(applyWorktop(s, defaultWorktopRequest(s.project(), ids)).ok());
    const std::string key = s.selection().itemId;
    ASSERT_TRUE(s.addFromTemplate(TemplateKind::BaseCabinet, size).ok());

    KitchenUpdateDialog dialog(s.project(), &w);
    dialog.show();
    auto* ok = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("kitchenUpdateTree"));
    ASSERT_NE(tree, nullptr);
    ASSERT_EQ(tree->topLevelItemCount(), 1);
    QTreeWidgetItem* top = tree->topLevelItem(0);
    ASSERT_EQ(top->childCount(), 3); // the piece now, the piece when extended, the box
    EXPECT_FALSE(ok->isEnabled());
    EXPECT_FALSE(top->child(0)->isHidden());
    EXPECT_TRUE(top->child(1)->isHidden());
    top->child(2)->setCheckState(0, Qt::Checked);
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_TRUE(top->child(0)->isHidden());
    EXPECT_FALSE(top->child(1)->isHidden());
    EXPECT_EQ(top->child(1)->text(1), QStringLiteral("1200 mm"));
    EXPECT_EQ(top->child(1)->text(2), QStringLiteral("1800 mm"));
    EXPECT_EQ(dialog.extend(), std::set<std::string>{key});
    EXPECT_TRUE(dialog.overwrite().empty());
    shot(dialog, "worktop-neighbours.png");
    top->child(2)->setCheckState(0, Qt::Unchecked);
    EXPECT_FALSE(ok->isEnabled());
}

TEST(WorktopGui, UpdateRebuildsAfterACabinetWasReplaced) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    const TemplateSize size{600, 720, 560};
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, size).ok());
    ASSERT_TRUE(s.addFromTemplate(TemplateKind::BaseCabinet, size).ok());
    ASSERT_TRUE(s.addFromTemplate(TemplateKind::BaseCabinet, size).ok());
    std::vector<std::string> ids;
    for (const auto& item : s.project().items) ids.push_back(item.id());
    ASSERT_TRUE(applyWorktop(s, defaultWorktopRequest(s.project(), ids)).ok());
    const std::string key = s.selection().itemId;
    ASSERT_TRUE(s.execute(project::commands::removeItem(ids.back())).ok());

    KitchenUpdateDialog dialog(s.project(), &w);
    dialog.show();
    auto* ok = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    QTreeWidgetItem* top = dialog.findChild<QTreeWidget*>(QStringLiteral("kitchenUpdateTree"))->topLevelItem(0);
    ASSERT_EQ(top->childCount(), 2); // the piece and the box
    EXPECT_EQ(top->child(0)->text(1), QStringLiteral("1800 mm"));
    EXPECT_EQ(top->child(0)->text(2), QStringLiteral("1200 mm"));
    EXPECT_FALSE(ok->isEnabled());
    EXPECT_TRUE(top->text(3).startsWith(QStringLiteral("Left unchanged")));
    top->child(1)->setCheckState(0, Qt::Checked);
    EXPECT_TRUE(ok->isEnabled());
    EXPECT_EQ(top->text(3), QStringLiteral("Will be updated"));
    EXPECT_EQ(dialog.adapt(), std::set<std::string>{key});
    shot(dialog, "worktop-deleted-cabinet.png");
    const auto steps = s.document().undoCount();
    ASSERT_TRUE(applyKitchenUpdate(s, dialog.overwrite(), dialog.extend(), dialog.adapt()).ok());
    EXPECT_EQ(s.document().undoCount(), steps + 1);
    EXPECT_EQ(kitchenUpdateRows(s.project()).at(0).updatable, false);
}

} // namespace fos::app::gui
