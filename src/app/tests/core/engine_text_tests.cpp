// SPDX-License-Identifier: AGPL-3.0-only
// Translated engine messages (engine_text.hpp): matching, inserts, and that the catalogue still
// quotes the engine word for word.
#include "fos/app/engine_text.hpp"

#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTranslator>

#include <gtest/gtest.h>

namespace fos::app::test {
namespace {

/// Translates the given patterns only.
class FakeTranslator : public QTranslator {
public:
    explicit FakeTranslator(QHash<QString, QString> texts) : texts_(std::move(texts)) {
        QCoreApplication::installTranslator(this);
    }
    ~FakeTranslator() override { QCoreApplication::removeTranslator(this); }
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source, const char*, int) const override {
        return qstrcmp(context, "fos::app::EngineText") == 0 ? texts_.value(QString::fromUtf8(source)) : QString();
    }

private:
    QHash<QString, QString> texts_;
};

TEST(EngineText, EnglishStaysAsTheEngineWroteIt) {
    for (const char* text : {"There is nothing to undo.", "The project has no furniture item \"cab1\".",
                             "Item \"a\" is a cabinet, not a panel.", "Something the catalogue does not know: 5 mm.", ""})
        EXPECT_EQ(engineText(std::string(text)), QString::fromUtf8(text));
}

TEST(EngineText, InsertsNestedSentencesAndWordChoices) {
    const FakeTranslator fake({
        {"Cabinet \"{0}\" cannot be generated: {1}", "[{0}] nicht: {1}"},
        {"{0} is {1} mm high; {2} shelves of {3} mm need more than {4} mm. Reduce the shelf count.", "{0}: {4} > {1} ({2} x {3})"},
        {"Section '{0}' of cabinet '{1}'", "S {0}/{1}"},
        {"The {0} is {1} mm from the {2} end of the worktop; keep at least {3} mm (rule of thumb).",
         "{0}|{2|left=links|right=rechts}|{1}<{3}"},
        {"{0} has no material assigned.", "{0}: ohne"},
    });
    EXPECT_EQ(engineText(std::string("Cabinet \"b 1\" cannot be generated: Section '2.1' of cabinet 'b 1' is 300 mm high; "
                                     "9 shelves of 18 mm need more than 162 mm. Reduce the shelf count.")),
              QStringLiteral("[b 1] nicht: S 2.1/b 1: 162 > 300 (9 x 18)"));
    EXPECT_EQ(engineText(std::string("The sink is 90 mm from the right end of the worktop; keep at least 100 mm (rule of thumb).")),
              QStringLiteral("sink|rechts|90<100"));
    EXPECT_EQ(engineText(std::string("'Left side' has no material assigned.")), QStringLiteral(u"\u00abLeft side\u00bb: ohne"));
    // A name with an apostrophe is one name.
    EXPECT_EQ(engineText(std::string("'Dad's shelf' has no material assigned.")),
              QStringLiteral(u"\u00abDad's shelf\u00bb: ohne"));
}

TEST(EngineText, ANameDoesNotSwallowTheRestOfAnotherSentence) {
    const FakeTranslator fake({{"The project has no material '{0}'.", "kein {0}"}, {"Item '{0}' does not exist.", "fehlt {0}"}});
    EXPECT_EQ(engineText(std::string("The project has no material 'oak'.")), QStringLiteral("kein oak"));
    const std::string other = "Item 'a' is on 'b' and does not exist.";
    EXPECT_EQ(engineText(other), QString::fromStdString(other));
    const std::string two = "The project has no material 'oak' and no material 'ash'.";
    EXPECT_EQ(engineText(two), QString::fromStdString(two));
}

TEST(EngineText, BracketsInsideAnInsertStayTogether) {
    const FakeTranslator fake({{"Constraint '{0}' violated: {1} ({2} is false; {3}).", "{1}"},
                               {"Feet need a plinth height above 0 (is {0} mm)", "Fuesse > 0, ist {0}"}});
    EXPECT_EQ(engineText(std::string("Constraint 'c' violated: Feet need a plinth height above 0 (is -1 mm) (h > 0 is false; h = -1).")),
              QStringLiteral("Fuesse > 0, ist -1"));
}

TEST(EngineText, ALabelIsNotTheStartOfASentence) {
    const FakeTranslator fake({{"Wall {0}", "Wand {0}"}});
    EXPECT_EQ(engineText(std::string("Wall 3")), QStringLiteral("Wand 3"));
    EXPECT_EQ(engineText(std::string("Wall 3 is unknown to the catalogue.")), QStringLiteral("Wall 3 is unknown to the catalogue."));
}

/// All string literals of the engine and app sources, neighbouring literals joined.
QString sourceTexts() {
    QString all;
    const QRegularExpression joined(QStringLiteral("\"\\s*\\n\\s*\""));
    QDirIterator it(QStringLiteral(FOS_SOURCE_ROOT), {QStringLiteral("*.cpp")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!path.contains(QStringLiteral("/src/")) || path.contains(QStringLiteral("/tests/"))) continue;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        all += QString::fromUtf8(file.readAll()).remove(QLatin1Char('\r')).replace(joined, QString());
    }
    return all.replace(QStringLiteral("\\\""), QStringLiteral("\""));
}

TEST(EngineText, TheCatalogueQuotesTheEngine) {
    const QStringList patterns = engineTextPatterns();
    EXPECT_GT(patterns.size(), 300);
    EXPECT_EQ(QSet<QString>(patterns.begin(), patterns.end()).size(), patterns.size()) << "listed twice";
    const QString source = sourceTexts();
    ASSERT_GT(source.size(), 1000000);
    const QRegularExpression insert(QStringLiteral("\\{\\d+\\}"));
    // A sentence may be put together from pieces, so it is compared clause by clause.
    const QRegularExpression clause(QStringLiteral("[.,;:()\"']"));
    for (const QString& pattern : patterns)
        for (const QString& literal : pattern.split(insert))
            for (const QString& part : literal.split(clause)) {
                const QString text = part.trimmed();
                if (text.size() < 10 || std::any_of(text.begin(), text.end(), [](QChar c) { return c.unicode() > 127; }))
                    continue;
                EXPECT_TRUE(source.contains(text)) << "changed in the engine: \"" << text.toStdString() << "\" of \""
                                                   << pattern.toStdString() << "\"";
            }
}

} // namespace
} // namespace fos::app::test
