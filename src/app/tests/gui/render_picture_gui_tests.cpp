// SPDX-License-Identifier: AGPL-3.0-only
// Render tab: choosing and removing the picture of a material, undo, and a missing file.
#include "main_window.hpp"
#include "render_workspace.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHeaderView>
#include <QImage>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <gtest/gtest.h>

#include <functional>

namespace fos::app::gui {
namespace {

/// Runs `action` on the next modal dialog, once it is open.
void onDialog(const std::function<void(QDialog&)>& action) {
    QTimer::singleShot(100, qApp, [action] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog == nullptr) {
            ADD_FAILURE() << "no dialog";
            return;
        }
        action(*dialog);
    });
}

QPushButton* pictureButton(RenderWorkspace& r) {
    const int column = 5; // "Picture"
    return qobject_cast<QPushButton*>(r.materialTable()->cellWidget(0, column));
}

TEST(GuiRenderPicture, ChooseClearUndoAndMissingFile) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    MainWindow w;
    w.show();
    ASSERT_TRUE(w.newFromTemplate(TemplateKind::BaseCabinet, std::nullopt));
    Session& s = w.session();
    ASSERT_TRUE(s.saveAs(std::filesystem::path(dir.filePath(QStringLiteral("job.fosp")).toStdU16String())));
    const QString file = dir.filePath(QStringLiteral("oak.png"));
    QImage img(4, 2, QImage::Format_RGB32);
    img.fill(qRgb(150, 110, 70));
    ASSERT_TRUE(img.save(file));
    RenderWorkspace& r = *w.renderWorkspace();
    w.workspaces()->setCurrentWidget(&r);
    const auto material = [&] { return s.project().libraries.materials.at(0); };
    const std::string before = material().texture;
    ASSERT_NE(pictureButton(r), nullptr);
    // In sight without scrolling: right after the material name.
    EXPECT_EQ(r.materialTable()->horizontalHeader()->visualIndex(5), 1);

    onDialog([&](QDialog& d) {
        d.findChild<QLineEdit*>(QStringLiteral("pictureFile"))->setText(file);
        d.findChild<QDoubleSpinBox*>(QStringLiteral("pictureWidth"))->setValue(800);
        d.findChild<QCheckBox*>(QStringLiteral("pictureMirrored"))->setChecked(true);
        d.accept();
    });
    pictureButton(r)->click();
    EXPECT_EQ(material().texture, "oak.png"); // inside the project folder: relative
    EXPECT_EQ(materialTexture(material()), (MaterialTexture{"oak.png", 800, true, false}));
    EXPECT_EQ(pictureButton(r)->text(), QStringLiteral("oak.png"));
    ASSERT_TRUE(s.undo());
    EXPECT_EQ(material().texture, before);
    ASSERT_TRUE(s.redo());
    EXPECT_EQ(material().texture, "oak.png");

    onDialog([](QDialog& d) { d.findChild<QPushButton*>(QStringLiteral("pictureClear"))->click(); });
    pictureButton(r)->click();
    EXPECT_EQ(material().texture, "");
    EXPECT_FALSE(materialTexture(material()).has_value());
    ASSERT_TRUE(s.undo()); // one step brings it back
    EXPECT_EQ(material().texture, "oak.png");

    // A file that does not exist is refused and changes nothing.
    const auto revision = s.revision();
    QString message;
    onDialog([&](QDialog& d) {
        if (auto* box = qobject_cast<QMessageBox*>(&d)) message = box->text();
        d.accept();
    });
    EXPECT_FALSE(r.setMaterialPicture(material().id.str(), MaterialTexture{"nowhere.png", 0}));
    EXPECT_TRUE(message.contains(QStringLiteral("nowhere.png"))) << message.toStdString();
    EXPECT_EQ(s.revision(), revision);

    // The stored file disappears: the render still runs and says which file is missing.
    ASSERT_TRUE(QFile::remove(file));
    r.start();
    EXPECT_TRUE(r.isRendering());
    EXPECT_TRUE(r.pictureProblems().contains(QStringLiteral("oak.png"))) << r.pictureProblems().toStdString();
    r.stop();
    QTest::qWait(100);
}

} // namespace
} // namespace fos::app::gui
