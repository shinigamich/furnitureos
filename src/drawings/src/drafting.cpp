// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/drawings/drafting.hpp"

#include <cmath>
#include <set>

namespace fos::drawings {

LineStyle lineStyleOf(DraftLineType t) noexcept {
    switch (t) {
    case DraftLineType::Solid: return LineStyle::Visible;
    case DraftLineType::Dashed: return LineStyle::Hidden;
    case DraftLineType::Center: return LineStyle::Center;
    }
    return LineStyle::Visible;
}

const char* toString(DraftLineType t) noexcept {
    switch (t) {
    case DraftLineType::Solid: return "solid";
    case DraftLineType::Dashed: return "dashed";
    case DraftLineType::Center: return "center";
    }
    return "solid";
}

const char* toString(DraftDimensionKind k) noexcept {
    switch (k) {
    case DraftDimensionKind::Horizontal: return "horizontal";
    case DraftDimensionKind::Vertical: return "vertical";
    case DraftDimensionKind::Aligned: return "aligned";
    case DraftDimensionKind::Radius: return "radius";
    case DraftDimensionKind::Diameter: return "diameter";
    case DraftDimensionKind::Angular: return "angular";
    case DraftDimensionKind::OrdinateX: return "ordinate-x";
    case DraftDimensionKind::OrdinateY: return "ordinate-y";
    case DraftDimensionKind::Level: return "level";
    }
    return "aligned";
}

const char* toString(SheetViewKind k) noexcept {
    switch (k) {
    case SheetViewKind::Front: return "front";
    case SheetViewKind::Back: return "back";
    case SheetViewKind::Left: return "left";
    case SheetViewKind::Right: return "right";
    case SheetViewKind::Top: return "top";
    case SheetViewKind::Bottom: return "bottom";
    case SheetViewKind::Isometric: return "isometric";
    case SheetViewKind::Exploded: return "exploded";
    case SheetViewKind::ProjectElevation: return "project-elevation";
    case SheetViewKind::ProjectPlan: return "project-plan";
    case SheetViewKind::Part: return "part";
    }
    return "front";
}

bool isPictorial(SheetViewKind k) noexcept { return k == SheetViewKind::Isometric || k == SheetViewKind::Exploded; }

bool isProjectView(SheetViewKind k) noexcept {
    return k == SheetViewKind::ProjectElevation || k == SheetViewKind::ProjectPlan;
}

ViewKind orthoKind(SheetViewKind k) noexcept {
    switch (k) {
    case SheetViewKind::ProjectPlan: return ViewKind::Top;
    case SheetViewKind::Back: return ViewKind::Back;
    case SheetViewKind::Left: return ViewKind::Left;
    case SheetViewKind::Right: return ViewKind::Right;
    case SheetViewKind::Top: return ViewKind::Top;
    case SheetViewKind::Bottom: return ViewKind::Bottom;
    default: return ViewKind::Front;
    }
}

DraftLayer defaultLayer() { return DraftLayer{kDefaultLayerId, kDefaultLayerId, true, 0x000000}; }

bool DraftDocument::empty() const noexcept {
    return sheets.empty() && (layers.empty() || (layers.size() == 1 && layers.front() == defaultLayer()));
}

namespace {
template <class Sheet, class Doc>
Sheet* findSheetT(Doc& doc, std::string_view id) noexcept {
    for (auto& s : doc.sheets)
        if (s.id == id) return &s;
    return nullptr;
}
template <class View, class Sheet>
View* findViewT(Sheet& sheet, std::string_view id) noexcept {
    for (auto& v : sheet.views)
        if (v.id == id) return &v;
    return nullptr;
}
template <class Entity, class Sheet>
Entity* findEntityT(Sheet& sheet, std::string_view id) noexcept {
    for (auto& e : sheet.entities)
        if (e.id == id) return &e;
    return nullptr;
}
} // namespace

DraftSheet* findSheet(DraftDocument& doc, std::string_view id) noexcept { return findSheetT<DraftSheet>(doc, id); }
const DraftSheet* findSheet(const DraftDocument& doc, std::string_view id) noexcept {
    return findSheetT<const DraftSheet>(doc, id);
}
SheetView* findView(DraftSheet& sheet, std::string_view id) noexcept { return findViewT<SheetView>(sheet, id); }
const SheetView* findView(const DraftSheet& sheet, std::string_view id) noexcept {
    return findViewT<const SheetView>(sheet, id);
}
DraftEntity* findEntity(DraftSheet& sheet, std::string_view id) noexcept { return findEntityT<DraftEntity>(sheet, id); }
const DraftEntity* findEntity(const DraftSheet& sheet, std::string_view id) noexcept {
    return findEntityT<const DraftEntity>(sheet, id);
}
const DraftLayer* findLayer(const DraftDocument& doc, std::string_view id) noexcept {
    for (const DraftLayer& l : doc.layers)
        if (l.id == id) return &l;
    return nullptr;
}

std::string nextId(const DraftDocument& doc, std::string_view prefix) {
    std::set<std::string> used;
    for (const DraftLayer& l : doc.layers) used.insert(l.id);
    for (const DraftSheet& s : doc.sheets) {
        used.insert(s.id);
        for (const SheetView& v : s.views) used.insert(v.id);
        for (const DraftEntity& e : s.entities) used.insert(e.id);
    }
    for (std::size_t n = 1;; ++n) {
        std::string id = std::string(prefix) + std::to_string(n);
        if (!used.contains(id)) return id;
    }
}

namespace {
template <class E, class P>
std::vector<P*> pointsOfT(E& entity) {
    std::vector<P*> out;
    std::visit(
        [&](auto& s) {
            using T = std::decay_t<decltype(s)>;
            if constexpr (std::is_same_v<T, DraftLine>) {
                out = {&s.a, &s.b};
            } else if constexpr (std::is_same_v<T, DraftPolyline>) {
                for (auto& p : s.points) out.push_back(&p);
            } else if constexpr (std::is_same_v<T, DraftCircle> || std::is_same_v<T, DraftArc>) {
                out = {&s.center};
            } else if constexpr (std::is_same_v<T, DraftText>) {
                out = {&s.position};
            } else if constexpr (std::is_same_v<T, DraftLeader>) {
                out = {&s.target, &s.textPosition};
            } else if constexpr (std::is_same_v<T, DraftHatch>) {
                for (auto& p : s.boundary) out.push_back(&p);
            } else {
                for (auto& p : s.points) out.push_back(&p);
            }
        },
        entity.shape);
    return out;
}
} // namespace

std::vector<DraftPoint*> pointsOf(DraftEntity& e) { return pointsOfT<DraftEntity, DraftPoint>(e); }
std::vector<const DraftPoint*> pointsOf(const DraftEntity& e) { return pointsOfT<const DraftEntity, const DraftPoint>(e); }

namespace {

core::Error bad(std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); }
bool finite(Vec2 p) noexcept { return std::isfinite(p.x) && std::isfinite(p.y); }
std::string num(double v) { return core::formatLength(v, 3); }

std::size_t requiredPoints(DraftDimensionKind k) noexcept {
    switch (k) {
    case DraftDimensionKind::Angular: return 3;
    default: return 2;
    }
}

core::Result<void> checkEntity(const DraftSheet& sheet, const DraftEntity& e) {
    const std::string where = "entity '" + e.id + "' on sheet '" + sheet.name + "'";
    if (!(std::isfinite(e.style.weight) && e.style.weight > 0))
        return bad("The line weight of " + where + " must be a positive number of mm, got " + num(e.style.weight) + ".");
    for (const DraftPoint* p : pointsOf(e))
        if (!finite(p->paper) || (p->anchor && !(std::isfinite(p->anchor->fraction.x) &&
                                                 std::isfinite(p->anchor->fraction.y) &&
                                                 std::isfinite(p->anchor->fraction.z))))
            return bad("A point of " + where + " is not a finite number.");
    std::string problem;
    std::visit(
        [&](const auto& s) {
            using T = std::decay_t<decltype(s)>;
            if constexpr (std::is_same_v<T, DraftPolyline>) {
                if (s.points.size() < 2)
                    problem = "The polyline " + where + " needs at least 2 points, it has " +
                              std::to_string(s.points.size()) + ".";
            } else if constexpr (std::is_same_v<T, DraftCircle> || std::is_same_v<T, DraftArc>) {
                if (!(std::isfinite(s.radius) && s.radius > 0))
                    problem = "The radius of " + where + " must be positive, got " + num(s.radius) + " mm.";
                if constexpr (std::is_same_v<T, DraftArc>)
                    if (!std::isfinite(s.startDeg) || !std::isfinite(s.endDeg))
                        problem = "The angles of the arc " + where + " must be finite numbers.";
            } else if constexpr (std::is_same_v<T, DraftText> || std::is_same_v<T, DraftLeader>) {
                if (!(std::isfinite(s.height) && s.height > 0))
                    problem = "The text height of " + where + " must be positive, got " + num(s.height) + " mm.";
                if constexpr (std::is_same_v<T, DraftText>)
                    if (!std::isfinite(s.rotationDeg)) problem = "The rotation of " + where + " must be finite.";
            } else if constexpr (std::is_same_v<T, DraftHatch>) {
                if (s.boundary.size() < 3)
                    problem = "The hatch " + where + " needs a boundary of at least 3 points, it has " +
                              std::to_string(s.boundary.size()) + ".";
                else if (!(std::isfinite(s.spacing) && s.spacing > 0))
                    problem = "The hatch spacing of " + where + " must be positive, got " + num(s.spacing) + " mm.";
                else if (!std::isfinite(s.angleDeg))
                    problem = "The hatch angle of " + where + " must be finite.";
            } else if constexpr (std::is_same_v<T, DraftDimension>) {
                const std::size_t need = requiredPoints(s.kind);
                if (s.points.size() != need)
                    problem = std::string("The ") + toString(s.kind) + " dimension " + where + " needs " +
                              std::to_string(need) + " points, it has " + std::to_string(s.points.size()) + ".";
                else if (!std::isfinite(s.offset))
                    problem = "The offset of the dimension " + where + " must be finite.";
                else if (!(std::isfinite(s.textHeight) && s.textHeight > 0))
                    problem = "The text height of the dimension " + where + " must be positive, got " +
                              num(s.textHeight) + " mm.";
            }
        },
        e.shape);
    if (!problem.empty()) return bad(problem);
    return {};
}

core::Result<void> checkView(const DraftSheet& sheet, const SheetView& v) {
    const std::string where = "view '" + v.id + "' on sheet '" + sheet.name + "'";
    if (!(std::isfinite(v.scale.numerator) && std::isfinite(v.scale.denominator) && v.scale.numerator > 0 &&
          v.scale.denominator > 0))
        return bad("The scale of " + where + " must be a positive ratio, got " + num(v.scale.numerator) + ":" +
                   num(v.scale.denominator) + ".");
    if (!finite(v.origin)) return bad("The position of " + where + " is not a finite number.");
    if (v.sectionPosition && !std::isfinite(*v.sectionPosition))
        return bad("The section position of " + where + " is not a finite number.");
    if (!(std::isfinite(v.explodeFactor) && v.explodeFactor >= 1.0 && v.explodeFactor <= 10.0))
        return bad("The explode factor of " + where + " must be within [1, 10], got " + num(v.explodeFactor) + ".");
    if (v.runIndex < 0) return bad("The run number of " + where + " must not be negative, got " + std::to_string(v.runIndex) + ".");
    if (v.kind == SheetViewKind::Part && v.partId.empty()) return bad("The part drawing " + where + " names no part.");
    if (v.quantity < 1) return bad("The quantity of " + where + " must be at least 1, got " + std::to_string(v.quantity) + ".");
    return {};
}

} // namespace

core::Result<void> checkDocument(const DraftDocument& doc) {
    std::set<std::string> ids;
    auto claim = [&](const std::string& id, const std::string& what) -> core::Result<void> {
        if (id.empty()) return bad("A " + what + " has an empty id.");
        if (!ids.insert(id).second) return bad("The id '" + id + "' of a " + what + " is used twice in the drawing sheets.");
        return {};
    };
    for (const DraftLayer& l : doc.layers)
        if (auto r = claim(l.id, "layer"); !r) return r;
    for (const DraftSheet& s : doc.sheets) {
        if (auto r = claim(s.id, "sheet"); !r) return r;
        if (s.format == PaperFormat::Custom && !(s.custom.width > 0 && s.custom.height > 0))
            return bad("The custom paper of sheet '" + s.name + "' must have a positive size, got " +
                       num(s.custom.width) + " x " + num(s.custom.height) + " mm.");
        for (const SheetView& v : s.views) {
            if (auto r = claim(v.id, "view"); !r) return r;
            if (auto r = checkView(s, v); !r) return r;
        }
        for (const DraftEntity& e : s.entities) {
            if (auto r = claim(e.id, "drawing entity"); !r) return r;
            if (auto r = checkEntity(s, e); !r) return r;
        }
    }
    return {};
}

} // namespace fos::drawings
