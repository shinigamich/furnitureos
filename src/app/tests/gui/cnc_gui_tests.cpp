// SPDX-License-Identifier: AGPL-3.0-only
// GUI (label `gui`): the CNC programs dialog - permanent warning, operator check box, stock state,
// background calculation and saving.
#include "cnc_dialog.hpp"
#include "fos/app/session.hpp"
#include "fos/formats/tool_table.hpp"
#include "main_window.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <QTranslator>

#include <gtest/gtest.h>

#include <memory>

namespace fos::app::gui {
namespace {

bool wait(const CncDialog& d) {
    return QTest::qWaitFor([&d] { return !d.isCalculating(); }, 60000);
}

/// Presses `button` of the message boxes that appear while the returned timer lives.
std::unique_ptr<QTimer> answerBoxes(QStringList& texts, QMessageBox::StandardButton button = QMessageBox::Ok) {
    auto timer = std::make_unique<QTimer>();
    QObject::connect(timer.get(), &QTimer::timeout, [&texts, button] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            texts << box->text();
            QAbstractButton* b = box->button(button);
            if (!b) b = box->buttons().front();
            b->click();
        }
    });
    timer->start(20);
    return timer;
}

TEST(CncGui, WarnsCalculatesAndSavesOnlyAfterTheOperatorCheck) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const auto jobs = cncJobs(s);
    ASSERT_GE(jobs.jobs.size(), 2u);
    CncDialog d(jobs);
    d.show();
    auto* banner = d.findChild<QLabel*>(QStringLiteral("cncBanner"));
    auto* save = d.findChild<QPushButton*>(QStringLiteral("cncSave"));
    auto* check = d.findChild<QCheckBox*>(QStringLiteral("cncOperatorCheck"));
    auto* stock = d.findChild<QComboBox*>(QStringLiteral("cncStock"));
    auto* table = d.findChild<QTableWidget*>(QStringLiteral("cncTable"));
    ASSERT_TRUE(banner && save && check && stock && table);
    EXPECT_TRUE(banner->isVisible());
    EXPECT_TRUE(banner->text().contains(QStringLiteral("fictional")));
    EXPECT_FALSE(check->isChecked());
    ASSERT_TRUE(wait(d));
    EXPECT_FALSE(save->isEnabled()); // no confirmation yet
    QTemporaryDir dir;
    EXPECT_FALSE(d.saveTo(dir.path()));
    check->setChecked(true);
    EXPECT_TRUE(save->isEnabled());
    EXPECT_TRUE(banner->isVisible()); // the warning stays

    QStringList texts;
    {
        const auto timer = answerBoxes(texts);
        EXPECT_TRUE(d.saveTo(dir.path()));
    }
    ASSERT_EQ(texts.size(), 1);
    EXPECT_TRUE(texts[0].contains(QStringLiteral("UNVERIFIED")));
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files).size(), static_cast<int>(jobs.jobs.size()));

    // Another stock state: everything is computed again, nothing old can be saved meanwhile.
    stock->setCurrentIndex(1);
    EXPECT_FALSE(save->isEnabled());
    ASSERT_TRUE(wait(d));
    EXPECT_TRUE(save->isEnabled());
    // One row only.
    d.findChild<QPushButton*>(QStringLiteral("cncNone"))->click();
    EXPECT_FALSE(save->isEnabled());
    table->item(0, 0)->setCheckState(Qt::Checked);
    EXPECT_TRUE(save->isEnabled());
    {
        const auto timer = answerBoxes(texts);
        EXPECT_TRUE(d.saveTo(dir.path()));
    }
    EXPECT_EQ(QDir(dir.path()).entryList({QStringLiteral("*_blank.nc")}, QDir::Files).size(), 1);
    // Saving again asks; Cancel writes nothing.
    texts.clear();
    {
        const auto timer = answerBoxes(texts, QMessageBox::Cancel);
        EXPECT_FALSE(d.saveTo(dir.path()));
    }
    ASSERT_EQ(texts.size(), 1);
    EXPECT_TRUE(texts[0].contains(QStringLiteral("_blank.nc")));
}

TEST(CncGui, ClosingOrChangingWhileCalculating) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::WardrobeSection).ok());
    { CncDialog d(cncJobs(s)); } // destroyed at once: the worker is stopped and joined
    CncDialog d(cncJobs(s));
    auto* stock = d.findChild<QComboBox*>(QStringLiteral("cncStock"));
    for (int i = 0; i < 6; ++i) {
        stock->setCurrentIndex(1 - i % 2);
        QTest::qWait(3);
    }
    stock->setCurrentIndex(1);
    ASSERT_TRUE(wait(d));
    int ready = 0;
    for (int row = 0; row < d.findChild<QTableWidget*>(QStringLiteral("cncTable"))->rowCount(); ++row) {
        ASSERT_TRUE(d.result(row).has_value()) << row;
        if (!d.result(row)->ready()) continue;
        ++ready;
        EXPECT_TRUE(d.result(row)->fileName.endsWith(QStringLiteral("_blank.nc"))) << row; // the LAST setting
    }
    EXPECT_GT(ready, 0);
    // A refused tool table keeps the demo tools and says why.
    QStringList texts;
    const auto timer = answerBoxes(texts);
    EXPECT_FALSE(d.useToolTable(QStringLiteral("/no/such.fostools")));
    EXPECT_EQ(texts.size(), 1);
}

TEST(CncGui, RemembersTheToolTable) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("workshop.fostools"));
    ASSERT_TRUE(formats::saveToolTable(std::filesystem::path(file.toStdU16String()),
                                       formats::toolTableFromLibrary(cncDemoTools()), {"test", "1"}).ok());
    {
        CncDialog d(cncJobs(s));
        EXPECT_TRUE(d.useToolTable(file));
    }
    {
        CncDialog d(cncJobs(s));
        EXPECT_EQ(d.findChild<QComboBox*>(QStringLiteral("cncTools"))->currentText(), QStringLiteral("workshop.fostools"));
        ASSERT_TRUE(wait(d));
    }
    // The file is gone: said once, then the demo tools without a question.
    ASSERT_TRUE(QFile::remove(file));
    QStringList texts;
    const auto timer = answerBoxes(texts);
    for (int i = 0; i < 2; ++i) {
        CncDialog d(cncJobs(s));
        EXPECT_TRUE(d.findChild<QComboBox*>(QStringLiteral("cncTools"))->currentText().contains(QStringLiteral("fictional")));
    }
    EXPECT_EQ(texts.size(), 1);
}

TEST(CncGui, ActionInFileMenuAndProductionToolbarFits1366) {
    for (const bool uk : {false, true}) {
        QTranslator translator;
        if (uk) {
            ASSERT_TRUE(translator.load(QStringLiteral(FOS_APP_QM_DIR "/furnitureos_uk.qm")));
            QApplication::installTranslator(&translator);
        }
        {
            MainWindow w;
            w.resize(1366, 768);
            w.show();
            auto* action = w.findChild<QAction*>(QStringLiteral("actionExportCnc"));
            ASSERT_NE(action, nullptr);
            EXPECT_FALSE(action->icon().isNull());
            auto* bar = w.findChild<QToolBar*>(QStringLiteral("productionToolbar"));
            ASSERT_NE(bar, nullptr);
            EXPECT_TRUE(bar->actions().contains(action));
            bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon); // the wide form
            QTest::qWait(50);
            EXPECT_LE(bar->sizeHint().width() + w.findChild<QToolBar*>(QStringLiteral("mainToolbar"))->sizeHint().width(),
                      1366 - 16);
        }
        if (uk) QApplication::removeTranslator(&translator);
    }
}

/// FOS_APP_SHOT_DIR=<dir>: writes cnc-<language>.png.
TEST(CncGui, FitsAndScreenshot) {
    for (const bool uk : {false, true}) {
        QTranslator translator;
        if (uk) {
            ASSERT_TRUE(translator.load(QStringLiteral(FOS_APP_QM_DIR "/furnitureos_uk.qm")));
            QApplication::installTranslator(&translator);
        }
        Session s;
        ASSERT_TRUE(s.newFromTemplate(TemplateKind::LCornerCabinet).ok());
        {
            CncDialog d(cncJobs(s));
            d.show();
            d.findChild<QComboBox*>(QStringLiteral("cncStock"))->setCurrentIndex(1);
            auto* table = d.findChild<QTableWidget*>(QStringLiteral("cncTable"));
            for (int row = 0; row < table->rowCount(); ++row)
                if (table->item(row, 0)->text() == QStringLiteral("Bottom")) table->selectRow(row);
            ASSERT_TRUE(wait(d));
            EXPECT_LE(d.minimumSizeHint().width(), 1366 - 16) << (uk ? "uk" : "en");
            EXPECT_LE(d.height(), 768);
            QTest::qWait(50);
            const QString out = qEnvironmentVariable("FOS_APP_SHOT_DIR");
            const QString file = out + (uk ? QStringLiteral("/cnc-uk.png") : QStringLiteral("/cnc-en.png"));
            const bool saved = out.isEmpty() || d.grab().save(file);
            EXPECT_TRUE(saved);
        }
        if (uk) QApplication::removeTranslator(&translator);
    }
}

} // namespace
} // namespace fos::app::gui
