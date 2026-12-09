// SPDX-License-Identifier: AGPL-3.0-only
// User operations of free panels: checks, expansion, application, validation, mirroring.
#include "fos/project/panel_ops.hpp"

#include "fos/machining/validation.hpp"
#include "fos/project/resolve.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace fos::project {
namespace {

std::string num(double v) {
    std::ostringstream s;
    s.precision(10);
    s << v;
    return s.str();
}

core::Error invalid(const PanelOperation& op, const std::string& message) {
    return core::makeError(core::ErrorCode::InvalidArgument, "User operation \"" + op.id + "\": " + message, op.id);
}

bool finite(std::initializer_list<double> values) {
    return std::all_of(values.begin(), values.end(), [](double v) { return std::isfinite(v); });
}

core::Result<void> checkDepth(const PanelOperation& op, double depth, bool through, const char* what) {
    if (!through && !(depth > 0))
        return invalid(op, std::string(what) + " depth must be > 0 mm unless it goes through (got " + num(depth) + " mm).");
    return {};
}

core::Result<void> checkOne(const PanelOperation& op) {
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
        if (!finite({h->u, h->v, h->diameter, h->depth})) return invalid(op, "the hole has a non-finite number.");
        if (!(h->diameter > 0)) return invalid(op, "hole diameter must be > 0 mm (got " + num(h->diameter) + " mm).");
        return checkDepth(op, h->depth, h->through, "hole");
    }
    if (const auto* r = std::get_if<HoleRow>(&op.shape)) {
        if (!finite({r->u, r->v, r->pitch, r->diameter, r->depth})) return invalid(op, "the hole row has a non-finite number.");
        if (!(r->diameter > 0)) return invalid(op, "hole diameter must be > 0 mm (got " + num(r->diameter) + " mm).");
        if (!(r->pitch > 0)) return invalid(op, "hole row pitch must be > 0 mm (got " + num(r->pitch) + " mm).");
        if (r->count < 1 || r->count > kMaxHoleRowCount)
            return invalid(op, "hole row count must be 1.." + std::to_string(kMaxHoleRowCount) + " (got " +
                                   std::to_string(r->count) + ").");
        return checkDepth(op, r->depth, r->through, "hole");
    }
    if (const auto* g = std::get_if<PanelGroove>(&op.shape)) {
        if (!finite({g->offset, g->start, g->end, g->width, g->depth})) return invalid(op, "the groove has a non-finite number.");
        if (!(g->width > 0)) return invalid(op, "groove width must be > 0 mm (got " + num(g->width) + " mm).");
        if (!(g->depth > 0)) return invalid(op, "groove depth must be > 0 mm (got " + num(g->depth) + " mm).");
        if (!g->fullLength && std::abs(g->end - g->start) <= core::kLengthEps)
            return invalid(op, "groove start and end are both " + num(g->start) + " mm; the groove has no length.");
        return {};
    }
    if (const auto* g = std::get_if<domain::Groove>(&op.shape)) {
        if (!finite({g->u1, g->v1, g->u2, g->v2, g->width, g->depth})) return invalid(op, "the groove has a non-finite number.");
        if (!(g->width > 0)) return invalid(op, "groove width must be > 0 mm (got " + num(g->width) + " mm).");
        if (!(g->depth > 0)) return invalid(op, "groove depth must be > 0 mm (got " + num(g->depth) + " mm).");
        if (std::hypot(g->u2 - g->u1, g->v2 - g->v1) <= core::kLengthEps)
            return invalid(op, "groove start and end are both (" + num(g->u1) + ", " + num(g->v1) +
                                   "); the groove has no length.");
        return {};
    }
    if (const auto* f = std::get_if<domain::Pocket>(&op.shape)) {
        if (f->contour.size() < 3)
            return invalid(op, "a pocket contour needs at least 3 points (got " + std::to_string(f->contour.size()) + ").");
        if (f->contour.size() > kMaxPanelOperations)
            return invalid(op, "a pocket contour has at most " + std::to_string(kMaxPanelOperations) + " points (got " +
                                   std::to_string(f->contour.size()) + ").");
        for (const auto& pt : f->contour)
            if (!finite({pt.x, pt.y})) return invalid(op, "the pocket contour has a non-finite point.");
        if (!finite({f->depth, f->cornerRadius}) || f->cornerRadius < 0)
            return invalid(op, "pocket depth and corner radius must be finite, the radius >= 0 (got " + num(f->depth) +
                                   " and " + num(f->cornerRadius) + " mm).");
        double twiceArea = 0;
        for (std::size_t i = 0; i < f->contour.size(); ++i) {
            const auto& a = f->contour[i];
            const auto& b = f->contour[(i + 1) % f->contour.size()];
            twiceArea += a.x * b.y - b.x * a.y;
        }
        if (!(twiceArea > 0)) return invalid(op, "the pocket contour must run counter-clockwise and enclose an area.");
        return checkDepth(op, f->depth, f->through, "pocket");
    }
    const auto& p = std::get<RectPocket>(op.shape);
    if (!finite({p.u, p.v, p.sizeU, p.sizeV, p.depth, p.cornerRadius})) return invalid(op, "the pocket has a non-finite number.");
    if (!(p.sizeU > 0) || !(p.sizeV > 0))
        return invalid(op, "pocket size must be > 0 mm (got " + num(p.sizeU) + " x " + num(p.sizeV) + " mm).");
    if (p.cornerRadius < 0 || p.cornerRadius > std::min(p.sizeU, p.sizeV) / 2 + core::kLengthEps)
        return invalid(op, "pocket corner radius " + num(p.cornerRadius) + " mm must be between 0 and half the smaller side (" +
                               num(std::min(p.sizeU, p.sizeV) / 2) + " mm).");
    return checkDepth(op, p.depth, p.through, "pocket");
}

domain::Operation makeOp(const domain::PartId& partId, const std::string& suffix, const PanelOperation& src,
                         domain::OperationShape shape) {
    domain::Operation op;
    op.id = domain::OperationId(partId.str() + "/op.user." + suffix);
    op.shape = std::move(shape);
    op.source = "user";
    op.note = src.note;
    return op;
}

/// Mapping of one face under a mirror: the new face and which face coordinate flips.
struct FaceMirror {
    domain::Face face;
    bool flipU = false, flipV = false;
};

FaceMirror mirrorFace(domain::Face f, MirrorPlane plane) {
    using domain::Face;
    if (plane == MirrorPlane::Length) {
        switch (f) {
        case Face::A: case Face::B: case Face::L1: case Face::L2: return {f, true, false};
        case Face::W1: return {Face::W2};
        case Face::W2: return {Face::W1};
        }
    } else {
        switch (f) {
        case Face::A: case Face::B: return {f, false, true};
        case Face::L1: return {Face::L2};
        case Face::L2: return {Face::L1};
        case Face::W1: case Face::W2: return {f, true, false};
        }
    }
    return {f};
}

} // namespace

geometry::Vec2 panelFaceExtent(domain::Face face, double length, double width, double thickness) noexcept {
    switch (face) {
    case domain::Face::A: case domain::Face::B: return {length, width};
    case domain::Face::L1: case domain::Face::L2: return {length, thickness};
    case domain::Face::W1: case domain::Face::W2: return {width, thickness};
    }
    return {length, width};
}

core::Result<void> checkPanelOperations(const std::vector<PanelOperation>& operations) {
    if (operations.size() > kMaxPanelOperations)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "A panel holds " + std::to_string(operations.size()) + " user operations; at most " +
                                   std::to_string(kMaxPanelOperations) + " are allowed.");
    std::set<std::string> ids;
    for (std::size_t i = 0; i < operations.size(); ++i) {
        const PanelOperation& op = operations[i];
        if (op.id.empty())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The user operation at position " + std::to_string(i + 1) + " has an empty id.");
        if (!ids.insert(op.id).second)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Two user operations share the id \"" + op.id + "\"; ids must be unique.", op.id);
        if (auto r = checkOne(op); !r) return r;
    }
    return {};
}

core::Result<std::vector<domain::Operation>> expandPanelOperations(const std::vector<PanelOperation>& operations,
                                                                   const domain::PartId& partId, double length,
                                                                   double width, double thickness) {
    if (auto r = checkPanelOperations(operations); !r) return r.error();
    std::vector<domain::Operation> out;
    for (const PanelOperation& src : operations) {
        if (const auto* h = std::get_if<domain::Hole>(&src.shape)) {
            out.push_back(makeOp(partId, src.id, src, *h));
        } else if (const auto* r = std::get_if<HoleRow>(&src.shape)) {
            for (int k = 0; k < r->count; ++k) {
                domain::Hole hole;
                hole.face = r->face;
                const double step = r->pitch * static_cast<double>(k);
                hole.u = r->axis == FaceAxis::U ? r->u + step : r->u;
                hole.v = r->axis == FaceAxis::V ? r->v + step : r->v;
                hole.diameter = r->diameter;
                hole.depth = r->depth;
                hole.through = r->through;
                out.push_back(makeOp(partId, src.id + "." + std::to_string(k + 1), src, hole));
            }
        } else if (const auto* g = std::get_if<PanelGroove>(&src.shape)) {
            const geometry::Vec2 e = panelFaceExtent(g->face, length, width, thickness);
            const double along = g->axis == FaceAxis::U ? e.x : e.y;
            const double across = g->axis == FaceAxis::U ? e.y : e.x;
            const double c = g->fromFarEdge ? across - g->offset : g->offset;
            const double a = g->fullLength ? 0.0 : g->start;
            const double b = g->fullLength ? along : g->end;
            domain::Groove d;
            d.face = g->face;
            if (g->axis == FaceAxis::U) d.u1 = a, d.v1 = c, d.u2 = b, d.v2 = c;
            else d.u1 = c, d.v1 = a, d.u2 = c, d.v2 = b;
            d.width = g->width;
            d.depth = g->depth;
            out.push_back(makeOp(partId, src.id, src, d));
        } else if (const auto* fg = std::get_if<domain::Groove>(&src.shape)) {
            out.push_back(makeOp(partId, src.id, src, *fg));
        } else if (const auto* fp = std::get_if<domain::Pocket>(&src.shape)) {
            out.push_back(makeOp(partId, src.id, src, *fp));
        } else {
            const auto& p = std::get<RectPocket>(src.shape);
            domain::Pocket d;
            d.face = p.face;
            d.contour = {{p.u, p.v}, {p.u + p.sizeU, p.v}, {p.u + p.sizeU, p.v + p.sizeV}, {p.u, p.v + p.sizeV}};
            d.depth = p.through ? 0.0 : p.depth;
            d.through = p.through;
            d.cornerRadius = p.cornerRadius;
            out.push_back(makeOp(partId, src.id, src, d));
        }
    }
    return out;
}

core::Result<void> applyPanelUserData(const PanelItem& item, domain::Part& part) {
    if (item.grain) part.grain = *item.grain;
    if (item.operations.empty()) return {};
    auto ops = expandPanelOperations(item.operations, part.id, part.length, part.width, part.thickness);
    if (!ops) return ops.error();
    for (auto& op : ops.value()) part.operations.push_back(std::move(op));
    return {};
}

core::Result<domain::Part> panelPart(const Project& project, const std::string& itemId) {
    const Item* item = project.findItem(itemId);
    if (item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".", itemId);
    if (item->panel() == nullptr)
        return core::makeError(core::ErrorCode::InvalidArgument, "Item \"" + itemId + "\" is a cabinet, not a panel.", itemId);
    auto assembly = generateItem(project, itemId);
    if (!assembly) return assembly.error();
    if (assembly.value().parts.empty())
        return core::makeError(core::ErrorCode::Internal, "Panel item \"" + itemId + "\" generated no part.", itemId);
    return std::move(assembly.value().parts.front());
}

core::Result<core::Diagnostics> panelOperationDiagnostics(const Project& project, const std::string& itemId,
                                                          const std::vector<PanelOperation>& operations) {
    if (auto r = checkPanelOperations(operations); !r) return r.error();
    Project copy = project;
    Item* item = copy.findItem(itemId);
    if (item != nullptr && item->panel() != nullptr) item->panel()->operations = operations;
    auto part = panelPart(copy, itemId);
    if (!part) return part.error();
    return machining::validateOperations(part.value());
}

std::vector<PanelOperation> mirrorPanelOperations(const std::vector<PanelOperation>& operations, MirrorPlane plane,
                                                  double length, double width, double thickness) {
    std::vector<PanelOperation> out = operations;
    for (PanelOperation& op : out) {
        if (auto* h = std::get_if<domain::Hole>(&op.shape)) {
            const FaceMirror m = mirrorFace(h->face, plane);
            const geometry::Vec2 e = panelFaceExtent(h->face, length, width, thickness);
            h->face = m.face;
            if (m.flipU) h->u = e.x - h->u;
            if (m.flipV) h->v = e.y - h->v;
        } else if (auto* r = std::get_if<HoleRow>(&op.shape)) {
            const FaceMirror m = mirrorFace(r->face, plane);
            const geometry::Vec2 e = panelFaceExtent(r->face, length, width, thickness);
            const double span = r->pitch * static_cast<double>(r->count - 1);
            r->face = m.face;
            // The row runs along +axis; when that coordinate flips the image of the LAST hole is
            // the new first hole.
            if (m.flipU) r->u = e.x - r->u - (r->axis == FaceAxis::U ? span : 0.0);
            if (m.flipV) r->v = e.y - r->v - (r->axis == FaceAxis::V ? span : 0.0);
        } else if (auto* g = std::get_if<PanelGroove>(&op.shape)) {
            const FaceMirror m = mirrorFace(g->face, plane);
            const geometry::Vec2 e = panelFaceExtent(g->face, length, width, thickness);
            g->face = m.face;
            const bool flipAlong = g->axis == FaceAxis::U ? m.flipU : m.flipV;
            const bool flipAcross = g->axis == FaceAxis::U ? m.flipV : m.flipU;
            if (flipAcross) g->fromFarEdge = !g->fromFarEdge;
            if (flipAlong && !g->fullLength) {
                const double along = g->axis == FaceAxis::U ? e.x : e.y;
                const double s = g->start;
                g->start = along - g->end;
                g->end = along - s;
            }
        } else if (auto* p = std::get_if<RectPocket>(&op.shape)) {
            const FaceMirror m = mirrorFace(p->face, plane);
            const geometry::Vec2 e = panelFaceExtent(p->face, length, width, thickness);
            p->face = m.face;
            if (m.flipU) p->u = e.x - p->u - p->sizeU;
            if (m.flipV) p->v = e.y - p->v - p->sizeV;
        } else if (auto* fg = std::get_if<domain::Groove>(&op.shape)) {
            const FaceMirror m = mirrorFace(fg->face, plane);
            const geometry::Vec2 e = panelFaceExtent(fg->face, length, width, thickness);
            fg->face = m.face;
            if (m.flipU) fg->u1 = e.x - fg->u1, fg->u2 = e.x - fg->u2;
            if (m.flipV) fg->v1 = e.y - fg->v1, fg->v2 = e.y - fg->v2;
        } else if (auto* fp = std::get_if<domain::Pocket>(&op.shape)) {
            const FaceMirror m = mirrorFace(fp->face, plane);
            const geometry::Vec2 e = panelFaceExtent(fp->face, length, width, thickness);
            fp->face = m.face;
            for (auto& pt : fp->contour) {
                if (m.flipU) pt.x = e.x - pt.x;
                if (m.flipV) pt.y = e.y - pt.y;
            }
            // One flipped coordinate reverses the turning direction: keep the contour counter-clockwise.
            if (m.flipU != m.flipV) std::reverse(fp->contour.begin(), fp->contour.end());
        }
    }
    return out;
}

std::string nextPanelOperationId(const std::vector<PanelOperation>& operations) {
    std::set<std::string> used;
    for (const auto& op : operations) used.insert(op.id);
    for (std::size_t n = 1;; ++n) {
        std::string id = "u" + std::to_string(n);
        if (used.count(id) == 0) return id;
    }
}

PanelProperties panelProperties(const PanelItem& item) {
    PanelProperties p;
    p.name = item.panel.name;
    p.role = item.panel.role;
    p.material = item.panel.material;
    p.edges = item.panel.edges;
    p.grain = item.grain;
    return p;
}

} // namespace fos::project
