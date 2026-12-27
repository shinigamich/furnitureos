// SPDX-License-Identifier: AGPL-3.0-only
// The shipped Ukrainian texts of engine messages and generated names, with messages and parts the
// engine really makes.
#include "diagnostics_panel.hpp"
#include "fos/app/diagnostics_rows.hpp"
#include "fos/app/document_text.hpp"
#include "fos/app/edge_banding_rows.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/generated_text.hpp"
#include "fos/app/interior_rows.hpp"
#include "fos/app/job_pack_export.hpp"
#include "fos/app/packing_rows.hpp"
#include "fos/app/parameter_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/app/worktop_form.hpp"
#include "fos/project/explode.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QPixmap>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTranslator>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

class EngineTextUk : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(translator_.load(QStringLiteral("furnitureos_uk"), QStringLiteral(FOS_APP_QM_DIR)));
        QCoreApplication::installTranslator(&translator_);
    }
    void TearDown() override { QCoreApplication::removeTranslator(&translator_); }

private:
    QTranslator translator_;
};

bool isUkrainian(const QString& text) { return text.contains(QRegularExpression(QStringLiteral("[а-яіїєґА-ЯІЇЄҐ]{3}"))); }

TEST_F(EngineTextUk, EveryPatternIsTranslatedAndKeepsItsInserts) {
    const QRegularExpression insert(QStringLiteral("\\{(\\d+)[|}]"));
    for (const QString& pattern : engineTextPatterns()) {
        const QString uk = QCoreApplication::translate("fos::app::EngineText", pattern.toUtf8().constData());
        EXPECT_TRUE(uk != pattern && isUkrainian(uk)) << pattern.toStdString();
        for (auto it = insert.globalMatch(uk); it.hasNext();)
            EXPECT_TRUE(pattern.contains(QStringLiteral("{%1}").arg(it.next().captured(1)))) << uk.toStdString();
        EXPECT_EQ(uk.count(QLatin1Char('{')), uk.count(QLatin1Char('}'))) << uk.toStdString();
    }
}

/// Ukrainian, with no English sentence left inside (names and parameters may be English).
void expectUkrainian(const std::string& message) {
    static const QRegularExpression english(QStringLiteral("\\b(is|has|the|must|with|cannot|does)\\b"));
    const QString text = engineText(message);
    QString sentence = text;
    sentence.remove(QRegularExpression(QStringLiteral(u"\u00ab[^\u00bb]*\u00bb")));
    EXPECT_TRUE(isUkrainian(text) && !sentence.contains(english)) << message << "\n" << text.toStdString();
}

TEST_F(EngineTextUk, JobPackIsPrintedInUkrainian) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const auto html = jobPackHtml(s, JobPackRequest{});
    ASSERT_TRUE(html.ok()) << html.error().message;
    QString text = QString::fromStdString(html.value());
    if (const QString dir = qEnvironmentVariable("FOS_APP_SHOT_DIR"); !dir.isEmpty()) {
        QFile f(dir + QStringLiteral("/uk-jobpack.html"));
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write(text.toUtf8());
    }
    EXPECT_TRUE(text.contains(QStringLiteral("<html lang=\"uk\">")));
    text.remove(QRegularExpression(QStringLiteral("<style.*</style>"), QRegularExpression::DotMatchesEverythingOption));
    text.replace(QRegularExpression(QStringLiteral("<[^>]*>")), QStringLiteral("\n"));
    // What is left in Latin letters are ids, catalogue codes and units of measure.
    QStringList english;
    for (auto it = QRegularExpression(QStringLiteral("(?<![\\w./:-])[A-Za-z]{4,}(?![\\w./:-])")).globalMatch(text); it.hasNext();)
        english << it.next().captured();
    english.removeDuplicates();
    EXPECT_TRUE(english.isEmpty()) << english.join(QStringLiteral(", ")).toStdString();
}

TEST_F(EngineTextUk, DocumentTextsKeepTheirInserts) {
    const QRegularExpression insert(QStringLiteral("\\{(\\d)\\}"));
    for (const std::string& english : documentTexts()) {
        const QString uk = QString::fromStdString(documentText(english)), en = QString::fromStdString(english);
        EXPECT_NE(uk, en);
        for (auto it = insert.globalMatch(en); it.hasNext();) EXPECT_TRUE(uk.contains(it.next().captured())) << english;
        EXPECT_EQ(uk.count(QLatin1Char('{')), en.count(QLatin1Char('{'))) << english;
    }
}

TEST_F(EngineTextUk, WorkshopSheetsAreInUkrainian) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const domain::Model& model = s.resolved()->model;
    const auto list = production::packingList(model);
    ASSERT_TRUE(list.ok());
    const auto jobs = projectEdgeBandingJobs(s.project(), model);
    QTemporaryDir temp;
    const QString shots = qEnvironmentVariable("FOS_APP_SHOT_DIR");
    const std::filesystem::path dir = (shots.isEmpty() ? temp.path() : shots).toStdString();
    ASSERT_TRUE(exportPackageLabels(list.value(), "", dir / "uk-doc-labels.svg").ok());
    ASSERT_TRUE(exportAssemblySheets(production::assemblySheets(model), "", dir / "uk-doc-assembly.svg").ok());
    const auto bands = exportEdgeBandingSheets(jobs, dir / "uk-doc-bands.svg");
    ASSERT_TRUE(bands.ok());
    std::string all = packingCsv(list.value()) + edgeBandingJobsCsv(jobs);
    std::vector<std::filesystem::path> files = bands.value();
    files.insert(files.end(), {dir / "uk-doc-labels.svg", dir / "uk-doc-assembly.svg"});
    for (const auto& path : files) {
        QFile f(QString::fromStdString(path.string()));
        ASSERT_TRUE(f.open(QIODevice::ReadOnly)) << path;
        QString svg = QString::fromUtf8(f.readAll());
        all += svg.replace(QRegularExpression(QStringLiteral("<[^>]*>")), QStringLiteral("\n")).toStdString();
    }
    QStringList english;
    const QRegularExpression word(QStringLiteral("(?<![\\w./:-])[A-Za-z]{4,}(?![\\w./:-])"));
    for (auto it = word.globalMatch(QString::fromStdString(all)); it.hasNext();) english << it.next().captured();
    english.removeDuplicates();
    EXPECT_TRUE(english.isEmpty()) << english.join(QStringLiteral(", ")).toStdString();
}

TEST_F(EngineTextUk, ParameterTitlesAndDescriptions) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    int rows = 0;
    for (const auto& g : parameterGroups(std::get<furniture::CabinetDefinition>(s.project().items.front().definition)))
        for (const auto& row : g.rows) {
            ++rows;
            EXPECT_TRUE(isUkrainian(parameterTitle(row.name))) << row.name;
            EXPECT_TRUE(row.description.empty() || isUkrainian(descriptionText(row))) << row.description;
        }
    EXPECT_GT(rows, 25);
    EXPECT_EQ(parameterTitle("my_offset"), QStringLiteral("my_offset"));
}

TEST_F(EngineTextUk, DiagnosticsOfTheTemplates) {
    int all = 0;
    for (const TemplateKind kind : allTemplates()) {
        Session s;
        s.setEngineeringChecks(true);
        ASSERT_TRUE(s.newFromTemplate(kind).ok());
        for (const auto& row : diagnosticRows(*s.resolved(), s.validationReport())) {
            ++all;
            expectUkrainian(row.message);
        }
    }
    EXPECT_GT(all, 50);
}

TEST_F(EngineTextUk, RefusedEdits) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const std::string id = s.project().items.front().id();
    const auto refused = [&](const project::Command& command) {
        const auto r = s.execute(command);
        ASSERT_FALSE(r.ok());
        expectUkrainian(r.error().message);
    };
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, double>>{
             {"width", 20}, {"width", -5}, {"height", 100}, {"depth", 15}, {"depth", 120}, {"shelf_setback", 900},
             {"plinth_height", -4}, {"front_gap", 500}, {"nothing", 5}})
        refused(project::commands::setParameter(id, name, value));
    for (const char* expression : {"width +", "width / 0", "foo * 2"})
        refused(project::commands::setParameterExpression(id, "width", expression));
    refused(project::commands::setShelfCount(id, {}, 60));
    refused(splitCommand(id, "", furniture::SplitDirection::Vertical, 60));
    refused(project::commands::removeItem("nowhere"));
    EXPECT_EQ(engineText(s.execute(project::commands::setParameter(id, "width", 20)).error().message),
              QStringLiteral("Недопустимі розміри. Внутрішня ширина має бути більша за 0: ширина 20 мм мінус дві боковини "
                             "по 18 мм дає -16 мм."));
}

TEST_F(EngineTextUk, WorktopRefusalChoosesTheWordForms) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    auto request = defaultWorktopRequest(s.project(), {s.project().items.front().id()});
    request.cutouts.push_back({project::WorktopCutoutKind::Hob, 100, 500, 500, 0, std::nullopt});
    const auto r = applyWorktop(s, request);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(engineText(r.error().message),
              QStringLiteral("Виріз під варильну поверхню № 1 (центр x = 100 мм): до лівого кінця стільниці -150 мм; "
                             "залиште щонайменше 100 мм (практичне правило)."));
}

TEST_F(EngineTextUk, EveryGeneratedNameIsTranslated) {
    for (const QString& name : generatedNames()) {
        const QString uk = QCoreApplication::translate("fos::app::GeneratedText", name.toUtf8().constData());
        EXPECT_NE(uk, name);
        EXPECT_EQ(uk.contains(QLatin1String("{0}")), name.contains(QLatin1String("{0}"))) << name.toStdString();
    }
    EXPECT_EQ(generatedText("Drawer front 2"), QStringLiteral("Фасад шухляди 2"));
    EXPECT_EQ(generatedText("Drawer front 2 left stile"), QStringLiteral("Фасад шухляди 2: ліва стійка рамки"));
    EXPECT_EQ(generatedText("My shelf"), QStringLiteral("My shelf")); // typed by the user
    EXPECT_EQ(generatedText("Shelf left"), QStringLiteral("Shelf left"));
    EXPECT_EQ(storedName("Полиця", "Shelf"), "Shelf"); // field not edited
    EXPECT_EQ(storedName("Полиця 1", "Shelf"), "Полиця 1");
}

TEST_F(EngineTextUk, PartsOfTheTemplatesHaveUkrainianNames) {
    const QRegularExpression english(QStringLiteral("[A-Za-z]{3}"));
    for (const TemplateKind kind : allTemplates()) {
        Session s;
        ASSERT_TRUE(s.newFromTemplate(kind).ok());
        for (const auto& assembly : s.resolved()->model.assemblies)
            for (const auto& part : assembly.parts)
                EXPECT_FALSE(QString::fromStdString(part.name).contains(english)) << part.id.str() << " " << part.name;
        for (const auto& material : s.resolved()->model.materials)
            EXPECT_TRUE(isUkrainian(QString::fromStdString(material.name))) << material.name;
        for (const auto& material : s.project().libraries.materials) // the file keeps its names
            EXPECT_FALSE(isUkrainian(QString::fromStdString(material.name))) << material.name;
    }
}

TEST_F(EngineTextUk, ConvertedPanelsAreNamedInUkrainian) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    ASSERT_TRUE(s.execute(project::commands::explodeToPanels(s.project().items.front().id())).ok());
    ASSERT_GT(s.project().items.size(), 3u);
    for (const auto& item : s.project().items) EXPECT_TRUE(isUkrainian(QString::fromStdString(item.name()))) << item.name();
    // A panel typed in English stays as typed.
    const std::string id = s.project().items.front().id();
    ASSERT_TRUE(s.execute(project::commands::renameItem(id, "Shelf")).ok());
    EXPECT_EQ(s.project().findItem(id)->name(), "Shelf");
    ASSERT_TRUE(s.undo().ok());
    ASSERT_TRUE(s.undo().ok()); // one step for the conversion
    EXPECT_EQ(s.project().items.size(), 1u);
}

TEST_F(EngineTextUk, DiagnosticsPanel) {
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) GTEST_SKIP();
    Session s;
    s.setEngineeringChecks(true);
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::OpenShelving).ok());
    DiagnosticsPanel panel(s);
    panel.resize(1100, 360);
    panel.show();
    QCoreApplication::processEvents();
    if (const QString dir = qEnvironmentVariable("FOS_APP_SHOT_DIR"); !dir.isEmpty()) {
        EXPECT_TRUE(panel.grab().save(dir + QStringLiteral("/diagnostics_uk.png")));
    }
}

} // namespace
} // namespace fos::app::gui
