// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/command_text.hpp"

#include "fos/app/parameter_rows.hpp"

#include <QCoreApplication>

namespace fos::app {
namespace {

// Every label key of project/src/commands.cpp, listed so that lupdate extracts them for
// translation (context "fos::app::CommandText"). Keys not listed stay English.
[[maybe_unused]] const char* const kKnownKeys[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set {1} of {0} to {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Reset {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change construction of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change materials of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change hardware of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change part {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change interior of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change section {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set shelf count of section {1} of {0} to {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set front of section {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove front of section {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Split section {1} of {0} into {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Place shelves of section {1} of {0} by rule"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove shelves of section {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Place dividers of section {1} of {0} by rule"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove dividers of section {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Resize section {1} of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change panel {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Duplicate {0} as {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Move {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Rename {0} to {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit drawing {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Reset drawing {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit {1} in drawing {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Reset {1} in drawing {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change cutting settings of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change default cutting settings"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit project properties"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change project settings"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit custom project data"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Insert component {0} as {1}"),
    // Section commands on the root section (empty path {1}), see commandText().
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change the whole interior of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set shelf count of the whole interior of {0} to {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set front of the whole interior of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove front of the whole interior of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Split the whole interior of {0} into {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Place shelves of the whole interior of {0} by rule"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove shelves of the whole interior of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Place dividers of the whole interior of {0} by rule"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove dividers of the whole interior of {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit material {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit edge band {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit hardware definition {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove material {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove edge band {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove hardware definition {0}"),
    // Commands built by the application itself (session.cpp).
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Recover {0} from autosave or backup"),
    // corner_rows.cpp
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set blind side of {0} to {1}"),
    // library_editor.cpp
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Import library {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add profile {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit profile {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit profile section {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove profile section {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change profile cutting settings"),
    // quote_rows.cpp
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change pricing settings"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Reset pricing settings"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add quote line"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change quote line"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Delete quote line"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Move quote line"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change quote customer"),
    // project/worktop.hpp (Edit > Add worktop…)
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add worktop {0} over {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Update worktops and plinths"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit worktop {0}"),
    // project/panel_ops.hpp (panel properties and machining)
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change properties of panel {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit machining of panel {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Copy machining of panel {0} to {1} panels"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Mirror machining of panel {0} end to end"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Mirror machining of panel {0} side to side"),
    // project/joint_commands.hpp (Connect panels)
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Connect panels ({0} joints)"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Connect panels with {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Connect {0} and {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove joint {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Copy joint {0} to the opposite end"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Mirror joint {0} to the symmetric panel"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Replace {0} with {1}"),
    // project/edge_banding.hpp (Close with edge band)
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edge band {0} on open edges"),
    // project/group_commands.hpp (groups and group parameters)
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Ungroup {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Delete group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Rename group {0} to {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Group copies"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Apply parameters of group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set {1} of group {0} to {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove parameter {1} of group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Bind {2} of {1} in group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Unbind {2} of {1} in group {0}"),
};

} // namespace

QString commandText(const project::CommandLabel& label, const project::Project& project) {
    // The root section has the empty path: "section {1}" becomes "the whole interior".
    std::string key = label.key;
    if (const auto at = key.find("section {1}"); at != std::string::npos && label.args.size() > 1 && label.args[1].empty())
        key.replace(at, std::string("section {1}").size(), "the whole interior");
    QString text = QCoreApplication::translate("fos::app::CommandText", key.c_str());
    for (std::size_t i = 0; i < label.args.size(); ++i) {
        const std::string& arg = label.args[i];
        const project::Item* item = project.findItem(arg);
        QString value = QString::fromStdString(item ? item->name() : arg);
        if (i == 1 && (label.key == "Set {1} of {0} to {2}" || label.key == "Reset {1} of {0}")) {
            value = parameterTitle(arg); // "plinth setback" instead of plinth_setback
            if (!value.isEmpty()) value[0] = value[0].toLower();
        }
        text.replace(QStringLiteral("{%1}").arg(i), value);
    }
    return text;
}

} // namespace fos::app
