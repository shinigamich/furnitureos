// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/furniture/spacing.hpp"

#include "fos/core/units.hpp"

#include <cmath>

namespace fos::furniture {
namespace {

std::string num(double v) { return core::formatLength(v, 2); }

core::Error bad(const std::string& message) { return core::makeError(core::ErrorCode::InvalidArgument, message); }
core::Error tight(const std::string& message) { return core::makeError(core::ErrorCode::ConstraintViolation, message); }

std::vector<double> even(int n, double span, double thickness) {
    std::vector<double> out;
    const double clear = (span - n * thickness) / (n + 1);
    for (int i = 1; i <= n; ++i) out.push_back(i * clear + (i - 1) * thickness);
    return out;
}

} // namespace

core::Result<std::vector<double>> spacingOffsets(const SpacingRule& rule, double span, double thickness, int maxBoards,
                                                 const std::string& what) {
    constexpr double eps = core::kLengthEps;
    if (!std::isfinite(span) || span <= eps)
        return tight(what + " has no clear space (" + num(span) + " mm) for boards.");
    if (!std::isfinite(thickness) || thickness <= eps)
        return bad(what + ": the board thickness " + num(thickness) + " mm must be positive.");
    const auto tooMany = [&](std::size_t n) {
        return tight(what + ": the rule " + describe(rule) + " gives " + std::to_string(n) + " boards; the limit is " +
                     std::to_string(maxBoards) + ".");
    };
    switch (rule.mode) {
    case SpacingMode::Count: {
        if (rule.count < 0) return bad(what + " has a board count of " + std::to_string(rule.count) + "; it must be 0 or more.");
        if (rule.count > maxBoards) return tooMany(static_cast<std::size_t>(rule.count));
        const int n = rule.count;
        if (n > 0 && (span - n * thickness) / (n + 1) <= eps)
            return tight(what + " is " + num(span) + " mm; " + std::to_string(n) + " boards of " + num(thickness) +
                         " mm need more than " + num(n * thickness) + " mm. Reduce the count.");
        return even(n, span, thickness);
    }
    case SpacingMode::Step: {
        if (!std::isfinite(rule.step) || rule.step <= thickness + eps)
            return bad(what + " has a step of " + num(rule.step) + " mm; it must be greater than the board thickness (" +
                       num(thickness) + " mm).");
        // Board k's far face at k * step; a clear gap must remain after the last board.
        const double fit = std::floor((span - eps) / rule.step);
        if (fit > maxBoards) return tooMany(static_cast<std::size_t>(fit));
        const int n = static_cast<int>(fit);
        std::vector<double> out;
        for (int k = 1; k <= n; ++k) out.push_back(k * rule.step - thickness);
        return out;
    }
    case SpacingMode::MinGap: {
        if (!std::isfinite(rule.minGap) || rule.minGap <= eps)
            return bad(what + " has a minimum clear gap of " + num(rule.minGap) + " mm; it must be positive.");
        // (span - n T) / (n + 1) >= g  <=>  n <= (span - g) / (g + T).
        const double fit = std::floor((span - rule.minGap + eps) / (rule.minGap + thickness));
        if (fit < 1) return std::vector<double>{};
        if (fit > maxBoards) return tooMany(static_cast<std::size_t>(fit));
        return even(static_cast<int>(fit), span, thickness);
    }
    case SpacingMode::Positions: {
        if (rule.positions.size() > static_cast<std::size_t>(maxBoards)) return tooMany(rule.positions.size());
        double end = 0; // far face of the previous board (start of the span for the first)
        for (std::size_t i = 0; i < rule.positions.size(); ++i) {
            const double p = rule.positions[i];
            const std::string which = "position " + std::to_string(i + 1) + " (" + num(p) + " mm)";
            if (!std::isfinite(p)) return bad(what + ": " + which + " is not a number.");
            if (p - end <= eps)
                return tight(what + ": " + which + (i == 0 ? " leaves no clear gap at the start of the span."
                                                         : " leaves no clear gap after the board at " +
                                                               num(rule.positions[i - 1]) + " mm (" + num(thickness) +
                                                               " mm thick); give the positions in ascending order."));
            end = p + thickness;
        }
        if (!rule.positions.empty() && span - end <= eps)
            return tight(what + " is " + num(span) + " mm; the board at " + num(rule.positions.back()) + " mm (" +
                         num(thickness) + " mm thick) leaves no clear gap at the end.");
        return rule.positions;
    }
    }
    return bad(what + " has an unknown spacing mode.");
}

std::string describe(const SpacingRule& rule) {
    switch (rule.mode) {
    case SpacingMode::Count: return std::to_string(rule.count) + " evenly";
    case SpacingMode::Step: return "every " + num(rule.step) + " mm";
    case SpacingMode::MinGap: return "as many as fit with >= " + num(rule.minGap) + " mm clear";
    case SpacingMode::Positions: {
        std::string out = "at ";
        for (std::size_t i = 0; i < rule.positions.size(); ++i) out += (i == 0 ? "" : ", ") + num(rule.positions[i]);
        return rule.positions.empty() ? std::string("at no positions") : out + " mm";
    }
    }
    return "?";
}

} // namespace fos::furniture
