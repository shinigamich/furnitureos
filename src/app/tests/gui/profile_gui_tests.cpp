// SPDX-License-Identifier: AGPL-3.0-only
// GUI tests of profile parts (ADR-0010): Add profile dialog, the Profile section of Properties,
// the profile sections page of the library editor and the profile bars of the Cutting workspace.
// main() is in gui_smoke_tests.cpp.
#include "add_profile_dialog.hpp"
#include "cutting_workspace.hpp"
#include "edit_tools_controller.hpp"
#include "fos/app/profile_tools.hpp"
#include "fos/app/session.hpp"
#include "inspector_panel.hpp"
#include "library_window.hpp"
#include "main_window.hpp"
#include "profile_cutting_box.hpp"
#include "profile_editor.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTest>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace fos::app::gui {
namespace {

void wait(int ms = 150) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

template <class W> W* child(QWidget* parent, const char* name) {
    return parent->findChild<W*>(QString::fromLatin1(name));
}

AddProfileRequest bar(double length) {
    AddProfileRequest r;
    r.sectionId = "prof.generic.bar40x20";
    r.length = length;
    return r;
}

TEST(ProfileGui, AddProfileDialogPreviewsAndRefuses) {
    MainWindow w;
    Session& s = w.session();
    ASSERT_NE(w.editTools()->addProfileAction(), nullptr);
    AddProfileDialog dialog(s, {});
    EXPECT_EQ(dialog.sectionBox()->count(), 6); // the generic built-ins
    child<QDoubleSpinBox>(&dialog, "profileLength")->setValue(500);
    child<QDoubleSpinBox>(&dialog, "profileX")->setValue(100);
    child<QDoubleSpinBox>(&dialog, "profileZ")->setValue(720);
    // 500 x 40 x 20 box at (100, 0, 720).
    EXPECT_TRUE(dialog.preview()->text().contains(QStringLiteral("500 × 40 × 20"))) << dialog.preview()->text().toStdString();
    EXPECT_TRUE(dialog.preview()->text().contains(QStringLiteral("(100, 0, 720)")));
    // Mitres that meet: the preview shows the domain's refusal.
    child<QDoubleSpinBox>(&dialog, "profileLength")->setValue(60);
    child<QDoubleSpinBox>(&dialog, "profileStartAngle")->setValue(45);
    child<QDoubleSpinBox>(&dialog, "profileEndAngle")->setValue(45);
    EXPECT_TRUE(dialog.preview()->text().contains(QStringLiteral("mitres meet")));
    child<QDoubleSpinBox>(&dialog, "profileLength")->setValue(500);
    const auto r = dialog.request();
    EXPECT_DOUBLE_EQ(r.startCut.angle, 45);
    ASSERT_TRUE(applyAddProfile(s, r).ok());
    EXPECT_EQ(s.project().items.size(), 1u);
}

TEST(ProfileGui, PropertiesEditTheProfileWithUndo) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    ASSERT_TRUE(applyAddProfile(s, bar(500)).ok());
    wait();
    auto* editor = w.inspector()->findChild<ProfileEditor*>();
    ASSERT_NE(editor, nullptr);
    EXPECT_EQ(editor->sectionBox()->currentData().toString(), QStringLiteral("prof.generic.bar40x20"));
    auto* summary = child<QLabel>(editor, "profileSummary");
    EXPECT_TRUE(summary->text().contains(QStringLiteral("Short length: 500 mm"))) << summary->text().toStdString();
    EXPECT_TRUE(summary->text().contains(QStringLiteral("unknown")));

    child<QDoubleSpinBox>(editor, "profileLength")->setValue(600);
    child<QDoubleSpinBox>(editor, "profileStartAngle")->setValue(45);
    child<QDoubleSpinBox>(editor, "profileEndAngle")->setValue(45);
    child<QPushButton>(editor, "profileApply")->click();
    wait();
    const auto* p = s.project().findItem("profile1")->profile();
    EXPECT_DOUBLE_EQ(p->length, 600);
    EXPECT_DOUBLE_EQ(p->startCut.angle, 45);
    editor = w.inspector()->findChild<ProfileEditor*>();
    ASSERT_NE(editor, nullptr);
    // 600 - 2 x 40 = 520 mm on the short side.
    EXPECT_TRUE(child<QLabel>(editor, "profileSummary")->text().contains(QStringLiteral("Short length: 520 mm")));

    // Refused: mitres meet at 70 mm; the project is unchanged and the message shows inline.
    const auto revision = s.revision();
    child<QDoubleSpinBox>(editor, "profileLength")->setValue(70);
    EXPECT_FALSE(editor->apply());
    EXPECT_TRUE(editor->errorText().contains(QStringLiteral("mitres meet")));
    EXPECT_EQ(s.revision(), revision);

    // Switching to a built-in section adds it to the library in the same undo step.
    editor->sectionBox()->setCurrentIndex(editor->sectionBox()->findData(QStringLiteral("prof.generic.tube_sq20x2")));
    child<QDoubleSpinBox>(editor, "profileLength")->setValue(600);
    EXPECT_TRUE(editor->apply());
    wait();
    EXPECT_EQ(s.project().libraries.profileSections.size(), 2u);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().libraries.profileSections.size(), 1u);
    EXPECT_EQ(s.project().findItem("profile1")->profile()->section.str(), "prof.generic.bar40x20");
}

TEST(LibraryGui, EdgeBandPreMillingField) {
    MainWindow w;
    Session& s = w.session();
    LibraryWindow libraries(s, &w);
    LibraryPage* page = libraries.page(LibraryCategory::EdgeBand);
    ASSERT_NE(page, nullptr);
    page->startNew();
    auto* field = child<QDoubleSpinBox>(page, "libraryPreMill");
    EXPECT_EQ(field->value(), 0.0);
    EXPECT_FALSE(field->toolTip().isEmpty());
    const domain::EdgeBandId id(child<QLineEdit>(page, "libraryId")->text().toStdString());
    field->setValue(0.5);
    page->apply();
    EXPECT_TRUE(page->messageLabel()->text().isEmpty()) << page->messageLabel()->text().toStdString();
    const auto* band = s.project().libraries.findEdgeBand(id);
    ASSERT_NE(band, nullptr);
    EXPECT_DOUBLE_EQ(band->preMillAllowance, 0.5);
}

TEST(ProfileGui, LibraryPageMakesSectionsFromShapesAndDxf) {
    MainWindow w;
    Session& s = w.session();
    LibraryWindow libraries(s, &w);
    LibraryPage* page = libraries.page(LibraryCategory::ProfileSection);
    ASSERT_NE(page, nullptr);
    EXPECT_EQ(libraries.tabs()->count(), 4);
    EXPECT_EQ(page->list()->count(), 0);
    page->startNew();
    child<QLineEdit>(page, "libraryName")->setText(QStringLiteral("Tube 40 x 20"));
    auto* shape = child<QComboBox>(page, "profileShape");
    shape->setCurrentIndex(shape->findData(static_cast<int>(ProfileShapeKind::RectangularTube)));
    child<QDoubleSpinBox>(page, "profileShapeA")->setValue(40);
    child<QDoubleSpinBox>(page, "profileShapeB")->setValue(20);
    child<QDoubleSpinBox>(page, "profileShapeC")->setValue(2);
    child<QDoubleSpinBox>(page, "profileStockLength")->setValue(6000);
    child<QDoubleSpinBox>(page, "profilePricePerMetre")->setValue(3.2);
    EXPECT_TRUE(child<QLabel>(page, "profileSectionSummary")->text().contains(QStringLiteral("224.0")));
    page->apply();
    EXPECT_TRUE(page->messageLabel()->text().isEmpty()) << page->messageLabel()->text().toStdString();
    ASSERT_EQ(s.project().libraries.profileSections.size(), 1u);
    const auto& section = s.project().libraries.profileSections[0];
    EXPECT_EQ(section.id.str(), "section1");
    EXPECT_NEAR(domain::sectionArea(section.outline), 224, 1e-9);
    EXPECT_DOUBLE_EQ(section.pricePerMetre, 3.2);

    // DXF outline 30 x 10 with a d 6 hole replaces the shape of the selected entry.
    const auto path = std::filesystem::temp_directory_path() / "fos_profile_gui_section.dxf";
    {
        std::ofstream out(path);
        out << "0\nSECTION\n2\nENTITIES\n"
            << "0\nLWPOLYLINE\n8\n0\n90\n4\n70\n1\n10\n0\n20\n0\n10\n30\n20\n0\n10\n30\n20\n10\n10\n0\n20\n10\n"
            << "0\nCIRCLE\n8\n0\n10\n15\n20\n5\n40\n3\n0\nENDSEC\n0\nEOF\n";
    }
    page->selectEntry("section1");
    ASSERT_TRUE(importProfileSectionDxfIntoPage(page, QString::fromStdString(path.string())));
    page->apply();
    std::filesystem::remove(path);
    EXPECT_EQ(s.project().libraries.profileSections[0].outline.holes.size(), 1u);
    EXPECT_NEAR(domain::sectionBounds(s.project().libraries.profileSections[0].outline).max.x, 30, 1e-9);

    // In use: Delete is refused with the command's message.
    AddProfileRequest r = bar(500);
    r.sectionId = "section1";
    ASSERT_TRUE(applyAddProfile(s, r).ok());
    page->selectEntry("section1");
    page->deleteCurrent();
    EXPECT_FALSE(page->messageLabel()->text().isEmpty());
    EXPECT_EQ(s.project().libraries.profileSections.size(), 1u);
}

TEST(ProfileGui, CuttingWorkspaceShowsProfileBars) {
    MainWindow w;
    w.show();
    Session& s = w.session();
    w.workspaces()->setCurrentWidget(w.cuttingWorkspace());
    wait();
    ProfileCuttingBox* box = w.cuttingWorkspace()->profileCutting();
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(box->isHidden()); // no profiles yet
    for (double length : {500.0, 600.0, 700.0}) ASSERT_TRUE(applyAddProfile(s, bar(length)).ok());
    wait();
    EXPECT_FALSE(box->isHidden());
    ASSERT_EQ(box->summary()->rowCount(), 1);
    EXPECT_EQ(box->summary()->item(0, 1)->text(), QStringLiteral("3"));
    EXPECT_EQ(box->summary()->item(0, 3)->text(), QStringLiteral("1"));
    EXPECT_EQ(box->summary()->item(0, 7)->text(), QStringLiteral("valid"));
    EXPECT_TRUE(box->barView()->hasDocument());

    // Kerf 4 mm: one undo step, stored in the project.
    box->kerf()->setValue(4);
    EXPECT_TRUE(box->apply());
    ASSERT_TRUE(s.project().cutting.profiles.has_value());
    EXPECT_DOUBLE_EQ(s.project().cutting.profiles->defaults.kerf, 4);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_FALSE(s.project().cutting.profiles.has_value());
}

} // namespace
} // namespace fos::app::gui
