// SPDX-License-Identifier: AGPL-3.0-only
// Project names of new projects / tabs (project_name.hpp), the command search of the header
// (command_search.hpp) and the multi-document command line of the project tabs (relaunch.hpp).
#include "fos/app/command_search.hpp"
#include "fos/app/project_name.hpp"
#include "fos/app/relaunch.hpp"
#include "test_support.hpp"

#include <QDir>
#include <QTemporaryDir>

namespace fos::app::test {
namespace {

QStringList L(std::initializer_list<const char*> items) {
    QStringList out;
    for (const char* s : items) out << QString::fromUtf8(s);
    return out;
}

TEST(ProjectName, NumberedNamesAreConsecutive) {
    EXPECT_EQ(numberedProjectName(1), QStringLiteral("Project 1"));
    EXPECT_EQ(numberedProjectName(12), QStringLiteral("Project 12"));
    const int a = nextProjectNumber();
    const int b = nextProjectNumber();
    EXPECT_GE(a, 1);
    EXPECT_EQ(b, a + 1); // never reused within the process
}

TEST(ProjectName, NewSessionsGetTheNextNumberedName) {
    Session first;
    Session second;
    const QString n1 = QString::fromStdString(first.project().metadata.name);
    const QString n2 = QString::fromStdString(second.project().metadata.name);
    ASSERT_TRUE(n1.startsWith(QStringLiteral("Project ")));
    // Constructed one after the other: the second one's number is the first one's + 1.
    EXPECT_EQ(n2, numberedProjectName(n1.mid(8).toInt() + 1));
    // The untouched first project keeps its name when replaced by a new one or a template.
    first.newProject();
    EXPECT_EQ(QString::fromStdString(first.project().metadata.name), n1);
    ASSERT_TRUE(first.newFromTemplate(TemplateKind::BaseCabinet));
    EXPECT_EQ(QString::fromStdString(first.project().metadata.name), n1);
    // Now it has an item: the next new project gets the next number (n1 + 2, after `second`).
    first.newProject();
    EXPECT_EQ(QString::fromStdString(first.project().metadata.name), numberedProjectName(n1.mid(8).toInt() + 2));
}

TEST(ProjectName, AutomaticNamesAreRecognised) {
    EXPECT_TRUE(isAutomaticProjectName(QStringLiteral("Project 1")));
    EXPECT_TRUE(isAutomaticProjectName(QStringLiteral(" Project 205 ")));
    EXPECT_TRUE(isAutomaticProjectName(QString::fromUtf8("Проєкт 3")));
    EXPECT_TRUE(isAutomaticProjectName(QStringLiteral("Untitled project"))); // older versions
    EXPECT_TRUE(isAutomaticProjectName(QString::fromUtf8("Новий проєкт")));
    EXPECT_FALSE(isAutomaticProjectName(QStringLiteral("Project")));
    EXPECT_FALSE(isAutomaticProjectName(QStringLiteral("Project 0")));     // numbers start at 1
    EXPECT_FALSE(isAutomaticProjectName(QStringLiteral("Project 1 kitchen")));
    EXPECT_FALSE(isAutomaticProjectName(QStringLiteral("My Project 1")));
    EXPECT_FALSE(isAutomaticProjectName(QStringLiteral("Kitchen run")));
    EXPECT_FALSE(isAutomaticProjectName(QString()));
}

TEST(ProjectName, DisplayNameBeforeAndAfterSaving) {
    // Not saved: the project's own name (automatic or a sample's).
    EXPECT_EQ(projectDisplayName({}, QStringLiteral("Project 3")), QStringLiteral("Project 3"));
    EXPECT_EQ(projectDisplayName({}, QStringLiteral("Kitchen run")), QStringLiteral("Kitchen run"));
    EXPECT_EQ(projectDisplayName({}, QStringLiteral("  ")), QStringLiteral("Project 1"));
    // Saved with an automatic name: the file's base name (only the last extension dropped).
    EXPECT_EQ(projectDisplayName(QStringLiteral("/home/a/kitchen.fosp"), QStringLiteral("Project 3")),
              QStringLiteral("kitchen"));
    EXPECT_EQ(projectDisplayName(QStringLiteral("/home/a/kitchen.v2.fosp"), QStringLiteral("Untitled project")),
              QStringLiteral("kitchen.v2"));
    EXPECT_EQ(projectDisplayName(QStringLiteral("C:/p/k.fosp"), QString()), QStringLiteral("k"));
    // Saved with a name the user gave: that name.
    EXPECT_EQ(projectDisplayName(QStringLiteral("/home/a/k.fosp"), QStringLiteral("Kitchen for Ivan")),
              QStringLiteral("Kitchen for Ivan"));
}

TEST(ProjectName, SuggestedFileNameAndMarker) {
    EXPECT_EQ(suggestedFileName(QStringLiteral("Project 2")), QStringLiteral("Project 2.fosp"));
    EXPECT_EQ(suggestedFileName(QStringLiteral("Kitchen 2/3: \"A\"")), QStringLiteral("Kitchen 2_3_ _A_.fosp"));
    EXPECT_EQ(suggestedFileName(QStringLiteral("  ")), QStringLiteral("Project.fosp"));
    EXPECT_EQ(modifiedMarker(true), QString::fromUtf8(" •"));
    EXPECT_EQ(modifiedMarker(false), QString());
}

TEST(ProjectName, ExportsStartNextToTheProjectFile) {
    const QTemporaryDir dir;
    const QString file = dir.filePath(QString::fromUtf8("Кухня.v2.fosp"));
    EXPECT_EQ(exportFolder(file), dir.path());
    EXPECT_EQ(exportBasePath(file, QStringLiteral("Other")), dir.filePath(QString::fromUtf8("Кухня.v2")));
    EXPECT_EQ(exportPath(file, QStringLiteral("Base 1/2.pdf")), dir.filePath(QStringLiteral("Base 1_2.pdf")));
    // Never saved, or the folder is gone: the home folder.
    EXPECT_EQ(exportBasePath({}, QStringLiteral("Kitchen 2/3")), QDir::home().filePath(QStringLiteral("Kitchen 2_3")));
    EXPECT_EQ(exportFolder(dir.filePath(QStringLiteral("gone/k.fosp"))), QDir::homePath());
}

TEST(CommandSearch, DisplayText) {
    EXPECT_EQ(commandDisplayText(QString::fromUtf8("Save &As…")), QStringLiteral("Save As"));
    EXPECT_EQ(commandDisplayText(QStringLiteral("Cut && paste...")), QStringLiteral("Cut & paste"));
    EXPECT_EQ(commandDisplayText(QStringLiteral("&Open\tCtrl+O")), QStringLiteral("Open"));
    EXPECT_EQ(commandDisplayText(QStringLiteral("&")), QString());
}

std::vector<CommandCandidate> sampleCommands() {
    return {
        {QStringLiteral("&Save"), QStringLiteral("File"), QStringLiteral("Ctrl+S"), true},          // 0
        {QString::fromUtf8("Save &As…"), QStringLiteral("File"), QString(), true},                  // 1
        {QString::fromUtf8("Save as &component…"), QStringLiteral("Edit"), QString(), false},      // 2
        {QString::fromUtf8("Drawing (PDF)…"), QString::fromUtf8("File ▸ Export"), QString(), true}, // 3
        {QStringLiteral("Zoom &extents"), QStringLiteral("View"), QStringLiteral("Home"), true},    // 4
        {QString(), QStringLiteral("File"), QString(), true},                                       // 5 (separator-like)
        {QStringLiteral("Unsave"), QString(), QString(), true},                                     // 6
    };
}

TEST(CommandSearch, RanksExactThenPrefixThenWordThenSubstring) {
    const auto c = sampleCommands();
    // "save": Save = 30 + 100 (exact); Save As = 30; Save as component = 30 but disabled; Unsave = 10.
    EXPECT_EQ(searchCommands(c, QStringLiteral("save")), (std::vector<int>{0, 1, 2, 6}));
    // Case-insensitive, all words required: "AS save" -> Save As (20 + 30) and Save as component
    // (20 + 30, disabled); not Save ("as" missing) nor Unsave ("unsave" has "sa", not "as").
    EXPECT_EQ(searchCommands(c, QStringLiteral("AS save")), (std::vector<int>{1, 2}));
    // A word only in the menu path still matches (2 points): "export pdf" -> Drawing (PDF) via "File ▸ Export".
    EXPECT_EQ(searchCommands(c, QStringLiteral("export pdf")), (std::vector<int>{3}));
    // Word start beats the middle of a word: "ext" -> Zoom extents (20).
    EXPECT_EQ(searchCommands(c, QStringLiteral("ext")), (std::vector<int>{4}));
    EXPECT_TRUE(searchCommands(c, QStringLiteral("nothing like this")).empty());
}

TEST(CommandSearch, BlankQueryListsEverythingAndLimitApplies) {
    const auto c = sampleCommands();
    // Blank: every candidate with a text, enabled first (index 2 is disabled), 5 has no text.
    EXPECT_EQ(searchCommands(c, QStringLiteral("  ")), (std::vector<int>{0, 1, 3, 4, 6, 2}));
    EXPECT_EQ(searchCommands(c, QString(), 2), (std::vector<int>{0, 1}));
    EXPECT_EQ(searchCommands(c, QStringLiteral("save"), 1), (std::vector<int>{0}));
    EXPECT_TRUE(searchCommands({}, QStringLiteral("save")).empty());
}

TEST(ProjectTabsCommandLine, EveryFileArgumentOpensAsATab) {
    EXPECT_EQ(projectFileArguments(L({"furnitureos"})), QStringList());
    EXPECT_EQ(projectFileArguments(L({"furnitureos", "-platform", "xcb", "a.fosp", "-reverse", "b.fosp"})),
              L({"a.fosp", "b.fosp"}));
    EXPECT_EQ(projectFileArguments(L({"furnitureos", "a.fosp", "--", "-b.fosp"})), L({"a.fosp", "-b.fosp"}));
}

TEST(ProjectTabsCommandLine, RelaunchReopensEverySavedTab) {
    EXPECT_EQ(relaunchArguments(L({"/opt/furnitureos", "-style", "fusion", "old.fosp"}),
                                L({"/p/a.fosp", "", "/p/b.fosp"})),
              L({"-style", "fusion", "/p/a.fosp", "/p/b.fosp"})); // the untitled tab ("") has no file
    EXPECT_EQ(relaunchArguments(L({"furnitureos"}), QStringList()), QStringList());
    EXPECT_EQ(relaunchArguments(L({"furnitureos"}), L({"/p/a.fosp", "-b.fosp"})), L({"--", "/p/a.fosp", "-b.fosp"}));
}

} // namespace
} // namespace fos::app::test
