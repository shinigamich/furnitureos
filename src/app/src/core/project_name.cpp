// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/project_name.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <atomic>

namespace fos::app {

namespace {

/// "Project %1"-style template -> anchored pattern with the number as \d+.
bool matchesNumbered(const QString& name, const QString& pattern) {
    const qsizetype at = pattern.indexOf(QLatin1String("%1"));
    if (at < 0) return false;
    const QString re = QStringLiteral("^%1[1-9][0-9]*%2$")
                           .arg(QRegularExpression::escape(pattern.left(at)),
                                QRegularExpression::escape(pattern.mid(at + 2)));
    return QRegularExpression(re).match(name).hasMatch();
}

} // namespace

QString numberedProjectName(int number) {
    return QCoreApplication::translate("fos::app::ProjectName", "Project %1").arg(number);
}

int nextProjectNumber() {
    static std::atomic<int> counter{0};
    return ++counter;
}

bool isAutomaticProjectName(const QString& name) {
    const QString n = name.trimmed();
    if (n.isEmpty()) return false;
    const QString numbered[] = {QStringLiteral("Project %1"), QString::fromUtf8("Проєкт %1"),
                                QCoreApplication::translate("fos::app::ProjectName", "Project %1")};
    for (const QString& pattern : numbered)
        if (matchesNumbered(n, pattern)) return true;
    const QString legacy[] = {QStringLiteral("Untitled project"), QString::fromUtf8("Новий проєкт"),
                              QCoreApplication::translate("fos::app::Session", "Untitled project")};
    for (const QString& l : legacy)
        if (n == l) return true;
    return false;
}

QString projectDisplayName(const QString& filePath, const QString& metadataName) {
    const QString name = metadataName.trimmed();
    if (filePath.isEmpty()) return name.isEmpty() ? numberedProjectName(1) : name;
    if (!name.isEmpty() && !isAutomaticProjectName(name)) return name;
    return QFileInfo(filePath).completeBaseName();
}

namespace {
QString safeFileName(const QString& text) {
    QString name = text.trimmed();
    for (QChar& c : name)
        if (c.unicode() < 0x20 || QStringLiteral("<>:\"/\\|?*").contains(c)) c = QLatin1Char('_');
    return name.isEmpty() ? QStringLiteral("Project") : name;
}
} // namespace

QString suggestedFileName(const QString& displayName) { return safeFileName(displayName) + QStringLiteral(".fosp"); }

QString exportFolder(const QString& filePath) {
    const QFileInfo file(filePath);
    return !filePath.isEmpty() && file.absoluteDir().exists() ? file.absolutePath() : QDir::homePath();
}

QString exportPath(const QString& filePath, const QString& fileName) {
    return QDir(exportFolder(filePath)).filePath(safeFileName(fileName));
}

QString exportBasePath(const QString& filePath, const QString& metadataName) {
    return exportPath(filePath, filePath.isEmpty() ? metadataName : QFileInfo(filePath).completeBaseName());
}

QString modifiedMarker(bool dirty) { return dirty ? QString::fromUtf8(" •") : QString(); }

} // namespace fos::app
