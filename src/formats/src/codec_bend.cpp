// SPDX-License-Identifier: AGPL-3.0-only
// JSON codec of domain::PartBend (bent panels, ADR-0009).
#include "codec_reader.hpp"
#include "fos/formats/codec.hpp"

#include <utility>

namespace fos::formats {
using namespace detail;

namespace {

// Stable file tokens (independent of domain::toString).
constexpr std::pair<domain::BendSurface, const char*> kSurfaces[] = {
    {domain::BendSurface::Inner, "inner"}, {domain::BendSurface::Neutral, "neutral"}, {domain::BendSurface::Outer, "outer"}};
constexpr std::pair<domain::BendDirection, const char*> kDirections[] = {
    {domain::BendDirection::TowardA, "a"}, {domain::BendDirection::TowardB, "b"}};

template <class E, std::size_t N> const char* tokenOf(const std::pair<E, const char*> (&table)[N], E e) {
    for (const auto& [v, t] : table)
        if (v == e) return t;
    return "";
}

template <class E, std::size_t N>
void readToken(ObjectReader& r, std::string_view key, E& out, const std::pair<E, const char*> (&table)[N]) {
    const Json* value = r.find(key);
    if (value == nullptr) return;
    if (value->is_string()) {
        const std::string s = value->get<std::string>();
        for (const auto& [v, t] : table)
            if (s == t) {
                out = v;
                return;
            }
    }
    std::string allowed;
    for (const auto& [v, t] : table) allowed += (allowed.empty() ? "\"" : ", \"") + std::string(t) + "\"";
    r.failAt(key, "expected one of " + allowed + ", got " + describe(*value));
}

} // namespace

Json toJson(const domain::PartBend& b) {
    Json j = Json::object();
    j["radius"] = b.radius;
    j["angle"] = b.angle;
    j["direction"] = tokenOf(kDirections, b.direction);
    j["radiusOn"] = tokenOf(kSurfaces, b.radiusOn);
    j["developedOn"] = tokenOf(kSurfaces, b.developedOn);
    j["straightBefore"] = b.straightBefore;
    return j;
}

core::Result<domain::PartBend> bendFromJson(const Json& json, std::string_view path) {
    ObjectReader r(json, path, "a bend");
    domain::PartBend b;
    r.number("radius", b.radius, NumberRule::Positive, true);
    r.number("angle", b.angle, NumberRule::Positive, true);
    readToken(r, "direction", b.direction, kDirections);
    readToken(r, "radiusOn", b.radiusOn, kSurfaces);
    readToken(r, "developedOn", b.developedOn, kSurfaces);
    r.number("straightBefore", b.straightBefore, NumberRule::NonNegative);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (b.angle > domain::kMaxBendAngle)
        return schemaError(joinPath(path, "angle"), "expected at most " + core::formatLength(domain::kMaxBendAngle, 0) +
                                                        " degrees, got " + core::formatLength(b.angle, 6));
    return b;
}

} // namespace fos::formats
