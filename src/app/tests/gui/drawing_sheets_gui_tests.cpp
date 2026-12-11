// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: Drawing Studio sheet panel — the ESKD title block group switches the sheet to the
// ESKD frame with the typed designation (one undo step), and "Create part drawings" adds sheets
// of part views in one undo step.
#include "drawing_studio.hpp"
#include "drawing_studio_canvas.hpp"
#include "fos/app/session.hpp"

#include <QApplication>
#include <QGroupBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTest>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 60) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

const drawings::Text* findText(const drawings::Sheet& s, const std::string& elementId) {
    for (const drawings::Primitive& p : s.primitives)
        if (const auto* t = std::get_if<drawings::Text>(&p); t && t->elementId == elementId) return t;
    return nullptr;
}

QPushButton* buttonNamed(QWidget& root, const QString& text) {
    for (QPushButton* b : root.findChildren<QPushButton*>())
        if (b->text() == text) return b;
    return nullptr;
}

class SheetsFixture {
public:
    SheetsFixture() {
        EXPECT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
        studio.resize(1400, 900);
        studio.show();
        EXPECT_TRUE(QTest::qWaitForWindowExposed(&studio));
        settle(150);
        studio.addSheet();
        settle();
    }
    std::size_t undo() const { return s.document().undoCount(); }

    Session s;
    DrawingStudio studio{s};
};

TEST(DrawingSheetsGui, EskdGroupSwitchesTheSheetToTheEskdTitleBlock) {
    SheetsFixture f;
    ASSERT_EQ(f.studio.document().sheets.size(), 1u);
    auto* eskd = f.studio.findChild<QGroupBox*>(QStringLiteral("studioEskd"));
    ASSERT_NE(eskd, nullptr);
    EXPECT_FALSE(eskd->isChecked());
    eskd->setChecked(true);
    const auto edits = eskd->findChildren<QLineEdit*>();
    ASSERT_GE(edits.size(), 5);
    edits.front()->setText(QStringLiteral("KC-800.01")); // designation
    QPushButton* apply = buttonNamed(f.studio, QStringLiteral("Apply sheet"));
    ASSERT_NE(apply, nullptr);
    const std::size_t before = f.undo();
    QTest::mouseClick(apply, Qt::LeftButton);
    settle();
    const drawings::DraftSheet& sheet = f.studio.document().sheets.at(0);
    EXPECT_EQ(sheet.titleStyle, drawings::TitleBlockStyle::Eskd);
    EXPECT_EQ(sheet.eskd.designation, "KC-800.01");
    EXPECT_EQ(f.undo(), before + 1);
    ASSERT_NE(f.studio.canvas()->render(), nullptr);
    const drawings::Text* t = findText(f.studio.canvas()->render()->sheet, "sheet/title.designation");
    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->text, "KC-800.01");
}

TEST(DrawingSheetsGui, CreatePartDrawingsAddsSheetsInOneUndoStep) {
    SheetsFixture f;
    const std::size_t before = f.undo();
    PartDrawingSheetsOptions o;
    o.format = drawings::PaperFormat::A3;
    o.orientation = drawings::PaperOrientation::Landscape;
    f.studio.createPartDrawings(o);
    settle();
    const drawings::DraftDocument& d = f.studio.document();
    ASSERT_GT(d.sheets.size(), 1u);
    EXPECT_EQ(f.undo(), before + 1);
    std::size_t views = 0;
    for (std::size_t i = 1; i < d.sheets.size(); ++i)
        for (const drawings::SheetView& v : d.sheets[i].views) {
            EXPECT_EQ(v.kind, drawings::SheetViewKind::Part);
            EXPECT_GE(v.quantity, 1);
            ++views;
        }
    EXPECT_GT(views, 0u);
    ASSERT_NE(f.studio.canvas()->render(), nullptr);
    for (const drawings::RenderedSheetView& v : f.studio.canvas()->render()->views) EXPECT_TRUE(v.ok) << v.problem;
}

} // namespace
} // namespace fos::app::gui
