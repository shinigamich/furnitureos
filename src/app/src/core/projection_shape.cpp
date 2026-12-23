// SPDX-License-Identifier: AGPL-3.0-only
// Shaping a free panel in a projection view: view -> part frame, outline editing, ContourSpec.
#include "fos/app/projection_shape.hpp"

#include "fos/core/units.hpp"
#include "fos/domain/model.hpp"
#include "fos/drawings/view.hpp"
#include "fos/furniture/contour.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/geometry/contour.hpp"
#include "fos/geometry/curve_intersect.hpp"
#include "fos/machining/validation.hpp"
#include "fos/project/panel_ops.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace fos::app {

namespace {

class ProjectionShapeText {
    Q_DECLARE_TR_FUNCTIONS(ProjectionShapeText)
};

using domain::EdgeSide;
using furniture::ContourKind;
using furniture::ContourSpec;
using furniture::ContourVertexSpec;
using geometry::Contour;
using geometry::cross;
using geometry::Rect2;
using geometry::Vec2;

constexpr double kTol = 1e-6;    // Same point, mm.
constexpr double kSnap = 1e-3;   // A rectangle side this close to an outline coordinate is on it, mm.
constexpr double kProbe = 1e-4;  // Offset of the side tests, mm.
constexpr double kMinSize = 0.1; // Smallest notch, mm.

QString q(const std::string& s) { return QString::fromStdString(s); }
QString mm(double v) { return q(core::formatLength(v, 1)); }

core::Error refuse(const QString& message, const std::string& context = {}) {
    return core::makeError(core::ErrorCode::InvalidArgument, message.toStdString(), context);
}

double rounded(double v) {
    const double r = std::round(v * 1e4) / 1e4;
    return r == 0.0 ? 0.0 : r;
}

std::string number(double v) { return core::formatLength(rounded(v), 4); }

/// Full precision: the factor of an arc's rise must reproduce the outline exactly.
std::string factor(double v) {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof buf, v);
    return std::string(buf, res.ptr);
}

// --- the panel being shaped ------------------------------------------------------------------

/// Maps between the view and the part frame: view = origin + ex * x + ey * y.
struct Frame {
    Vec2 origin, ex, ey;
    Vec2 toViewPoint(Vec2 p) const { return origin + ex * p.x + ey * p.y; }
    Vec2 toPart(Vec2 v) const {
        const Vec2 d = v - origin;
        return {geometry::dot(d, ex), geometry::dot(d, ey)};
    }
    Rect2 toPart(const Rect2& r) const {
        Rect2 out;
        out.expand(toPart(r.min));
        out.expand(toPart(r.max));
        return out;
    }
};

struct Panel {
    const project::PanelItem* item = nullptr;
    std::string itemId;
    domain::Part part; ///< Generated, with user machining.
    QString name;
    double L = 0, W = 0;
};

core::Result<Panel> panelOf(const project::Project& project, const std::string& itemId) {
    const project::Item* item = project.findItem(itemId);
    if (!item)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".",
                               itemId);
    const QString name = q(item->name());
    if (item->isCabinet())
        return refuse(ProjectionShapeText::tr("“%1” is a cabinet: convert it to panels first, then shape the panel.")
                          .arg(name),
                      itemId);
    if (!item->panel())
        return refuse(ProjectionShapeText::tr("“%1” is not a panel; only flat panels can be shaped.").arg(name),
                      itemId);
    if (item->panel()->panel.bend)
        return refuse(ProjectionShapeText::tr("“%1” is a bent panel; only flat panels can be shaped.").arg(name),
                      itemId);
    Panel out;
    out.item = item->panel();
    out.itemId = itemId;
    out.name = name;
    auto generated = furniture::generatePanel(out.item->panel, project.libraries);
    if (!generated) return generated.error();
    out.part = std::move(generated.value().part);
    if (auto user = project::applyPanelUserData(*out.item, out.part); !user) return user.error();
    out.L = out.part.length;
    out.W = out.part.width;
    return out;
}

/// The frame of a part seen face-on and square in `view`; nullopt otherwise.
std::optional<Frame> frameOf(ProjectionView view, const geometry::Transform& world) {
    const auto basis = drawings::viewBasis(toViewKind(view));
    if (!drawings::isAxisAligned(world) || std::abs(std::abs(geometry::dot(world.zAxis, basis.toViewer)) - 1.0) > 1e-9)
        return std::nullopt;
    Frame f;
    f.origin = toView(view, world.origin);
    f.ex = toView(view, world.xAxis);
    f.ey = toView(view, world.yAxis);
    return f;
}

struct Viewed {
    Panel panel;
    Frame frame;
};

core::Result<Viewed> viewedPanel(const project::Project& project, const project::Resolved& resolved,
                                 ProjectionView view, const std::string& itemId) {
    auto panel = panelOf(project, itemId);
    if (!panel) return panel.error();
    const domain::Assembly* assembly = resolved.model.findAssembly(domain::AssemblyId(itemId));
    if (!assembly || assembly->parts.empty())
        return refuse(ProjectionShapeText::tr("“%1” has no generated part to shape.").arg(panel.value().name), itemId);
    const auto frame = frameOf(view, assembly->placement * assembly->parts.front().placement);
    if (!frame)
        return refuse(ProjectionShapeText::tr("“%1” is edge-on or tilted in this view; shape it in a view that shows "
                                              "its face squarely.")
                          .arg(panel.value().name),
                      itemId);
    return Viewed{std::move(panel.value()), *frame};
}

Contour outlineOf(const domain::Part& part) {
    return part.shape ? part.shape->outer : geometry::rectangleContour(part.length, part.width);
}

/// The shapeable panel behind a projected part (nullptr: not shapeable).
const domain::Part* shapeablePart(const project::Resolved& resolved, const ProjectedPart& p,
                                  geometry::Transform& world) {
    if (p.cabinetPart || p.aspect != drawings::PanelAspect::FaceOn || !p.axisAligned) return nullptr;
    const domain::Assembly* assembly = resolved.model.findAssembly(domain::AssemblyId(p.itemId));
    if (!assembly || assembly->parts.size() != 1) return nullptr;
    const domain::Part& part = assembly->parts.front();
    if (part.id.str() != p.partId || part.bend) return nullptr;
    world = assembly->placement * part.placement;
    return &part;
}

Vec2 unitOf(Vec2 v) { return v * (1.0 / geometry::length(v)); }

bool collinearVertex(const Contour& c, std::size_t i) {
    const std::size_t n = c.size(), prev = (i + n - 1) % n;
    if (c.vertices[i].bulge != 0.0 || c.vertices[prev].bulge != 0.0) return false;
    const Vec2 a = unitOf(c.vertices[i].point - c.vertices[prev].point);
    const Vec2 b = unitOf(c.vertices[(i + 1) % n].point - c.vertices[i].point);
    return std::abs(cross(a, b)) < 1e-9 && geometry::dot(a, b) > 0;
}

// --- expressions ---------------------------------------------------------------------------------

/// Coordinate `v` of a side of length `size`; `fromFar` writes it relative to that length.
std::string coordinate(double v, double size, const char* name, bool fromFar) {
    if (std::abs(v) <= kSnap) return "0";
    if (std::abs(v - size) <= kSnap) return name;
    if (!fromFar) return number(v);
    const double d = size - v;
    return std::string(name) + (d >= 0 ? " - " + number(d) : " + " + number(-d));
}
std::string xExpr(double x, double L, bool fromFar) {
    return coordinate(x, L, furniture::contour_param::kLength, fromFar);
}
std::string yExpr(double y, double W, bool fromFar) {
    return coordinate(y, W, furniture::contour_param::kWidth, fromFar);
}
std::string xNear(double x, double L) { return xExpr(x, L, x > L / 2 + kSnap); }
std::string yNear(double y, double W) { return yExpr(y, W, y > W / 2 + kSnap); }

/// The box side a straight segment lies on.
std::optional<EdgeSide> boxSide(Vec2 a, Vec2 b, double L, double W) {
    const auto on = [](double u, double v, double t) { return std::abs(u - t) <= kTol && std::abs(v - t) <= kTol; };
    if (on(a.y, b.y, 0)) return EdgeSide::L1;
    if (on(a.y, b.y, W)) return EdgeSide::L2;
    if (on(a.x, b.x, 0)) return EdgeSide::W1;
    if (on(a.x, b.x, L)) return EdgeSide::W2;
    return std::nullopt;
}

/// Vertex specs aligned with the vertices of the panel's generated outline: the stored ones of a
/// Custom outline, otherwise written from the outline (bands kept through bandFrom).
std::vector<ContourVertexSpec> vertexSpecs(const Panel& panel) {
    const auto& spec = panel.item->panel.contour;
    if (spec && spec->kind == ContourKind::Custom) return spec->vertices;
    const Contour c = outlineOf(panel.part);
    const std::size_t n = c.size();
    std::vector<ContourVertexSpec> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 p = c.vertices[i].point;
        out[i] = {xNear(p.x, panel.L), yNear(p.y, panel.W), c.vertices[i].bulge, std::nullopt};
        std::optional<domain::EdgeBandId> band;
        if (panel.part.shape && i < panel.part.shape->outerEdges.size()) band = panel.part.shape->outerEdges[i];
        const bool sideSegment =
            c.vertices[i].bulge == 0.0 && boxSide(p, c.vertices[(i + 1) % n].point, panel.L, panel.W).has_value();
        if (!band || sideSegment) continue;
        // An arc: the replaced edge of an ArcEdge, or the side whose band a corner arc took.
        if (spec && spec->kind == ContourKind::ArcEdge) {
            out[i].bandFrom = spec->arcEdge;
            continue;
        }
        for (const EdgeSide side : {EdgeSide::L1, EdgeSide::L2, EdgeSide::W1, EdgeSide::W2})
            if (panel.item->panel.edges[static_cast<std::size_t>(side)] == band) {
                out[i].bandFrom = side;
                break;
            }
    }
    if (spec && spec->kind == ContourKind::ArcEdge && spec->arcDirection == furniture::ArcDirection::Convex) {
        // The apex of a convex arc must stay on the box side: its ends follow the chord length.
        for (std::size_t i = 0; i < n; ++i) {
            const double b = c.vertices[i].bulge;
            if (b == 0.0) continue;
            const std::size_t j = (i + 1) % n;
            const std::string k = " * " + factor(std::abs(b) / 2);
            const std::string L = furniture::contour_param::kLength, W = furniture::contour_param::kWidth;
            const bool horizontal = spec->arcEdge == EdgeSide::L1 || spec->arcEdge == EdgeSide::L2;
            for (const std::size_t v : {i, j}) {
                if (horizontal) out[v].y = spec->arcEdge == EdgeSide::L1 ? L + k : W + " - " + L + k;
                else out[v].x = spec->arcEdge == EdgeSide::W1 ? W + k : L + " - " + W + k;
            }
        }
    }
    return out;
}

/// Checks the new contour with the engine (outline, openings, machining) and makes the command.
core::Result<project::Command> finish(const project::Project& project, const Panel& panel,
                                      std::optional<ContourSpec> spec) {
    if (spec && spec->kind == ContourKind::Rectangle && spec->cutouts.empty()) spec.reset();
    project::PanelItem updated = *panel.item;
    updated.panel.contour = std::move(spec);
    auto generated = furniture::generatePanel(updated.panel, project.libraries);
    if (!generated) return generated.error();
    domain::Part part = std::move(generated.value().part);
    if (auto user = project::applyPanelUserData(updated, part); !user) return user.error();
    // Machining errors the change would add are refused with the engine's own message.
    const auto errors = [](const domain::Part& p) {
        core::Diagnostics out = furniture::checkOperationsInsideOutline(p);
        for (auto& d : machining::validateOperations(p))
            if (d.severity == core::Severity::Error) out.push_back(std::move(d));
        return out;
    };
    std::set<std::string> before;
    for (const auto& d : errors(panel.part)) before.insert(d.message);
    for (const auto& d : errors(part))
        if (!before.count(d.message)) return refuse(q(d.message), panel.itemId);
    return project::commands::setPanel(panel.itemId, std::move(updated.panel));
}

ContourSpec currentSpec(const Panel& panel) { return panel.item->panel.contour.value_or(ContourSpec{}); }

ContourSpec customSpec(const Panel& panel, std::vector<ContourVertexSpec> vertices) {
    ContourSpec spec;
    spec.kind = ContourKind::Custom;
    spec.cutouts = currentSpec(panel).cutouts;
    spec.vertices = std::move(vertices);
    return spec;
}

// --- corners -------------------------------------------------------------------------------------

struct Corner {
    Viewed viewed;
    Contour outline;
    std::size_t i = 0, prev = 0, next = 0;
    Vec2 v, toPrev, toNext; ///< Unit directions from the corner along its sides.
    double lenPrev = 0, lenNext = 0;
    double angle = 0;    ///< Between the two sides, radians, (0, pi).
    bool convex = true;
};

core::Result<Corner> cornerOf(const project::Project& project, const project::Resolved& resolved, ProjectionView view,
                              const ShapeCorner& corner) {
    auto viewed = viewedPanel(project, resolved, view, corner.itemId);
    if (!viewed) return viewed.error();
    Corner c{std::move(viewed.value()), {}, {}, {}, {}, {}, {}, {}, 0, 0, 0, true};
    const QString name = c.viewed.panel.name;
    c.outline = outlineOf(c.viewed.panel.part);
    const std::size_t n = c.outline.size();
    if (corner.vertex >= n)
        return refuse(ProjectionShapeText::tr("“%1” has no corner %2.").arg(name).arg(corner.vertex + 1), corner.itemId);
    c.i = corner.vertex;
    c.prev = (c.i + n - 1) % n;
    c.next = (c.i + 1) % n;
    if (c.outline.vertices[c.i].bulge != 0.0 || c.outline.vertices[c.prev].bulge != 0.0)
        return refuse(ProjectionShapeText::tr("This corner of “%1” touches an arc; only a corner between two straight "
                                              "sides can be rounded or chamfered.")
                          .arg(name),
                      corner.itemId);
    if (collinearVertex(c.outline, c.i))
        return refuse(ProjectionShapeText::tr("This point of “%1” lies on a straight side; it is not a corner.").arg(name),
                      corner.itemId);
    c.v = c.outline.vertices[c.i].point;
    const Vec2 a = c.outline.vertices[c.prev].point - c.v, b = c.outline.vertices[c.next].point - c.v;
    c.lenPrev = geometry::length(a);
    c.lenNext = geometry::length(b);
    c.toPrev = unitOf(a);
    c.toNext = unitOf(b);
    c.angle = std::acos(std::clamp(geometry::dot(c.toPrev, c.toNext), -1.0, 1.0));
    c.convex = cross(c.toPrev * -1.0, c.toNext) > 0;
    return c;
}

/// Replaces the corner with the segment from `tPrev` along the incoming side to `tNext` along the
/// outgoing one (arc when bulge != 0).
core::Result<project::Command> cutCorner(const project::Project& project, const Corner& c, double tPrev, double tNext,
                                         double bulge) {
    const Panel& panel = c.viewed.panel;
    std::vector<ContourVertexSpec> specs = vertexSpecs(panel);
    const std::size_t n = specs.size();
    const auto side = [&](std::size_t s) -> std::optional<EdgeSide> {
        if (specs[s].bandFrom) return specs[s].bandFrom;
        return boxSide(c.outline.vertices[s].point, c.outline.vertices[(s + 1) % n].point, panel.L, panel.W);
    };
    // Band of the new segment: an adjacent banded side, L1 / L2 first.
    std::optional<EdgeSide> band;
    const auto banded = [&](std::optional<EdgeSide> s) {
        return s && panel.item->panel.edges[static_cast<std::size_t>(*s)].has_value();
    };
    const auto isL = [](std::optional<EdgeSide> s) { return s == EdgeSide::L1 || s == EdgeSide::L2; };
    const auto sa = side(c.prev), sb = side(c.i);
    if (banded(sa) && (isL(sa) || !(banded(sb) && isL(sb)))) band = sa;
    else if (banded(sb)) band = sb;

    const auto point = [&](Vec2 dir, double t, std::size_t along) {
        const Vec2 p = c.v + dir * t;
        ContourVertexSpec v{xNear(p.x, panel.L), yNear(p.y, panel.W), 0.0, std::nullopt};
        // On a side parallel to an axis keep that side's own expression.
        const Vec2 other = c.outline.vertices[along].point;
        if (std::abs(other.x - c.v.x) <= kTol) v.x = specs[c.i].x;
        if (std::abs(other.y - c.v.y) <= kTol) v.y = specs[c.i].y;
        return v;
    };
    ContourVertexSpec a = point(c.toPrev, tPrev, c.prev);
    a.bulge = bulge;
    a.bandFrom = band;
    ContourVertexSpec b = point(c.toNext, tNext, c.next);
    b.bandFrom = specs[c.i].bandFrom;

    // A cut that uses a whole side ends on the neighbouring vertex, which then goes.
    const bool usesPrev = c.lenPrev - tPrev <= kSnap, usesNext = c.lenNext - tNext <= kSnap;
    if (usesNext) {
        b.bandFrom = specs[c.next].bandFrom;
        b.bulge = specs[c.next].bulge;
    }
    std::vector<ContourVertexSpec> out;
    for (std::size_t k = 0; k < n; ++k) {
        if (k == c.i) {
            out.push_back(a);
            out.push_back(b);
        } else if (!(usesPrev && k == c.prev) && !(usesNext && k == c.next)) {
            out.push_back(specs[k]);
        }
    }
    return finish(project, panel, customSpec(panel, std::move(out)));
}

// --- notch ---------------------------------------------------------------------------------------

struct Piece {
    Vec2 a, b;
    ContourVertexSpec spec; ///< Start vertex and the segment's bulge / band.
    bool fresh = false;     ///< Made or trimmed by the notch.
    bool wall = false;      ///< Runs along the notch rectangle.
};

bool strictlyInside(const Rect2& r, Vec2 p, double margin) {
    return p.x > r.min.x + margin && p.x < r.max.x - margin && p.y > r.min.y + margin && p.y < r.max.y - margin;
}

geometry::PointLocation where(const Contour& c, Vec2 p) { return geometry::locatePoint(c, p, 1e-7); }

/// True when an arc segment passes through the interior of `r`.
bool arcEnters(const Contour& outline, std::size_t i, const Rect2& r) {
    const auto seg = geometry::segmentInfo(outline, i);
    if (strictlyInside(r, seg.start, kSnap) || strictlyInside(r, seg.end, kSnap)) return true;
    const Rect2 in{{r.min.x + kSnap, r.min.y + kSnap}, {r.max.x - kSnap, r.max.y - kSnap}};
    const Vec2 corners[4] = {in.min, {in.max.x, in.min.y}, in.max, {in.min.x, in.max.y}};
    Contour box;
    for (const Vec2& p : corners) box.vertices.push_back({p, 0.0});
    for (std::size_t k = 0; k < 4; ++k)
        if (geometry::intersectContourSegments(seg, geometry::segmentInfo(box, k)).kind !=
            geometry::CurveIntersectionKind::None)
            return true;
    return false;
}

/// `outline` minus the rectangle `r` as the pieces of its boundary (unordered).
core::Result<std::vector<Piece>> subtract(const Panel& panel, const Contour& outline,
                                          const std::vector<ContourVertexSpec>& specs, const Rect2& r,
                                          bool farX, bool farY) {
    const std::size_t n = outline.size();
    std::vector<Piece> pieces;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 a = outline.vertices[i].point, b = outline.vertices[(i + 1) % n].point;
        if (outline.vertices[i].bulge != 0.0) {
            if (arcEnters(outline, i, r))
                return refuse(ProjectionShapeText::tr("The notch would cut a rounded or curved part of “%1”; keep "
                                                      "the rectangle clear of arcs.")
                                  .arg(panel.name),
                              panel.itemId);
            pieces.push_back({a, b, specs[i], false});
            continue;
        }
        const Vec2 d = b - a;
        std::vector<double> cuts{0.0, 1.0};
        for (const double x : {r.min.x, r.max.x})
            if (std::abs(d.x) > kTol) cuts.push_back((x - a.x) / d.x);
        for (const double y : {r.min.y, r.max.y})
            if (std::abs(d.y) > kTol) cuts.push_back((y - a.y) / d.y);
        std::sort(cuts.begin(), cuts.end());
        const double length = geometry::length(d);
        const Vec2 left{-d.y / length, d.x / length}; // material side of a counter-clockwise outline
        double from = 0.0;
        for (const double t : cuts) {
            if (t <= from + kTol / length || t > 1.0 + kTol / length) continue;
            const Vec2 p = a + d * from, e = a + d * std::min(t, 1.0);
            const Vec2 mid = (p + e) * 0.5;
            if (!strictlyInside(r, mid + left * kProbe, 0.0)) {
                Piece piece{p, e, specs[i], from > 0.0 || t < 1.0 - kTol};
                if (from > 0.0) {
                    piece.spec.x = std::abs(d.x) <= kTol ? specs[i].x : xExpr(p.x, panel.L, farX);
                    piece.spec.y = std::abs(d.y) <= kTol ? specs[i].y : yExpr(p.y, panel.W, farY);
                }
                pieces.push_back(std::move(piece));
            }
            from = t;
        }
    }
    // The new walls: the rectangle clockwise, where there is material on both sides.
    const Vec2 corners[4] = {r.min, {r.min.x, r.max.y}, r.max, {r.max.x, r.min.y}};
    for (std::size_t k = 0; k < 4; ++k) {
        const Vec2 a = corners[k], d = corners[(k + 1) % 4] - a;
        const double length = geometry::length(d);
        const Vec2 dir = d * (1.0 / length), left{-dir.y, dir.x};
        std::vector<double> cuts{0.0, length};
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 p = outline.vertices[i].point, e = outline.vertices[(i + 1) % n].point - p;
            if (std::abs(cross(dir, p - a)) <= kTol) cuts.push_back(geometry::dot(p - a, dir));
            const double den = cross(dir, e);
            if (outline.vertices[i].bulge == 0.0 && std::abs(den) > 1e-9) {
                const double u = cross(p - a, dir) / den; // along the outline segment
                if (u >= -1e-9 && u <= 1.0 + 1e-9) cuts.push_back(cross(p - a, e) / den);
            }
        }
        std::sort(cuts.begin(), cuts.end());
        double from = 0.0;
        for (const double t : cuts) {
            if (t <= from + kTol || t > length + kTol) continue;
            const Vec2 p = a + dir * from, e = a + dir * std::min(t, length), mid = (p + e) * 0.5;
            if (where(outline, mid + left * kProbe) == geometry::PointLocation::Inside &&
                where(outline, mid - left * kProbe) == geometry::PointLocation::Inside) {
                Piece piece{p, e, {xExpr(p.x, panel.L, farX), yExpr(p.y, panel.W, farY), 0.0, std::nullopt}, true, true};
                // A wall starting on the outline takes the expression of an axis-parallel side there.
                for (std::size_t i = 0; i < n; ++i) {
                    const Vec2 s = outline.vertices[i].point, f = outline.vertices[(i + 1) % n].point;
                    if (outline.vertices[i].bulge != 0.0) continue;
                    if (std::abs(s.y - f.y) <= kTol && std::abs(p.y - s.y) <= kTol) piece.spec.y = specs[i].y;
                    if (std::abs(s.x - f.x) <= kTol && std::abs(p.x - s.x) <= kTol) piece.spec.x = specs[i].x;
                }
                pieces.push_back(std::move(piece));
            }
            from = t;
        }
    }
    return pieces;
}

// --- openings ------------------------------------------------------------------------------------

bool touches(const Contour& a, const Contour& b) {
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t k = 0; k < b.size(); ++k)
            if (geometry::intersectContourSegments(geometry::segmentInfo(a, i), geometry::segmentInfo(b, k)).kind !=
                geometry::CurveIntersectionKind::None)
                return true;
    return false;
}

/// `opening` lies strictly inside the outline and apart from the panel's openings except `self`.
core::Result<void> checkOpening(const Panel& panel, const Contour& opening, std::optional<std::size_t> self) {
    const Contour outline = outlineOf(panel.part);
    const bool inside = std::all_of(opening.vertices.begin(), opening.vertices.end(), [&](const auto& v) {
        return where(outline, v.point) == geometry::PointLocation::Inside;
    });
    const Rect2 box = geometry::bounds(opening);
    const QString size = QStringLiteral("%1 × %2").arg(mm(box.width()), mm(box.height()));
    if (!inside || touches(opening, outline))
        return refuse(ProjectionShapeText::tr("There the %1 mm opening would reach the edge of “%2” (%3 × %4 mm); an "
                                              "opening must lie completely inside the panel.")
                          .arg(size, panel.name, mm(panel.L), mm(panel.W)),
                      panel.itemId);
    if (!panel.part.shape) return {};
    const auto& others = panel.part.shape->cutouts;
    for (std::size_t k = 0; k < others.size(); ++k) {
        if (k == self) continue;
        if (touches(opening, others[k]) ||
            where(others[k], opening.vertices.front().point) != geometry::PointLocation::Outside ||
            where(opening, others[k].vertices.front().point) != geometry::PointLocation::Outside)
            return refuse(ProjectionShapeText::tr("There the %1 mm opening would overlap or touch opening %2 of “%3”.")
                              .arg(size)
                              .arg(k + 1)
                              .arg(panel.name),
                          panel.itemId);
    }
    return {};
}

struct Opening {
    Viewed viewed;
    ContourSpec spec;
    std::size_t index = 0;
    Contour contour; ///< As generated, part frame.
    Rect2 box;
    furniture::CutoutSpec& cut() { return spec.cutouts[index]; }
};

core::Result<Opening> openingOf(const project::Project& project, const project::Resolved& resolved, ProjectionView view,
                                const ShapeCutout& cutout) {
    auto viewed = viewedPanel(project, resolved, view, cutout.itemId);
    if (!viewed) return viewed.error();
    Opening o{std::move(viewed.value()), {}, cutout.index, {}, {}};
    const Panel& panel = o.viewed.panel;
    o.spec = currentSpec(panel);
    if (cutout.index >= o.spec.cutouts.size() || !panel.part.shape || cutout.index >= panel.part.shape->cutouts.size())
        return refuse(ProjectionShapeText::tr("“%1” has no opening %2.").arg(panel.name).arg(cutout.index + 1),
                      cutout.itemId);
    o.contour = panel.part.shape->cutouts[cutout.index];
    o.box = geometry::bounds(o.contour);
    return o;
}

/// Writes the position of `cut` with the rectangle `box`; an unchanged coordinate keeps its text.
void place(const Panel& panel, furniture::CutoutSpec& cut, const Rect2& box, bool x, bool y) {
    const Vec2 c = box.center();
    const bool circle = cut.kind == furniture::CutoutKind::Circle;
    if (x) cut.x = circle ? xNear(c.x, panel.L) : xExpr(box.min.x, panel.L, c.x > panel.L / 2 + kSnap);
    if (y) cut.y = circle ? yNear(c.y, panel.W) : yExpr(box.min.y, panel.W, c.y > panel.W / 2 + kSnap);
}

/// View translation -> part frame, rounded like the numbers that are written.
Vec2 partDelta(const Frame& f, Vec2 delta) { return {rounded(geometry::dot(delta, f.ex)), rounded(geometry::dot(delta, f.ey))}; }

core::Result<void> checkDelta(const QString& name, const std::string& itemId, Vec2 d) {
    if (!std::isfinite(d.x) || !std::isfinite(d.y))
        return refuse(ProjectionShapeText::tr("The shift of the opening in “%1” is not a number.").arg(name), itemId);
    return {};
}

/// A second opening `d` away from `o`.
core::Result<CutoutPlan> addShifted(const project::Project& project, Opening& o, Vec2 d) {
    const Panel& panel = o.viewed.panel;
    if (auto r = checkOpening(panel, geometry::translated(o.contour, d), std::nullopt); !r) return r.error();
    furniture::CutoutSpec cut = o.cut();
    place(panel, cut, {o.box.min + d, o.box.max + d}, d.x != 0, d.y != 0);
    o.spec.cutouts.push_back(std::move(cut));
    const std::size_t index = o.spec.cutouts.size() - 1;
    auto command = finish(project, panel, std::move(o.spec));
    if (!command) return command.error();
    return CutoutPlan{std::move(command.value()), index};
}

/// The form of a generated opening and the corner radius of a rectangle.
std::pair<CutoutForm, double> formOf(const Contour& c) {
    const Rect2 box = geometry::bounds(c);
    const Vec2 m = box.center();
    const double r = box.width() / 2;
    const bool arcs = std::all_of(c.vertices.begin(), c.vertices.end(), [](const auto& v) { return v.bulge > 0; });
    if (arcs && std::abs(box.width() - box.height()) <= kSnap &&
        std::all_of(c.vertices.begin(), c.vertices.end(),
                    [&](const auto& v) { return std::abs(geometry::length(v.point - m) - r) <= kSnap; }))
        return {CutoutForm::Circle, 0.0};
    // A rounded rectangle has exactly the area of its box less the four corners.
    double radius = 0;
    for (std::size_t i = 0; i < c.size(); ++i)
        if (c.vertices[i].bulge != 0.0) radius = std::max(radius, std::abs(geometry::segmentInfo(c, i).radius));
    const double area = box.area() - (4 - core::kPi) * radius * radius;
    for (const auto& v : c.vertices) {
        const bool onX = std::abs(v.point.x - box.min.x) <= kSnap || std::abs(v.point.x - box.max.x) <= kSnap;
        const bool onY = std::abs(v.point.y - box.min.y) <= kSnap || std::abs(v.point.y - box.max.y) <= kSnap;
        if (!onX && !onY) return {CutoutForm::Other, 0.0};
    }
    if (std::abs(std::abs(geometry::signedArea(c)) - area) > 1e-3 * std::max(1.0, r)) return {CutoutForm::Other, 0.0};
    return {CutoutForm::Rectangle, radius};
}

} // namespace

std::optional<ShapeCorner> cornerAt(const project::Resolved& resolved, const Projection& projection, Vec2 viewPoint,
                                    double tolerance) {
    std::optional<ShapeCorner> best;
    double bestDistance = tolerance;
    for (const auto& p : projection.parts) { // far to near: a nearer panel wins a tie
        geometry::Transform world;
        const domain::Part* part = shapeablePart(resolved, p, world);
        if (!part) continue;
        const auto frame = frameOf(projection.view, world);
        if (!frame) continue;
        const Contour outline = outlineOf(*part);
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (collinearVertex(outline, i)) continue;
            const Vec2 v = frame->toViewPoint(outline.vertices[i].point);
            const double d = geometry::length(v - viewPoint);
            if (d <= bestDistance + kTol) {
                bestDistance = std::min(d, bestDistance);
                best = ShapeCorner{p.itemId, i, v};
            }
        }
    }
    return best;
}

core::Result<project::Command> roundCornerCommand(const project::Project& project, const project::Resolved& resolved,
                                                  ProjectionView view, const ShapeCorner& corner, double radius) {
    auto found = cornerOf(project, resolved, view, corner);
    if (!found) return found.error();
    const Corner& c = found.value();
    const Panel& panel = c.viewed.panel;
    if (!std::isfinite(radius) || !(radius > kSnap))
        return refuse(ProjectionShapeText::tr("The radius must be greater than 0 mm (given %1 mm).").arg(mm(radius)),
                      panel.itemId);
    const double maximum = std::min(c.lenPrev, c.lenNext) * std::tan(c.angle / 2);
    if (radius > maximum + kTol)
        return refuse(ProjectionShapeText::tr("A radius of %1 mm does not fit this corner of “%2”: the maximum is %3 mm.")
                          .arg(mm(radius), panel.name, mm(maximum)),
                      panel.itemId);
    // A sharp corner of the rectangle stays a RoundedCorners outline.
    ContourSpec spec = currentSpec(panel);
    if (spec.kind == ContourKind::Rectangle || spec.kind == ContourKind::RoundedCorners) {
        const Vec2 box[4] = {{0, 0}, {panel.L, 0}, {panel.L, panel.W}, {0, panel.W}};
        for (std::size_t k = 0; k < 4; ++k)
            if (geometry::length(c.v - box[k]) <= kTol) {
                if (spec.kind == ContourKind::Rectangle) spec.radii = {};
                spec.kind = ContourKind::RoundedCorners;
                spec.radii[k] = number(radius);
                return finish(project, panel, std::move(spec));
            }
    }
    const double t = std::min(radius / std::tan(c.angle / 2), std::min(c.lenPrev, c.lenNext));
    const double bulge = std::tan((core::kPi - c.angle) / 4) * (c.convex ? 1.0 : -1.0);
    return cutCorner(project, c, t, t, bulge);
}

core::Result<project::Command> chamferCornerCommand(const project::Project& project, const project::Resolved& resolved,
                                                    ProjectionView view, const ShapeCorner& corner, double distanceA,
                                                    double distanceB) {
    auto found = cornerOf(project, resolved, view, corner);
    if (!found) return found.error();
    const Corner& c = found.value();
    const Panel& panel = c.viewed.panel;
    for (const double d : {distanceA, distanceB})
        if (!std::isfinite(d) || !(d > kSnap))
            return refuse(ProjectionShapeText::tr("A chamfer distance must be greater than 0 mm (given %1 mm).").arg(mm(d)),
                          panel.itemId);
    const auto horizontal = [&](Vec2 dir) {
        return std::abs(c.viewed.frame.ex.x * dir.x + c.viewed.frame.ey.x * dir.y);
    };
    const bool aIsPrev = horizontal(c.toPrev) >= horizontal(c.toNext) - 1e-9;
    const double tPrev = aIsPrev ? distanceA : distanceB, tNext = aIsPrev ? distanceB : distanceA;
    const std::pair<double, double> sides[2] = {{tPrev, c.lenPrev}, {tNext, c.lenNext}};
    for (const auto& [t, length] : sides)
        if (t > length + kTol)
            return refuse(ProjectionShapeText::tr("A chamfer of %1 mm does not fit this corner of “%2”: the maximum "
                                                  "along that side is %3 mm.")
                              .arg(mm(t), panel.name, mm(length)),
                          panel.itemId);
    return cutCorner(project, c, std::min(tPrev, c.lenPrev), std::min(tNext, c.lenNext), 0.0);
}

core::Result<project::Command> notchCommand(const project::Project& project, const project::Resolved& resolved,
                                            ProjectionView view, const std::string& itemId, const Rect2& viewRect) {
    auto found = viewedPanel(project, resolved, view, itemId);
    if (!found) return found.error();
    const Panel& panel = found.value().panel;
    const Contour outline = outlineOf(panel.part);
    Rect2 r = found.value().frame.toPart(viewRect);
    const double L = panel.L, W = panel.W;
    // Sides close to the outline's coordinates are put exactly on them.
    const auto snapped = [&](double v, bool x) {
        for (const auto& vertex : outline.vertices) {
            const double o = x ? vertex.point.x : vertex.point.y;
            if (std::abs(v - o) <= kSnap) return o;
        }
        return rounded(v);
    };
    r = {{snapped(r.min.x, true), snapped(r.min.y, false)}, {snapped(r.max.x, true), snapped(r.max.y, false)}};
    const double overlapX = std::min(r.max.x, L) - std::max(r.min.x, 0.0);
    const double overlapY = std::min(r.max.y, W) - std::max(r.min.y, 0.0);
    const QString size = QStringLiteral("%1 × %2").arg(mm(r.max.x - r.min.x), mm(r.max.y - r.min.y));
    if (!(overlapX >= kMinSize) || !(overlapY >= kMinSize))
        return refuse(ProjectionShapeText::tr("The %1 mm rectangle does not overlap “%2”.").arg(size, panel.name), itemId);
    // Sides at or beyond the box are moved well outside, so no new wall runs along a side.
    const double margin = L + W;
    const bool lowX = r.min.x <= kSnap, highX = r.max.x >= L - kSnap, lowY = r.min.y <= kSnap,
               highY = r.max.y >= W - kSnap;
    // A notch keeps its size and its distance to the side it opens from, else to the nearest one.
    const bool farX = lowX != highX ? highX : (r.min.x + r.max.x) / 2 > L / 2 + kSnap;
    const bool farY = lowY != highY ? highY : (r.min.y + r.max.y) / 2 > W / 2 + kSnap;
    if (lowX) r.min.x = -margin;
    if (highX) r.max.x = L + margin;
    if (lowY) r.min.y = -margin;
    if (highY) r.max.y = W + margin;

    const std::vector<ContourVertexSpec> specs = vertexSpecs(panel);
    auto pieces = subtract(panel, outline, specs, r, farX, farY);
    if (!pieces) return pieces.error();
    std::vector<Piece>& all = pieces.value();

    bool anyNew = false;
    double walls = 0;
    for (const auto& p : all) {
        anyNew = anyNew || p.fresh;
        if (p.wall) walls += geometry::length(p.b - p.a);
    }
    if (!anyNew && all.size() >= outline.size())
        return refuse(ProjectionShapeText::tr("The %1 mm rectangle removes nothing from “%2”.").arg(size, panel.name),
                      itemId);
    if (all.empty())
        return refuse(ProjectionShapeText::tr("The %1 mm rectangle would remove the whole of “%2”.").arg(size, panel.name),
                      itemId);

    // Chain the pieces into one loop.
    std::vector<bool> used(all.size(), false);
    std::vector<Piece> loop{all.front()};
    used[0] = true;
    while (geometry::length(loop.back().b - loop.front().a) > kSnap) {
        std::size_t next = all.size(), count = 0;
        for (std::size_t k = 0; k < all.size(); ++k)
            if (!used[k] && geometry::length(all[k].a - loop.back().b) <= kSnap) {
                next = k;
                ++count;
            }
        if (count != 1)
            return refuse(ProjectionShapeText::tr("The notch would split “%1” or leave it holding by a point.")
                              .arg(panel.name),
                          itemId);
        used[next] = true;
        loop.push_back(all[next]);
    }
    if (loop.size() != all.size()) {
        // All four walls whole: the rectangle lies in the material without reaching the outline.
        const bool inside = !lowX && !highX && !lowY && !highY &&
                            std::abs(walls - 2 * (r.max.x - r.min.x + r.max.y - r.min.y)) <= kSnap;
        if (inside)
            return refuse(ProjectionShapeText::tr("The %1 mm rectangle lies inside “%2”; a notch must reach its edge. "
                                                  "Use an opening instead.")
                              .arg(size, panel.name),
                          itemId);
        return refuse(ProjectionShapeText::tr("The notch would split “%1” into separate pieces.").arg(panel.name), itemId);
    }
    // Drop vertices left in the middle of a straight run.
    for (std::size_t i = 0; i < loop.size() && loop.size() > 3;) {
        Piece& prev = loop[(i + loop.size() - 1) % loop.size()];
        const Piece& cur = loop[i];
        const Vec2 a = unitOf(prev.b - prev.a), b = unitOf(cur.b - cur.a);
        if (prev.spec.bulge == 0.0 && cur.spec.bulge == 0.0 && (prev.fresh || cur.fresh) &&
            prev.spec.bandFrom == cur.spec.bandFrom && std::abs(cross(a, b)) < 1e-9 && geometry::dot(a, b) > 0) {
            prev.b = cur.b;
            prev.fresh = true;
            loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    Contour result;
    for (const auto& p : loop) result.vertices.push_back({p.a, p.spec.bulge});
    const Rect2 box = geometry::bounds(result);
    if (std::abs(box.min.x) > kSnap || std::abs(box.min.y) > kSnap || std::abs(box.max.x - L) > kSnap ||
        std::abs(box.max.y - W) > kSnap)
        return refuse(ProjectionShapeText::tr("The notch would take off a whole side of “%1” and make it smaller than "
                                              "%2 × %3 mm; change its size instead.")
                          .arg(panel.name, mm(L), mm(W)),
                      itemId);
    std::vector<ContourVertexSpec> vertices;
    for (auto& p : loop) vertices.push_back(std::move(p.spec));
    return finish(project, panel, customSpec(panel, std::move(vertices)));
}

core::Result<project::Command> cutoutRectCommand(const project::Project& project, const project::Resolved& resolved,
                                                 ProjectionView view, const std::string& itemId, const Rect2& viewRect,
                                                 double cornerRadius) {
    auto found = viewedPanel(project, resolved, view, itemId);
    if (!found) return found.error();
    const Panel& panel = found.value().panel;
    const Rect2 r = found.value().frame.toPart(viewRect);
    const double length = rounded(r.max.x - r.min.x), width = rounded(r.max.y - r.min.y);
    if (!(length > kSnap) || !(width > kSnap))
        return refuse(ProjectionShapeText::tr("An opening in “%1” needs a size greater than 0 mm (%2 × %3 mm).")
                          .arg(panel.name, mm(length), mm(width)),
                      itemId);
    if (!std::isfinite(cornerRadius) || cornerRadius < 0)
        return refuse(ProjectionShapeText::tr("The corner radius must not be negative (given %1 mm).").arg(mm(cornerRadius)),
                      itemId);
    // Anchored by its centre, so that the size stays when the panel is resized.
    const bool farX = (r.min.x + r.max.x) / 2 > panel.L / 2 + kSnap;
    const bool farY = (r.min.y + r.max.y) / 2 > panel.W / 2 + kSnap;
    furniture::CutoutSpec cut;
    cut.kind = furniture::CutoutKind::Rectangle;
    cut.x = xExpr(r.min.x, panel.L, farX);
    cut.y = yExpr(r.min.y, panel.W, farY);
    cut.length = number(length);
    cut.width = number(width);
    if (cornerRadius > 0) cut.radius = number(cornerRadius);
    ContourSpec spec = currentSpec(panel);
    spec.cutouts.push_back(std::move(cut));
    return finish(project, panel, std::move(spec));
}

core::Result<project::Command> cutoutCircleCommand(const project::Project& project, const project::Resolved& resolved,
                                                   ProjectionView view, const std::string& itemId, Vec2 viewCentre,
                                                   double radius) {
    auto found = viewedPanel(project, resolved, view, itemId);
    if (!found) return found.error();
    const Panel& panel = found.value().panel;
    if (!std::isfinite(radius) || !(radius > kSnap))
        return refuse(ProjectionShapeText::tr("The radius must be greater than 0 mm (given %1 mm).").arg(mm(radius)),
                      itemId);
    const Vec2 p = found.value().frame.toPart(viewCentre);
    furniture::CutoutSpec cut;
    cut.kind = furniture::CutoutKind::Circle;
    cut.x = xNear(p.x, panel.L);
    cut.y = yNear(p.y, panel.W);
    cut.radius = number(radius);
    ContourSpec spec = currentSpec(panel);
    spec.cutouts.push_back(std::move(cut));
    return finish(project, panel, std::move(spec));
}

std::optional<ShapeCutout> cutoutAt(const project::Resolved& resolved, const Projection& projection, Vec2 viewPoint,
                                    double tolerance) {
    for (auto it = projection.parts.rbegin(); it != projection.parts.rend(); ++it) {
        geometry::Transform world;
        const domain::Part* part = shapeablePart(resolved, *it, world);
        if (!part || !part->shape) continue;
        const auto frame = frameOf(projection.view, world);
        if (!frame) continue;
        const Vec2 p = frame->toPart(viewPoint);
        for (std::size_t k = 0; k < part->shape->cutouts.size(); ++k) {
            const Contour& c = part->shape->cutouts[k];
            bool hit = geometry::locatePoint(c, p) != geometry::PointLocation::Outside;
            for (std::size_t i = 0; !hit && i < c.size(); ++i)
                hit = geometry::distancePointContourSegment(p, geometry::segmentInfo(c, i)) <= tolerance;
            if (hit) return ShapeCutout{it->itemId, k};
        }
    }
    return std::nullopt;
}

core::Result<CutoutOffsets> cutoutOffsets(const project::Project& project, const project::Resolved& resolved,
                                          ProjectionView view, const std::string& partId, std::size_t index) {
    for (const auto& a : resolved.model.assemblies) {
        const domain::Part* part = a.findPart(domain::PartId(partId));
        if (!part) continue;
        const auto frame = part->bend ? std::nullopt : frameOf(view, a.placement * part->placement);
        if (!frame || !part->shape || index >= part->shape->cutouts.size()) break;
        const Contour& c = part->shape->cutouts[index];
        CutoutOffsets out;
        std::tie(out.form, out.cornerRadius) = formOf(c);
        // A free panel knows what was drawn (a square with full corners is no circle).
        const project::Item* item = project.findItem(a.id.str());
        if (item && item->panel() && item->panel()->panel.contour && index < item->panel()->panel.contour->cutouts.size()) {
            const bool circle = item->panel()->panel.contour->cutouts[index].kind == furniture::CutoutKind::Circle;
            if (!circle && out.form == CutoutForm::Circle) out.cornerRadius = geometry::bounds(c).width() / 2;
            out.form = circle ? CutoutForm::Circle : CutoutForm::Rectangle;
        }
        const auto seen = [&](const Rect2& r) {
            return Rect2::fromCorners(frame->toViewPoint(r.min), frame->toViewPoint(r.max));
        };
        out.rect = seen(geometry::bounds(c));
        const Rect2 panel = seen({{0, 0}, {part->length, part->width}});
        const Vec2 m = out.rect.center();
        const bool centre = out.form == CutoutForm::Circle;
        const auto put = [&](ViewSide side, double edge, double own) {
            const auto i = static_cast<std::size_t>(side);
            const double from = centre ? (isVertical(side) ? m.x : m.y) : own;
            out.distance[i] = outwardSign(side) * (edge - from);
            out.from[i] = isVertical(side) ? Vec2{from, m.y} : Vec2{m.x, from};
        };
        put(ViewSide::Left, panel.min.x, out.rect.min.x);
        put(ViewSide::Right, panel.max.x, out.rect.max.x);
        put(ViewSide::Bottom, panel.min.y, out.rect.min.y);
        put(ViewSide::Top, panel.max.y, out.rect.max.y);
        return out;
    }
    return core::makeError(core::ErrorCode::NotFound, "The opening is not seen face-on in this view.", partId);
}

core::Result<project::Command> moveCutoutCommand(const project::Project& project, const project::Resolved& resolved,
                                                 ProjectionView view, const ShapeCutout& cutout, Vec2 delta) {
    auto found = openingOf(project, resolved, view, cutout);
    if (!found) return found.error();
    Opening& o = found.value();
    const Panel& panel = o.viewed.panel;
    if (auto r = checkDelta(panel.name, cutout.itemId, delta); !r) return r.error();
    const Vec2 d = partDelta(o.viewed.frame, delta);
    if (d.x == 0 && d.y == 0)
        return refuse(ProjectionShapeText::tr("The opening of “%1” is already there.").arg(panel.name), cutout.itemId);
    if (auto r = checkOpening(panel, geometry::translated(o.contour, d), o.index); !r) return r.error();
    place(panel, o.cut(), {o.box.min + d, o.box.max + d}, d.x != 0, d.y != 0);
    return finish(project, panel, std::move(o.spec));
}

core::Result<project::Command> setCutoutDistanceCommand(const project::Project& project,
                                                        const project::Resolved& resolved, ProjectionView view,
                                                        const ShapeCutout& cutout, ViewSide side, double distance) {
    const auto found = openingOf(project, resolved, view, cutout);
    if (!found) return found.error();
    const Panel& panel = found.value().viewed.panel;
    if (!std::isfinite(distance) || distance <= 0)
        return refuse(ProjectionShapeText::tr("The distance from the opening to the edge of “%1” must be greater than 0 "
                                              "mm (given %2 mm).")
                          .arg(panel.name, mm(distance)),
                      cutout.itemId);
    const auto offsets = cutoutOffsets(project, resolved, view, panel.part.id.str(), cutout.index);
    if (!offsets) return offsets.error();
    const double shift = (offsets.value().at(side) - distance) * outwardSign(side);
    return moveCutoutCommand(project, resolved, view, cutout, isVertical(side) ? Vec2{shift, 0} : Vec2{0, shift});
}

core::Result<project::Command> setCutoutSizeCommand(const project::Project& project, const project::Resolved& resolved,
                                                    ProjectionView view, const ShapeCutout& cutout,
                                                    const CutoutSize& size) {
    auto found = openingOf(project, resolved, view, cutout);
    if (!found) return found.error();
    Opening& o = found.value();
    const Panel& panel = o.viewed.panel;
    const auto offsets = cutoutOffsets(project, resolved, view, panel.part.id.str(), cutout.index);
    if (!offsets) return offsets.error();
    const CutoutForm form = offsets.value().form;
    if (form == CutoutForm::Other)
        return refuse(ProjectionShapeText::tr("Opening %1 of “%2” has a free outline: it can be moved, but it has no "
                                              "width, height or diameter to type.")
                          .arg(cutout.index + 1)
                          .arg(panel.name),
                      cutout.itemId);
    if (form == CutoutForm::Circle ? (size.width || size.height || size.cornerRadius) : size.diameter.has_value())
        return refuse((form == CutoutForm::Circle
                           ? ProjectionShapeText::tr("Opening %1 of “%2” is round; it only has a diameter.")
                           : ProjectionShapeText::tr("Opening %1 of “%2” is a rectangle; it has a width, a height and a "
                                                     "corner radius, but no diameter."))
                          .arg(cutout.index + 1)
                          .arg(panel.name),
                      cutout.itemId);
    for (const auto& v : {size.width, size.height, size.diameter})
        if (v && (!std::isfinite(*v) || !(*v > kSnap)))
            return refuse(ProjectionShapeText::tr("The size of the opening in “%1” must be greater than 0 mm (given %2 mm).")
                              .arg(panel.name, mm(*v)),
                          cutout.itemId);
    if (size.cornerRadius && (!std::isfinite(*size.cornerRadius) || *size.cornerRadius < 0))
        return refuse(ProjectionShapeText::tr("The corner radius must not be negative (given %1 mm).")
                          .arg(mm(*size.cornerRadius)),
                      cutout.itemId);

    const Vec2 c = o.box.center();
    const furniture::CutoutSpec before = o.cut();
    Contour contour;
    if (form == CutoutForm::Circle) {
        const double radius = rounded(size.diameter.value_or(o.box.width()) / 2);
        if (std::abs(2 * radius - o.box.width()) > 1e-4) o.cut().radius = number(radius);
        contour = geometry::circleContour(c, radius);
    } else {
        // The part's x runs along the view's u, or along v on a panel turned by a quarter.
        const bool xAlongU = std::abs(o.viewed.frame.ex.x) > 0.5;
        const double w = rounded((xAlongU ? size.width : size.height).value_or(o.box.width()));
        const double h = rounded((xAlongU ? size.height : size.width).value_or(o.box.height()));
        const double radius = rounded(size.cornerRadius.value_or(offsets.value().cornerRadius));
        if (2 * radius > std::min(w, h) + kTol)
            return refuse(ProjectionShapeText::tr("A corner radius of %1 mm does not fit an opening of %2 × %3 mm: the "
                                                  "maximum is %4 mm.")
                              .arg(mm(radius), mm(xAlongU ? w : h), mm(xAlongU ? h : w), mm(std::min(w, h) / 2)),
                          cutout.itemId);
        const bool newW = std::abs(w - o.box.width()) > 1e-4, newH = std::abs(h - o.box.height()) > 1e-4;
        const Rect2 box{{c.x - w / 2, c.y - h / 2}, {c.x + w / 2, c.y + h / 2}};
        if (newW) o.cut().length = number(w);
        if (newH) o.cut().width = number(h);
        if (std::abs(radius - offsets.value().cornerRadius) > 1e-4)
            o.cut().radius = radius > 0 ? number(radius) : std::string{};
        place(panel, o.cut(), box, newW, newH);
        const double rr[4] = {radius, radius, radius, radius};
        auto rect = geometry::roundedRectangleContour(w, h, rr);
        if (!rect) return rect.error();
        contour = geometry::translated(rect.value(), box.min);
    }
    if (o.cut() == before)
        return refuse(ProjectionShapeText::tr("The opening of “%1” already has this size.").arg(panel.name), cutout.itemId);
    if (auto r = checkOpening(panel, contour, o.index); !r) return r.error();
    return finish(project, panel, std::move(o.spec));
}

core::Result<CutoutPlan> copyCutoutCommand(const project::Project& project, const project::Resolved& resolved,
                                           ProjectionView view, const ShapeCutout& cutout, Vec2 delta) {
    auto found = openingOf(project, resolved, view, cutout);
    if (!found) return found.error();
    const Viewed& v = found.value().viewed;
    if (auto r = checkDelta(v.panel.name, cutout.itemId, delta); !r) return r.error();
    return addShifted(project, found.value(), partDelta(v.frame, delta));
}

core::Result<CutoutPlan> mirrorCutoutCommand(const project::Project& project, const project::Resolved& resolved,
                                             ProjectionView view, const ShapeCutout& cutout, ViewMirror mirror) {
    auto found = openingOf(project, resolved, view, cutout);
    if (!found) return found.error();
    Opening& o = found.value();
    const Panel& panel = o.viewed.panel;
    if (formOf(o.contour).first == CutoutForm::Other)
        return refuse(ProjectionShapeText::tr("Opening %1 of “%2” has a free outline: it is not mirrored here.")
                          .arg(cutout.index + 1)
                          .arg(panel.name),
                      cutout.itemId);
    // Rectangles and circles are symmetric: the mirrored copy is a shifted one.
    const bool alongX = (mirror == ViewMirror::LeftRight) == (std::abs(o.viewed.frame.ex.x) > 0.5);
    const Vec2 c = o.box.center();
    const Vec2 d = alongX ? Vec2{panel.L - 2 * c.x, 0} : Vec2{0, panel.W - 2 * c.y};
    const double own = alongX ? o.box.width() : o.box.height();
    if (std::abs(d.x + d.y) <= own + kTol)
        return refuse(ProjectionShapeText::tr("Opening %1 lies across the middle line of “%2”: its mirrored copy would "
                                              "overlap it.")
                          .arg(cutout.index + 1)
                          .arg(panel.name),
                      cutout.itemId);
    return addShifted(project, o, d);
}

core::Result<project::Command> removeCutoutCommand(const project::Project& project, const ShapeCutout& cutout) {
    auto panel = panelOf(project, cutout.itemId);
    if (!panel) return panel.error();
    ContourSpec spec = currentSpec(panel.value());
    if (cutout.index >= spec.cutouts.size())
        return refuse(ProjectionShapeText::tr("“%1” has no opening %2.").arg(panel.value().name).arg(cutout.index + 1),
                      cutout.itemId);
    spec.cutouts.erase(spec.cutouts.begin() + static_cast<std::ptrdiff_t>(cutout.index));
    return finish(project, panel.value(), std::move(spec));
}

core::Result<project::Command> resetShapeCommand(const project::Project& project, const std::string& itemId) {
    auto panel = panelOf(project, itemId);
    if (!panel) return panel.error();
    if (!panel.value().item->panel.contour)
        return refuse(ProjectionShapeText::tr("“%1” is already a plain rectangle.").arg(panel.value().name), itemId);
    return finish(project, panel.value(), std::nullopt);
}

} // namespace fos::app
