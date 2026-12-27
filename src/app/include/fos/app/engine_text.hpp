// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// User-interface text of messages made by the engine (core::Error, core::Diagnostic). The engine
/// writes finished English sentences; the app recognises them by a catalogue of patterns and puts
/// the names and numbers into the translated sentence (context "fos::app::EngineText").
#include <QString>
#include <QStringList>

#include <string>

namespace fos::app {

/// `message` in the language of the application. Returned unchanged when no pattern fits, when the
/// pattern has no translation, or when the text is already translated.
///
/// Names and numbers are never altered. Inserted texts that are engine sentences themselves
/// ("... cannot be generated: <reason>") are translated too. A translation may leave out an insert,
/// repeat it, or choose a word by its value: "{2|left=...|right=...}".
QString engineText(const std::string& message);
QString engineText(const QString& message);

/// The catalogue (English patterns with {0}, {1}, ...), for tests.
QStringList engineTextPatterns();

} // namespace fos::app
