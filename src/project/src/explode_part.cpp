// SPDX-License-Identifier: AGPL-3.0-only
// "Convert to panels", one part: the free panel item that re-generates a generated part exactly
// (explode.hpp: panelFromPart), with the contour as a Custom ContourSpec, the machining as user
// operations and a field-by-field check of the re-generated part.
#include "fos/project/explode.hpp"

#include "fos/furniture/contour.hpp"
#include "fos/project/panel_ops.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <set>

namespace fos::project {
namespace {

using furniture::PanelOrientation;
using geometry::Contour;
using geometry::Vec3;

/// Geometric agreement of a re-generated value with the original (mm). The values are computed
/// from the same doubles, so they normally agree bit for bit; the tolerance only absorbs one
/// rounding step of (x - t) + t style recomputations.
constexpr double kExactEps = 1e-9;
constexpr double kPlacementEps = 1e-6;

/// Shortest text that parses back to exactly `v` (std::to_chars round trip).
std::string exactText(double v) {
    std::array<char, 64> buf{};
    const auto r = std::to_chars(buf.data(), buf.data() + buf.size(), v);
    return std::string(buf.data(), r.ptr);
}

std::string num(double v) { return core::formatLength(v, 3); }

core::Error refuse(const domain::Part& part, const std::string& message) {
    return core::makeError(core::ErrorCode::InvalidArgument,
                           "Part '" + part.name + "' (" + part.id.str() + ") cannot be converted to a free panel: " +
                               message,
                           part.id.str());
}

bool near(double a, double b, double eps = kExactEps) { return std::fabs(a - b) <= eps; }
bool near(Vec3 a, Vec3 b, double eps) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

bool sameContour(const Contour& a, const Contour& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!near(a.vertices[i].point.x, b.vertices[i].point.x) || !near(a.vertices[i].point.y, b.vertices[i].point.y) ||
            !near(a.vertices[i].bulge, b.vertices[i].bulge, 1e-12))
            return false;
    return true;
}

// ------------------------------------------------------------------ orientation

/// Orientation whose part rotation equals the part's rotation in its assembly, and the panel's
/// minimum corner (x, y, z) for it; nullopt when the part is rotated otherwise.
struct Fit {
    PanelOrientation orientation;
    Vec3 corner;
};

std::optional<Fit> fitOrientation(const domain::Part& part) {
    const geometry::Transform& t = part.placement;
    const auto is = [&](Vec3 x, Vec3 y) { return t.xAxis == x && t.yAxis == y; };
    if (is({1, 0, 0}, {0, 1, 0})) return Fit{PanelOrientation::Horizontal, t.origin};
    // furniture::generatePanel: VerticalSide origin on the +X face, VerticalFront on the rear face.
    if (is({0, 0, 1}, {0, 1, 0})) return Fit{PanelOrientation::VerticalSide, t.origin - Vec3{part.thickness, 0, 0}};
    if (is({1, 0, 0}, {0, 0, 1})) return Fit{PanelOrientation::VerticalFront, t.origin - Vec3{0, part.thickness, 0}};
    return std::nullopt;
}

// ------------------------------------------------------------------ contour

using Band = std::optional<domain::EdgeBandId>;

/// Box side a straight outline segment lies on (part frame [0,L]x[0,W]); nullopt otherwise.
std::optional<domain::EdgeSide> boxSide(const Contour& c, std::size_t i, double L, double W) {
    if (c.vertices[i].bulge != 0.0) return std::nullopt;
    const auto a = c.vertices[i].point, b = c.vertices[(i + 1) % c.size()].point;
    if (near(a.y, 0) && near(b.y, 0)) return domain::EdgeSide::L1;
    if (near(a.y, W) && near(b.y, W)) return domain::EdgeSide::L2;
    if (near(a.x, 0) && near(b.x, 0)) return domain::EdgeSide::W1;
    if (near(a.x, L) && near(b.x, L)) return domain::EdgeSide::W2;
    return std::nullopt;
}

core::Result<furniture::CutoutSpec> cutoutSpec(const domain::Part& part, const Contour& c, std::size_t index) {
    const geometry::Rect2 bb = geometry::bounds(c);
    const double l = bb.max.x - bb.min.x, w = bb.max.y - bb.min.y;
    furniture::CutoutSpec spec;
    const geometry::Vec2 centre{(bb.min.x + bb.max.x) / 2, (bb.min.y + bb.max.y) / 2};
    if (sameContour(geometry::circleContour(centre, l / 2), c)) {
        spec.kind = furniture::CutoutKind::Circle;
        spec.x = exactText(centre.x);
        spec.y = exactText(centre.y);
        spec.radius = exactText(l / 2);
        return spec;
    }
    std::vector<double> radii{0.0};
    for (std::size_t i = 0; i < c.size(); ++i)
        if (c.vertices[i].bulge != 0.0) radii.push_back(geometry::segmentInfo(c, i).radius);
    for (double r : radii) {
        const double rr[4] = {r, r, r, r};
        auto rect = geometry::roundedRectangleContour(l, w, rr);
        if (!rect || !sameContour(geometry::translated(rect.value(), bb.min), c)) continue;
        spec.kind = furniture::CutoutKind::Rectangle;
        spec.x = exactText(bb.min.x);
        spec.y = exactText(bb.min.y);
        spec.length = exactText(l);
        spec.width = exactText(w);
        if (r != 0.0) spec.radius = exactText(r);
        return spec;
    }
    return refuse(part, "cut-out " + std::to_string(index + 1) + " (" + num(l) + " x " + num(w) +
                            " mm) is neither a circle nor a rounded rectangle.");
}

/// Custom ContourSpec reproducing `part.shape`, and the four panel edges the outline bands are
/// taken from (ContourVertexSpec::bandFrom is set on every vertex).
core::Result<furniture::ContourSpec> contourSpec(const domain::Part& part, std::array<Band, 4>& edges) {
    const domain::PartShape& shape = *part.shape;
    const Contour& outer = shape.outer;
    const std::size_t n = outer.size();
    const auto wanted = [&](std::size_t i) -> Band { return shape.outerEdges.empty() ? Band{} : shape.outerEdges[i]; };
    std::array<std::optional<Band>, 4> slot{}; // unassigned / assigned value
    const auto holding = [&](const Band& b) -> std::optional<std::size_t> {
        for (std::size_t k = 0; k < 4; ++k)
            if (slot[k] && *slot[k] == b) return k;
        return std::nullopt;
    };
    // A segment on a box side puts its band on that side's edge (when that band has no edge yet),
    // so the panel's four edges read naturally; every band is held by exactly one edge.
    std::vector<std::optional<domain::EdgeSide>> side(n);
    for (std::size_t i = 0; i < n; ++i) {
        side[i] = boxSide(outer, i, part.length, part.width);
        if (side[i]) {
            auto& s = slot[static_cast<std::size_t>(*side[i])];
            if (!s && !holding(wanted(i))) s = wanted(i);
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (holding(wanted(i))) continue;
        std::size_t k = 0;
        while (k < 4 && slot[k]) ++k;
        if (k == 4) return refuse(part, "its outline carries more than four different edge bands.");
        slot[k] = wanted(i);
    }
    if (!holding(Band{})) { // raw: an unassigned slot is raw
        for (std::size_t k = 0; k < 4; ++k)
            if (!slot[k]) {
                slot[k] = Band{};
                break;
            }
    }
    for (std::size_t k = 0; k < 4; ++k) edges[k] = slot[k] ? *slot[k] : Band{};

    furniture::ContourSpec spec;
    spec.kind = furniture::ContourKind::Custom;
    for (std::size_t i = 0; i < n; ++i) {
        furniture::ContourVertexSpec v;
        v.x = exactText(outer.vertices[i].point.x);
        v.y = exactText(outer.vertices[i].point.y);
        v.bulge = outer.vertices[i].bulge;
        const Band b = wanted(i);
        if (side[i] && slot[static_cast<std::size_t>(*side[i])] && *slot[static_cast<std::size_t>(*side[i])] == b)
            v.bandFrom = *side[i];
        else if (const auto k = holding(b))
            v.bandFrom = static_cast<domain::EdgeSide>(*k);
        else
            return refuse(part, "the edge band of outline segment " + std::to_string(i + 1) + " cannot be assigned.");
        spec.vertices.push_back(std::move(v));
    }
    for (std::size_t i = 0; i < shape.cutouts.size(); ++i) {
        auto c = cutoutSpec(part, shape.cutouts[i], i);
        if (!c) return c.error();
        spec.cutouts.push_back(std::move(c.value()));
    }
    return spec;
}

// ------------------------------------------------------------------ operations

/// The user operation that expands exactly into `op` (a parametric groove / pocket when that
/// reproduces it bit for bit, else the free groove / pocket).
PanelOperationShape userShape(const domain::Operation& op, double L, double W, double T) {
    const auto expandsTo = [&](const PanelOperationShape& candidate) {
        PanelOperation probe{"p", candidate, {}};
        auto e = expandPanelOperations({probe}, domain::PartId("p"), L, W, T);
        return e && e.value().size() == 1 && e.value().front().shape == op.shape;
    };
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) return *h;
    if (const auto* g = std::get_if<domain::Groove>(&op.shape)) {
        const geometry::Vec2 e = panelFaceExtent(g->face, L, W, T);
        PanelGroove pg;
        pg.face = g->face;
        pg.width = g->width;
        pg.depth = g->depth;
        if (g->v1 == g->v2 || g->u1 == g->u2) {
            const bool alongU = g->v1 == g->v2;
            pg.axis = alongU ? FaceAxis::U : FaceAxis::V;
            pg.offset = alongU ? g->v1 : g->u1;
            pg.start = alongU ? g->u1 : g->v1;
            pg.end = alongU ? g->u2 : g->v2;
            pg.fullLength = pg.start == 0.0 && pg.end == (alongU ? e.x : e.y);
            if (expandsTo(pg)) return pg;
            pg.fullLength = false;
            if (expandsTo(pg)) return pg;
        }
        return *g;
    }
    const auto& p = std::get<domain::Pocket>(op.shape);
    if (p.contour.size() == 4) {
        RectPocket rp;
        rp.face = p.face;
        rp.u = p.contour[0].x;
        rp.v = p.contour[0].y;
        rp.sizeU = p.contour[1].x - p.contour[0].x;
        rp.sizeV = p.contour[3].y - p.contour[0].y;
        rp.depth = p.depth;
        rp.through = p.through;
        rp.cornerRadius = p.cornerRadius;
        if (rp.sizeU > 0 && rp.sizeV > 0 && expandsTo(rp)) return rp;
    }
    return p;
}

/// Readable unique id of a user operation: the generated id without "<part id>/op.", or "u<n>".
std::string userOperationId(const domain::Operation& op, const domain::Part& part, std::set<std::string>& used) {
    std::string id = op.id.str();
    const std::string prefix = part.id.str() + "/op.";
    if (id.rfind(prefix, 0) == 0) {
        id = id.substr(prefix.size());
    } else if (const auto slash = id.find('/'); slash != std::string::npos) {
        // Hardware drilling "<item>/hw.hinges.door.left/op.1" -> "hw.hinges.door.left.1".
        id = id.substr(slash + 1);
        for (std::size_t at; (at = id.find("/op.")) != std::string::npos;) id.replace(at, 4, ".");
        std::replace(id.begin(), id.end(), '/', '.');
    }
    if (id.empty() || used.count(id) != 0) {
        for (std::size_t n = 1;; ++n)
            if (used.count("u" + std::to_string(n)) == 0) {
                id = "u" + std::to_string(n);
                break;
            }
    }
    used.insert(id);
    return id;
}

// ------------------------------------------------------------------ check

bool sameOperationShape(const domain::OperationShape& a, const domain::OperationShape& b) {
    if (a.index() != b.index()) return false;
    if (const auto* h = std::get_if<domain::Hole>(&a)) {
        const auto& o = std::get<domain::Hole>(b);
        return h->face == o.face && near(h->u, o.u) && near(h->v, o.v) && near(h->diameter, o.diameter) &&
               near(h->depth, o.depth) && h->through == o.through;
    }
    if (const auto* g = std::get_if<domain::Groove>(&a)) {
        const auto& o = std::get<domain::Groove>(b);
        return g->face == o.face && near(g->u1, o.u1) && near(g->v1, o.v1) && near(g->u2, o.u2) && near(g->v2, o.v2) &&
               near(g->width, o.width) && near(g->depth, o.depth);
    }
    const auto& p = std::get<domain::Pocket>(a);
    const auto& o = std::get<domain::Pocket>(b);
    if (p.face != o.face || p.through != o.through || !near(p.depth, o.depth) || !near(p.cornerRadius, o.cornerRadius) ||
        p.contour.size() != o.contour.size())
        return false;
    for (std::size_t i = 0; i < p.contour.size(); ++i)
        if (!near(p.contour[i].x, o.contour[i].x) || !near(p.contour[i].y, o.contour[i].y)) return false;
    return true;
}

/// First field in which the panel's re-generated part differs from the original; empty = none.
std::string firstDifference(const domain::Part& want, const geometry::Transform& wantWorld, const domain::Part& got,
                            const geometry::Transform& gotWorld) {
    if (got.name != want.name) return "name";
    if (got.role != want.role) return "role";
    if (!near(got.length, want.length)) return "length (" + num(got.length) + " instead of " + num(want.length) + " mm)";
    if (!near(got.width, want.width)) return "width (" + num(got.width) + " instead of " + num(want.width) + " mm)";
    if (!near(got.thickness, want.thickness)) return "thickness";
    if (got.material != want.material) return "material";
    if (got.edges != want.edges) return "edge bands";
    if (got.grain != want.grain) return "grain";
    if (got.custom != want.custom) return "custom data";
    if (!near(gotWorld.origin, wantWorld.origin, kPlacementEps) || !near(gotWorld.xAxis, wantWorld.xAxis, 1e-12) ||
        !near(gotWorld.yAxis, wantWorld.yAxis, 1e-12))
        return "position";
    if (got.shape.has_value() != want.shape.has_value()) return "contour";
    if (got.shape) {
        if (!sameContour(got.shape->outer, want.shape->outer)) return "outline";
        if (got.shape->cutouts.size() != want.shape->cutouts.size()) return "cut-outs";
        for (std::size_t i = 0; i < got.shape->cutouts.size(); ++i)
            if (!sameContour(got.shape->cutouts[i], want.shape->cutouts[i])) return "cut-out " + std::to_string(i + 1);
        const auto bands = [](const domain::PartShape& s) {
            return s.outerEdges.empty() ? std::vector<Band>(s.outer.size()) : s.outerEdges;
        };
        if (bands(*got.shape) != bands(*want.shape)) return "outline edge bands";
    }
    if (got.operations.size() != want.operations.size()) return "machining (operation count)";
    for (std::size_t i = 0; i < got.operations.size(); ++i)
        if (!sameOperationShape(got.operations[i].shape, want.operations[i].shape) ||
            got.operations[i].note != want.operations[i].note)
            return "machining operation '" + want.operations[i].id.str() + "'";
    return {};
}

} // namespace

core::Result<PanelItem> panelFromPart(const domain::Part& part, const geometry::Transform& assemblyPlacement,
                                      const furniture::Libraries& libraries, const std::string& itemId) {
    const domain::Material* material = libraries.findMaterial(part.material);
    if (material == nullptr) return refuse(part, "its material '" + part.material.str() + "' is not in the library.");
    if (!near(material->thickness, part.thickness))
        return refuse(part, "it is " + num(part.thickness) + " mm thick but its material '" + material->name + "' is " +
                                num(material->thickness) + " mm.");
    PanelItem item;
    item.id = domain::AssemblyId(itemId);
    item.panel = furniture::makePanel(part.id, part.name, part.material);
    item.panel.role = part.role;
    Vec3 corner{};
    if (const auto fit = fitOrientation(part)) {
        item.panel.orientation = fit->orientation;
        item.placement = assemblyPlacement;
        corner = fit->corner;
    } else { // any other rotation: the whole part frame goes into the item placement
        item.panel.orientation = PanelOrientation::Horizontal;
        item.placement = assemblyPlacement * part.placement;
    }
    parametric::Transaction tx;
    namespace pp = furniture::panel_param;
    tx.setValue(pp::kLength, part.length);
    tx.setValue(pp::kWidth, part.width);
    tx.setValue(pp::kX, corner.x);
    tx.setValue(pp::kY, corner.y);
    tx.setValue(pp::kZ, corner.z);
    if (auto r = item.panel.parameters.apply(tx); !r) return refuse(part, r.error().message);
    if (part.shape) {
        auto spec = contourSpec(part, item.panel.edges);
        if (!spec) return spec.error();
        item.panel.contour = std::move(spec.value());
    } else {
        item.panel.edges = part.edges;
    }
    const domain::GrainDirection automatic =
        material->hasGrain ? domain::GrainDirection::AlongLength : domain::GrainDirection::None;
    if (part.grain != automatic) item.grain = part.grain;
    item.partCustom = part.custom;
    std::set<std::string> used;
    for (const domain::Operation& op : part.operations)
        item.operations.push_back(
            {userOperationId(op, part, used), userShape(op, part.length, part.width, part.thickness), op.note});

    // Re-generate and compare (the exactness guarantee of explode.hpp).
    auto gen = furniture::generatePanel(item.panel, libraries);
    if (!gen) return refuse(part, gen.error().message);
    domain::Part& got = gen.value().part;
    if (auto r = applyPanelUserData(item, got); !r) return refuse(part, r.error().message);
    for (const auto& [key, value] : item.partCustom) got.custom[key] = value;
    const std::string diff =
        firstDifference(part, assemblyPlacement * part.placement, got, item.placement * got.placement);
    if (!diff.empty()) return refuse(part, "the free panel would differ in its " + diff + ".");
    return item;
}

} // namespace fos::project
