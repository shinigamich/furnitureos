// SPDX-License-Identifier: AGPL-3.0-only
// GUI test of the Bend section of a free panel (ADR-0009) through the widgets. main() is in
// gui_smoke_tests.cpp.
#include "bend_editor.hpp"
#include "fos/app/panel_tools.hpp"
#include "fos/app/session.hpp"
#include "inspector_panel.hpp"
#include "main_window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTest>

#include <gtest/gtest.h>

#include <numbers>

namespace fos::app::gui {
namespace {

void wait(int ms = 150) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

template <class W> W* child(QWidget* parent, const char* name) {
    return parent->findChild<W*>(QString::fromLatin1(name));
}

BendEditor* editor(MainWindow& w) {
    wait();
    return w.inspector()->findChild<BendEditor*>();
}

// Add panel (600 x 300 x 18), then tick "Bent panel": R 300 inner, 90 deg, straights 100 / 50.
// Flat blank 100 + pi/2 x 309 + 50 = 635.38 mm.
TEST(BendGui, BendAPanelEditRefuseUndo) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    AddPanelRequest req;
    req.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(s, req);
    ASSERT_TRUE(id.ok()) << id.error().message;
    const std::string partId = id.value() + "/panel";

    BendEditor* e = editor(w);
    ASSERT_NE(e, nullptr);
    auto* bent = child<QCheckBox>(e, "bendEnabled");
    ASSERT_NE(bent, nullptr);
    EXPECT_FALSE(bent->isChecked());
    EXPECT_FALSE(child<QLineEdit>(e, "bendRadius")->isEnabled());
    bent->setChecked(true);
    EXPECT_TRUE(child<QLineEdit>(e, "bendRadius")->isEnabled());
    child<QLineEdit>(e, "bendRadius")->setText(QStringLiteral("300"));
    child<QLineEdit>(e, "bendStraightBefore")->setText(QStringLiteral("100"));
    child<QLineEdit>(e, "bendStraightAfter")->setText(QStringLiteral("50"));
    child<QPushButton>(e, "bendApply")->click();
    wait();
    const domain::Part* p = s.findPart(partId);
    ASSERT_NE(p, nullptr);
    ASSERT_TRUE(p->bend.has_value());
    EXPECT_NEAR(p->length, 150 + std::numbers::pi / 2 * 309, 1e-9);

    // After the rebuild the section shows the stored bend and its summary.
    e = editor(w);
    ASSERT_NE(e, nullptr);
    EXPECT_TRUE(child<QCheckBox>(e, "bendEnabled")->isChecked());
    EXPECT_EQ(child<QLineEdit>(e, "bendRadius")->text(), QStringLiteral("300"));
    EXPECT_EQ(child<QLineEdit>(e, "bendStraightAfter")->text(), QStringLiteral("50"));
    EXPECT_TRUE(child<QLabel>(e, "bendSummary")->text().contains(QStringLiteral("635.4")));

    // Face B inside, refused radius, then Reset.
    auto* direction = child<QComboBox>(e, "bendDirection");
    direction->setCurrentIndex(direction->findData(static_cast<int>(domain::BendDirection::TowardB)));
    const auto revision = s.revision();
    child<QLineEdit>(e, "bendAngle")->setText(QStringLiteral("200"));
    EXPECT_FALSE(e->apply());
    EXPECT_TRUE(e->errorText().contains(QStringLiteral("180"))) << e->errorText().toStdString();
    EXPECT_EQ(s.revision(), revision);
    child<QPushButton>(e, "bendReset")->click();
    EXPECT_EQ(child<QLineEdit>(e, "bendAngle")->text(), QStringLiteral("90"));
    EXPECT_TRUE(e->errorText().isEmpty());

    direction->setCurrentIndex(direction->findData(static_cast<int>(domain::BendDirection::TowardB)));
    ASSERT_TRUE(e->apply());
    wait();
    EXPECT_EQ(s.findPart(partId)->bend->direction, domain::BendDirection::TowardB);

    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.findPart(partId)->bend->direction, domain::BendDirection::TowardA);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_FALSE(s.findPart(partId)->bend.has_value());
    EXPECT_NEAR(s.findPart(partId)->length, 600, 1e-9);
}

} // namespace
} // namespace fos::app::gui
