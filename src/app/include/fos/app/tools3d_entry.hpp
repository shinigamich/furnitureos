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

#include <optional>
#include <utility>
#include <vector>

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

/// What a ValueFields field holds (chooses the parser of its typed text and
/// the unit shown). Count: a number of pieces, no unit; the tool checks that it is whole.
enum class ValueKind { Length, Angle, Count };

/// One field of the on-canvas value box: caption, kind, the live value the tool shows while
/// the user drags (mm or degrees) and the text typed into it (empty = use the live value).
struct ValueField {
    QString label;
    ValueKind kind = ValueKind::Length;
    double live = 0;
    QString typed;
};

/// The typed fields of an interactive tool (the on-canvas value box, SketchUp "measurements
/// box"): e.g. length / width of a drawn panel or ΔX / ΔY / ΔZ of a move. Characters go into
/// the ACTIVE field (TypedEntry rules); Tab / Shift+Tab cycle the active field; a size
/// separator ('x', '*', ';', Cyrillic 'х') typed after a digit moves to the next field, so the
/// classic "600x400" still fills two fields. Widget-free.
class ValueFields {
public:
    /// Replaces the fields (labels, kinds, live values); clears everything typed, field 0 active.
    void define(std::vector<ValueField> fields);
    /// Sets the live value of field `index` (ignored when out of range).
    void setLive(std::size_t index, double value);
    /// Types `c` into the active field. `allowSeparator`: a size separator after a digit moves
    /// to the next field (when there is one). Returns whether the character was accepted.
    bool feed(QChar c, bool allowSeparator);
    /// Removes the last character of the active field; when it is empty, of the nearest
    /// previous non-empty field (which becomes active). False when nothing is typed at all.
    bool backspace();
    /// Tab / Shift+Tab: next / previous field, wrapping around. False with fewer than 2 fields.
    bool next();
    bool previous();
    /// Clears every typed text (live values stay), field 0 active.
    void clearTyped();

    bool anyTyped() const noexcept;
    std::size_t size() const noexcept { return fields_.size(); }
    std::size_t active() const noexcept { return active_; }
    const ValueField& field(std::size_t index) const { return fields_.at(index); }
    const std::vector<ValueField>& fields() const noexcept { return fields_; }

    /// Parsed typed value per field (nullopt = nothing typed there). The first field whose
    /// text does not parse gives its parser's InvalidArgument error (the text is quoted).
    core::Result<std::vector<std::optional<double>>> typedValues() const;
    /// typedValues() with the live value in every untyped field.
    core::Result<std::vector<double>> values() const;

private:
    std::vector<ValueField> fields_;
    std::vector<TypedEntry> entries_;
    std::size_t active_ = 0;
};

} // namespace fos::app
