// SPDX-License-Identifier: AGPL-3.0-only
// Quote tab (label `gui`): own lines, customer fields, pricing dialog and the printed documents.
// Optional: FOS_APP_SHOT_DIR=<dir> writes screenshots of the tab and of the customer quote.
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "main_window.hpp"
#include "quote_workspace.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QTimer>

#include <gtest/gtest.h>

#include <functional>

namespace fos::app::gui {
namespace {

void settle(int ms = 150) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

/// Runs `fill` on the modal dialog of type T that opens while `action` runs.
template <class T> void onDialog(const std::function<void(T*)>& fill, const std::function<void()>& action) {
    bool seen = false;
    QTimer::singleShot(200, [&] {
        for (QWidget* w : QApplication::topLevelWidgets())
            if (auto* d = qobject_cast<T*>(w); d && d->isVisible()) {
                seen = true;
                fill(d);
                return;
            }
    });
    action();
    EXPECT_TRUE(seen);
}

QString shotDir() {
    const QString dir = qEnvironmentVariable("FOS_APP_SHOT_DIR");
    if (!dir.isEmpty()) QDir().mkpath(dir);
    return dir;
}

TEST(QuoteGui, OwnLinesCustomerDiscountAndDocuments) {
    MainWindow w;
    w.resize(1366, 850);
    w.show();
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    Session& s = w.session();
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const furniture::Libraries libraries = s.project().libraries;
    for (auto m : libraries.materials) {
        m.costPerSheet = 60;
        ASSERT_TRUE(s.execute(project::commands::upsertMaterial(m)).ok());
    }
    for (auto e : libraries.edgeBands) {
        e.costPerMeter = 0.8;
        ASSERT_TRUE(s.execute(project::commands::upsertEdgeBand(e)).ok());
    }
    for (auto h : libraries.hardware) {
        h.unitCost = 1.5;
        ASSERT_TRUE(s.execute(project::commands::upsertHardware(h)).ok());
    }
    QuoteWorkspace* quote = w.quoteWorkspace();
    w.workspaces()->setCurrentWidget(quote);
    settle(300);
    ASSERT_GT(quote->lineRows(), 0);
    const int materialLines = quote->lineRows();

    // Pricing dialog: markup, discount, rounding and whole sheets in one undo step.
    onDialog<PricingSettingsDialog>(
        [](PricingSettingsDialog* d) {
            d->findChild<QComboBox*>(QStringLiteral("quoteDiscountKind"))->setCurrentIndex(1);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("quoteDiscount"))->setValue(5);
            d->findChild<QComboBox*>(QStringLiteral("quoteRounding"))->setCurrentIndex(2);
            d->findChild<QCheckBox*>(QStringLiteral("quoteWholeSheets"))->setChecked(true);
            if (const QString shots = shotDir(); !shots.isEmpty()) {
                settle();
                d->grab().save(QDir(shots).filePath(QStringLiteral("w3-quote-settings.png")));
                d->findChild<QTabWidget*>()->setCurrentIndex(1);
                settle();
                d->grab().save(QDir(shots).filePath(QStringLiteral("w3-quote-settings2.png")));
            }
            d->accept();
        },
        [&] { quote->editPricingSettings(); });
    EXPECT_EQ(s.project().settings.quote.discountKind, production::DiscountKind::Percent);
    EXPECT_EQ(s.project().settings.quote.rounding, 10.0);
    EXPECT_TRUE(s.project().settings.quote.wholeSheets);
    EXPECT_FALSE(s.project().settings.pricing.has_value());

    auto* lower = quote->findChild<QTabWidget*>(QStringLiteral("quoteTabs"));
    // Own lines: add through the dialog, reorder, delete.
    auto add = [&](const QString& name, double price) {
        onDialog<OwnLineDialog>(
            [&](OwnLineDialog* d) {
                d->findChild<QLineEdit*>(QStringLiteral("ownLineName"))->setText(name);
                for (auto* box : d->findChildren<QCheckBox*>())
                    if (box->objectName().isEmpty()) box->setChecked(true); // "Price per unit"
                d->findChild<QDoubleSpinBox*>(QStringLiteral("ownLinePrice"))->setValue(price);
                d->accept();
            },
            [&] { QTest::mouseClick(quote->findChild<QPushButton*>(QStringLiteral("quoteOwnAdd")), Qt::LeftButton); });
    };
    add(QStringLiteral("Delivery"), 30);
    add(QStringLiteral("Installation"), 80);
    ASSERT_EQ(s.project().settings.quote.ownLines.size(), 2u);
    EXPECT_EQ(quote->lineRows(), materialLines + 2);
    QTest::mouseClick(quote->findChild<QPushButton*>(QStringLiteral("quoteOwnUp")), Qt::LeftButton);
    EXPECT_EQ(s.project().settings.quote.ownLines.front().name, "Installation");
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().settings.quote.ownLines.front().name, "Delivery");

    // Customer fields are saved when the field is left.
    lower->setCurrentIndex(1);
    settle();
    auto type = [&](const char* field, const QString& text) {
        auto* edit = quote->findChild<QLineEdit*>(QString::fromLatin1(field));
        ASSERT_NE(edit, nullptr) << field;
        edit->setFocus();
        edit->setText(text);
        QTest::keyClick(edit, Qt::Key_Return);
    };
    type("quoteCustomerName", QStringLiteral("Olena Kovalenko"));
    type("quoteCustomerPhone", QStringLiteral("+380 50 000 00 00"));
    type("quoteCustomerAddress", QStringLiteral("Kyiv, Lisova 1"));
    type("quoteNumber", QStringLiteral("2027-014"));
    type("quoteDate", QStringLiteral("23.12.2026"));
    type("quoteValidUntil", QStringLiteral("15.01.2027"));
    EXPECT_EQ(s.project().settings.quote.customer.name, "Olena Kovalenko");
    EXPECT_EQ(s.project().settings.quote.customer.validUntil, "15.01.2027");
    settle();

    EXPECT_EQ(quote->suggestedName(true), QStringLiteral("customer-quote 2027-014 Olena Kovalenko"));
    type("quoteNumber", QStringLiteral("14/2027"));
    EXPECT_EQ(quote->suggestedName(false), QStringLiteral("quote 14_2027 Olena Kovalenko"));
    type("quoteNumber", QStringLiteral("2027-014"));

    const QString customer = quote->documentHtml(true);
    EXPECT_TRUE(customer.contains(QStringLiteral("Olena Kovalenko")));
    EXPECT_TRUE(customer.contains(QStringLiteral("Installation")));
    QTemporaryDir dir;
    for (const bool forCustomer : {true, false}) {
        const QString file = dir.filePath(forCustomer ? QStringLiteral("c.pdf") : QStringLiteral("d.pdf"));
        EXPECT_TRUE(QuoteWorkspace::writePdf(quote->documentHtml(forCustomer), file, !forCustomer));
        EXPECT_GT(QFileInfo(file).size(), 1000);
    }

    // Everything on the tab is inside the window, and the amounts are visible without scrolling.
    const std::pair<int, std::vector<const char*>> shown[] = {
        {0, {"quoteOwnAdd", "quoteOwnDown", "quoteDetailed", "quoteSettings", "quoteTotal"}},
        {1, {"quoteValidUntil", "quoteCustomerPrint", "quoteCustomerHtml"}}};
    for (const auto& [tab, names] : shown) {
        lower->setCurrentIndex(tab);
        settle();
        for (const char* name : names) {
            auto* widget = quote->findChild<QWidget*>(QString::fromLatin1(name));
            ASSERT_NE(widget, nullptr) << name;
            EXPECT_TRUE(widget->isVisible()) << name;
            EXPECT_TRUE(quote->rect().contains(widget->mapTo(quote, widget->rect().bottomRight()))) << name;
        }
    }
    const QTableWidget* table = quote->table();
    EXPECT_LE(table->columnViewportPosition(5) + table->columnWidth(5), table->viewport()->width());
    EXPECT_LE(w.width(), 1366);

    if (const QString shots = shotDir(); !shots.isEmpty()) {
        lower->setCurrentIndex(0);
        quote->findChild<QTableWidget*>(QStringLiteral("quoteOwnLines"))->selectRow(1);
        settle(300);
        w.grab().save(QDir(shots).filePath(QStringLiteral("w3-quote.png")));
        lower->setCurrentIndex(1);
        settle(300);
        w.grab().save(QDir(shots).filePath(QStringLiteral("w3-quote-tab2.png")));
        QTextDocument document;
        document.setHtml(customer);
        document.setTextWidth(700);
        QImage image(1480, static_cast<int>(document.size().height() * 2) + 80, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.translate(40, 40);
        painter.scale(2, 2);
        document.drawContents(&painter);
        painter.end();
        image.save(QDir(shots).filePath(QStringLiteral("w3-quote-customer.png")));
    }

    // An unpriced line is confirmed before a customer version is made: answering No makes nothing.
    ASSERT_TRUE(s.execute(addOwnLineCommand({"Sink", 1, "pc", std::nullopt, true})).ok());
    settle();
    onDialog<QMessageBox>(
        [](QMessageBox* box) {
            EXPECT_TRUE(box->text().contains(QStringLiteral("Sink")));
            box->button(QMessageBox::No)->click();
        },
        [&] { quote->output(true, QuoteWorkspace::Output::Pdf); });
}

TEST(QuoteGui, KeysOfTheOwnLinesTableLeaveTheCabinetAlone) {
    MainWindow w;
    w.show();
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    Session& s = w.session();
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    s.selectItem(s.project().items.front().id());
    ASSERT_TRUE(s.execute(addOwnLineCommand({"Delivery", 1, "", 30.0, false})).ok());
    ASSERT_TRUE(s.execute(addOwnLineCommand({"Lighting", 2, "pc", 12.5, true})).ok());
    QuoteWorkspace* quote = w.quoteWorkspace();
    w.workspaces()->setCurrentWidget(quote);
    settle();
    auto* table = quote->findChild<QTableWidget*>(QStringLiteral("quoteOwnLines"));
    table->setFocus();
    table->selectRow(0);
    // Ctrl+D copies the line below itself, in one undo step.
    QTest::keyClick(table, Qt::Key_D, Qt::ControlModifier);
    ASSERT_EQ(s.project().settings.quote.ownLines.size(), 3u);
    EXPECT_EQ(s.project().settings.quote.ownLines[1].name, "Delivery");
    EXPECT_EQ(s.project().settings.quote.ownLines[2].name, "Lighting");
    EXPECT_EQ(s.project().items.size(), 1u);
    ASSERT_TRUE(s.undo().ok());
    ASSERT_EQ(s.project().settings.quote.ownLines.size(), 2u);
    table->selectRow(0);
    QTest::keyClick(table, Qt::Key_Delete);
    ASSERT_EQ(s.project().settings.quote.ownLines.size(), 1u);
    EXPECT_EQ(s.project().settings.quote.ownLines[0].name, "Lighting");
    EXPECT_EQ(s.project().items.size(), 1u);
}

} // namespace
} // namespace fos::app::gui
