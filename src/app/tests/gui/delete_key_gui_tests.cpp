// SPDX-License-Identifier: AGPL-3.0-only
// Delete in a list with its own "Remove" button acts on that list, never on the selected cabinet.
#include "fos/app/interior_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "cutting_workspace.hpp"
#include "main_window.hpp"

#include <QApplication>
#include <QComboBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTest>
#include <QTreeWidget>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

/// Opens every tab that hides `widget`.
void reveal(QWidget* widget) {
    for (QWidget* p = widget->parentWidget(); p; p = p->parentWidget())
        if (auto* tabs = qobject_cast<QTabWidget*>(p))
            for (int i = 0; i < tabs->count(); ++i)
                if (tabs->widget(i)->isAncestorOf(widget)) tabs->setCurrentIndex(i);
    settle();
}

class DeleteKeyGui : public testing::Test {
protected:
    void SetUp() override {
        w.show();
        w.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
        ASSERT_TRUE(s().newFromTemplate(TemplateKind::BaseCabinet).ok());
        id = s().project().items.front().id();
        s().selectItem(id);
        settle();
    }
    Session& s() { return w.session(); }
    void pressDelete(QWidget* widget) {
        widget->setFocus();
        QTest::keyClick(widget, Qt::Key_Delete);
        settle();
    }
    MainWindow w;
    std::string id;
};

TEST_F(DeleteKeyGui, InteriorTreeRemovesTheSplit) {
    ASSERT_TRUE(s().execute(splitCommand(id, "", furniture::SplitDirection::Vertical, 2)).ok());
    settle();
    auto* tree = w.findChild<QTreeWidget*>(QStringLiteral("interiorTree"));
    ASSERT_NE(tree, nullptr);
    reveal(tree);
    ASSERT_EQ(tree->topLevelItem(0)->childCount(), 2);
    tree->setCurrentItem(tree->topLevelItem(0));
    pressDelete(tree);
    ASSERT_EQ(s().project().items.size(), 1u);
    tree = w.findChild<QTreeWidget*>(QStringLiteral("interiorTree"));
    ASSERT_NE(tree, nullptr);
    EXPECT_EQ(tree->topLevelItem(0)->childCount(), 0);
    // Nothing to remove any more: still not the cabinet.
    pressDelete(tree);
    EXPECT_EQ(s().project().items.size(), 1u);
}

TEST_F(DeleteKeyGui, RemnantTableRemovesTheRemnant) {
    CuttingWorkspace* cutting = w.cuttingWorkspace();
    w.workspaces()->setCurrentWidget(cutting);
    settle();
    cutting->settingsScope()->setCurrentIndex(1); // the first material, as picked by the user
    emit cutting->settingsScope()->activated(1);
    settle();
    reveal(cutting->remnants());
    cutting->findChild<QPushButton*>(QStringLiteral("addRemnant"))->click();
    ASSERT_EQ(cutting->remnants()->rowCount(), 1);
    cutting->remnants()->setCurrentCell(0, 0);
    pressDelete(cutting->remnants());
    EXPECT_EQ(cutting->remnants()->rowCount(), 0);
    EXPECT_EQ(s().project().items.size(), 1u);
}

} // namespace
} // namespace fos::app::gui
