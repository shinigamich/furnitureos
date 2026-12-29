// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Names of projects as the user sees them: the automatic names of new projects ("Project 1",
/// "Project 2", … translated: "Проєкт 1"), the name shown in window titles and project tabs,
/// and the window title itself. Widget-free and testable.
#include <QString>

namespace fos::app {

/// The automatic name of the `number`-th new project: the translation of "Project %1"
/// (context "fos::app::ProjectName"). Example (English): numberedProjectName(2) == "Project 2".
QString numberedProjectName(int number);

/// The number for the next new project of this process: 1, 2, 3, … (never reused, also not
/// after a project was closed; thread-safe). Used by Session for new projects.
int nextProjectNumber();

/// True for names this application generates when the user has not named a project: the
/// numbered names in English ("Project 7") and Ukrainian ("Проєкт 7") and in the current
/// translation, and the name of older versions ("Untitled project", "Новий проєкт" and the
/// current translation of "Untitled project"). Surrounding blanks are ignored.
bool isAutomaticProjectName(const QString& name);

/// The project name shown in the window title, the header and the project tab:
///  - not saved yet (`filePath` empty): `metadataName` (the automatic "Project N" of a new
///    project, the sample's name of an opened sample); if that is blank, numberedProjectName(1);
///  - saved: `metadataName` when the user gave the project a name (non-blank and not
///    isAutomaticProjectName), otherwise the file's base name without the extension.
/// Examples: ("", "Project 3") -> "Project 3"; ("/a/kitchen.fosp", "Project 3") -> "kitchen";
///           ("/a/k.fosp", "Kitchen for Ivan") -> "Kitchen for Ivan".
QString projectDisplayName(const QString& filePath, const QString& metadataName);

/// File name proposed by Save As for a project not saved yet: `displayName` + ".fosp", with
/// the characters that are not allowed in file names on Windows, macOS or Linux
/// (<>:"/\|?* and control characters) replaced by '_'; blank names give "Project.fosp".
/// Example: suggestedFileName("Kitchen 2/3") == "Kitchen 2_3.fosp".
QString suggestedFileName(const QString& displayName);

/// The folder in which export dialogs start: the folder of the project file, or the home folder
/// when the project was never saved (`filePath` empty) or its folder is gone (a removed drive).
QString exportFolder(const QString& filePath);

/// `fileName` in exportFolder(), without the characters that file names must not contain.
/// Example: ("/a/kitchen.fosp", "Base cabinet.pdf") -> "/a/Base cabinet.pdf".
QString exportPath(const QString& filePath, const QString& fileName);

/// The start of the names of exported files: exportFolder() + the base name of the project file,
/// or `metadataName` for a project not saved yet. The caller appends "-labels.svg" and the like.
/// Examples: ("/a/kitchen.fosp", …) -> "/a/kitchen"; ("", "Kitchen 2/3") -> "<home>/Kitchen 2_3".
QString exportBasePath(const QString& filePath, const QString& metadataName);

/// Marker of unsaved changes in project tabs and the header: " •" when `dirty`, else "".
QString modifiedMarker(bool dirty);

} // namespace fos::app
