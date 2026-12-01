// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Typed values of the interactive 3D tools: while dragging, the user types "450" Enter (move
/// distance, push/pull), "600x400" Enter (panel size) or "45" Enter (rotation angle). Widget-free.
///
/// Syntax (whitespace around numbers ignored): a decimal number with '.' or ',' as the decimal
/// separator and an optional leading '-' or '+'; an optional "mm" suffix for lengths and "°" /
/// "deg" for angles. Sizes are two numbers separated by 'x', 'X', '*', ';' or the Cyrillic 'х'.
/// Expressions are NOT evaluated (use the inspector for parametric values).
#include "fos/core/result.hpp"

#include <QString>

#include <utility>

namespace fos::app {

/// A length in mm (may be negative = opposite direction). InvalidArgument with the text quoted
/// when it is not a finite number.
core::Result<double> parseTypedLength(const QString& text);

/// Two positive lengths "a x b" in mm (first = first in-plane axis of the drawing plane).
/// InvalidArgument for a missing part, non-numbers, or a value <= 0.
core::Result<std::pair<double, double>> parseTypedSize(const QString& text);

/// An angle in degrees (finite, any sign).
core::Result<double> parseTypedAngle(const QString& text);

/// The characters typed while a tool is active (the numeric entry overlay). Accepts digits,
/// '.', ',', '-', '+', 'x' / 'X' / '*' / ';' / 'х' (size separator) and spaces; everything else
/// is rejected so tool keys (axis letters, Esc) keep working.
class TypedEntry {
public:
    /// Appends `c` when accepted; returns whether it was. 'x' is accepted only after a digit
    /// when `allowSize` (otherwise X stays the axis-lock key).
    bool feed(QChar c, bool allowSize);
    /// Removes the last character; false when the entry was already empty.
    bool backspace();
    void clear() { text_.clear(); }
    bool empty() const noexcept { return text_.isEmpty(); }
    const QString& text() const noexcept { return text_; }

private:
    QString text_;
};

} // namespace fos::app
