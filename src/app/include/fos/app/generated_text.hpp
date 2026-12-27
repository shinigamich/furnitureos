// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Names the program itself gives: generated parts ("Left side", "Drawer front 2") and the generic
/// library entries ("Particleboard 18 mm (generic)"). They are stored in English; the app shows
/// them in its language (context "fos::app::GeneratedText"). Names typed by the user stay as typed.
#include <QString>
#include <QStringList>

#include <string>

namespace fos::project {
struct Resolved;
struct Project;
} // namespace fos::project

namespace fos::app {

/// `name` in the language of the application; unchanged when the program did not make it.
QString generatedText(const std::string& name);

/// The name to store for a text field that was filled with generatedText(original): `original`
/// when the text was not edited.
std::string storedName(const std::string& edited, const std::string& original);

/// Translates the part names of the cabinets and the library names of a resolved project, so that
/// cut lists, labels, drawings and quotes show them. The project itself is not changed.
void localizeNames(project::Resolved& resolved);

/// After a cabinet was converted to panels: gives the new panels (items that `before` did not
/// have) their translated names. Does nothing when no cabinet disappeared.
void localizeNewPanels(const project::Project& before, project::Project& after);

/// All names of the catalogue (English), for tests.
QStringList generatedNames();

} // namespace fos::app
