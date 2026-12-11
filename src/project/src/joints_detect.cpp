// SPDX-License-Identifier: AGPL-3.0-only
// Contact detection between panels (joints.hpp).
#include "fos/core/units.hpp"
#include "fos/machining/face.hpp"
#include "fos/project/joints.hpp"
#include "joints_internal.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace fos::project {
namespace {

using domain::Face;
using geometry::Vec3;
constexpr double kAngleEps = 1e-6;

std::string num(double v) { return core::formatLength(v, 2); }
std::string q(const domain::Part& p) { return "'" + (p.name.empty() ? p.id.str() : p.name) + "'"; }

core::Error noContact(const std::string& message, const domain::Part& a) {
    return core::makeError(core::ErrorCode::ConstraintViolation, message, a.id.str());
}

struct Box {
    Vec3 min, max;
};
Box boxOf(const domain::Part& p) {
    Box b{{1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}};
    for (int i = 0; i < 8; ++i) {
        const Vec3 c = p.placement.applyPoint(
            {(i & 1) ? p.length : 0.0, (i & 2) ? p.width : 0.0, (i & 4) ? p.thickness : 0.0});
        b.min = {std::min(b.min.x, c.x), std::min(b.min.y, c.y), std::min(b.min.z, c.z)};
        b.max = {std::max(b.max.x, c.x), std::max(b.max.y, c.y), std::max(b.max.z, c.z)};
    }
    return b;
}
bool boxesNear(const Box& a, const Box& b, double tol) {
    return a.min.x <= b.max.x + tol && b.min.x <= a.max.x + tol && a.min.y <= b.max.y + tol &&
           b.min.y <= a.max.y + tol && a.min.z <= b.max.z + tol && b.min.z <= a.max.z + tol;
}

} // namespace

namespace detail {
domain::Part inProjectFrame(const domain::Assembly& assembly, const domain::Part& part) {
    domain::Part p = part;
    p.placement = assembly.placement * part.placement;
    return p;
}
} // namespace detail

core::Result<Contact> contactBetween(const domain::Part& a, Face aFace, const domain::Part& b, Face bFace,
                                     double tolerance) {
    for (const domain::Part* p : {&a, &b})
        if (!(p->length > 0) || !(p->width > 0) || !(p->thickness > 0))
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Part " + q(*p) + " has a non-positive size (" + num(p->length) + " x " +
                                       num(p->width) + " x " + num(p->thickness) + " mm).",
                                   p->id.str());
    const bool aEdge = machining::isEdgeFace(aFace), bEdge = machining::isEdgeFace(bFace);
    if (!aEdge && bEdge)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "For an edge-to-face contact pass the part whose edge butts (" + q(b) +
                                   ") as the first part.",
                               b.id.str());
    const std::string pair = "face " + std::string(domain::toString(aFace)) + " of " + q(a) + " and face " +
                             domain::toString(bFace) + " of " + q(b);
    const auto fa = machining::faceFrameInAssembly(a, aFace);
    const auto fb = machining::faceFrameInAssembly(b, bFace);
    if (dot(fa.toolDir, fb.toolDir) > -1 + kAngleEps)
        return noContact("No contact between " + pair + ": the faces do not look at each other.", a);
    const Vec3 n = -fa.toolDir; // outward normal of a's face
    const double gap = dot(fb.origin - fa.origin, n);
    if (std::fabs(gap) > tolerance)
        return noContact("No contact between " + pair + ": the surfaces are " + num(std::fabs(gap)) + " mm " +
                             (gap > 0 ? "apart" : "inside each other") + " (allowed " + num(tolerance) + " mm).",
                         a);
    const double d = std::fabs(dot(fa.uAxis, fb.uAxis));
    if (!(d > 1 - kAngleEps || d < kAngleEps))
        return noContact("No contact between " + pair +
                             ": the panels are rotated against each other; only axis-aligned joints are supported.",
                         a);
    const auto ea = machining::faceExtents(a, aFace);
    const auto eb = machining::faceExtents(b, bFace);
    machining::Range ru{1e300, -1e300}, rv{1e300, -1e300};
    for (int i = 0; i < 4; ++i) {
        const Vec3 p = fb.origin + fb.uAxis * ((i & 1) ? eb.u.max : 0.0) + fb.vAxis * ((i & 2) ? eb.v.max : 0.0);
        const double u = dot(p - fa.origin, fa.uAxis), v = dot(p - fa.origin, fa.vAxis);
        ru = {std::min(ru.min, u), std::max(ru.max, u)};
        rv = {std::min(rv.min, v), std::max(rv.max, v)};
    }
    const machining::Range u{std::max(ru.min, ea.u.min), std::min(ru.max, ea.u.max)};
    const machining::Range v{std::max(rv.min, ea.v.min), std::min(rv.max, ea.v.max)};
    if (u.length() <= tolerance || v.length() <= tolerance)
        return noContact("No contact between " + pair + ": they lie in one plane but do not overlap (overlap " +
                             num(std::max(0.0, u.length())) + " x " + num(std::max(0.0, v.length())) + " mm).",
                         a);
    Contact c;
    c.kind = aEdge ? (bEdge ? ContactKind::EdgeToEdge : ContactKind::EdgeToFace) : ContactKind::FaceToFace;
    c.a = {"", a.id.str(), aFace};
    c.b = {"", b.id.str(), bFace};
    c.aName = a.name;
    c.bName = b.name;
    c.origin = fa.origin + fa.uAxis * u.min + fa.vAxis * v.min;
    c.normal = n;
    c.gap = gap;
    if (c.kind == ContactKind::FaceToFace && v.length() > u.length() + core::kLengthEps) {
        c.uAxis = fa.vAxis;
        c.vAxis = fa.uAxis;
        c.length = v.length();
        c.width = u.length();
    } else {
        c.uAxis = fa.uAxis;
        c.vAxis = fa.vAxis;
        c.length = u.length();
        c.width = v.length();
    }
    return c;
}

std::vector<Contact> detectContacts(const Project& project, const domain::Model& model, const ContactOptions& options) {
    struct Candidate {
        std::string item;
        domain::Part part; // in the project frame
        Box box;
    };
    const std::set<std::string> wanted(options.items.begin(), options.items.end());
    std::vector<Candidate> parts;
    for (const auto& assembly : model.assemblies) {
        const Item* item = project.findItem(assembly.id.str());
        if (item == nullptr || item->panel() == nullptr) continue; // panels only (no cabinets, no profiles)
        if (!wanted.empty() && wanted.count(assembly.id.str()) == 0) continue;
        for (const auto& part : assembly.parts) {
            domain::Part p = detail::inProjectFrame(assembly, part);
            if (!(p.length > 0) || !(p.width > 0) || !(p.thickness > 0)) continue;
            const Box box = boxOf(p);
            parts.push_back({assembly.id.str(), std::move(p), box});
        }
    }
    const double tol = options.tolerance;
    std::vector<Contact> out;
    for (std::size_t i = 0; i < parts.size(); ++i)
        for (std::size_t k = i + 1; k < parts.size(); ++k) {
            const Candidate& p = parts[i];
            const Candidate& o = parts[k];
            if (!boxesNear(p.box, o.box, tol)) continue;
            for (const Face fp : machining::kAllFaces)
                for (const Face fo : machining::kAllFaces) {
                    // Cheap pre-check before the full test (which builds messages on failure).
                    const auto framP = machining::faceFrameInAssembly(p.part, fp);
                    const auto framO = machining::faceFrameInAssembly(o.part, fo);
                    if (dot(framP.toolDir, framO.toolDir) > -1 + kAngleEps) continue;
                    if (std::fabs(dot(framO.origin - framP.origin, framP.toolDir)) > tol) continue;
                    const bool swap = !machining::isEdgeFace(fp) && machining::isEdgeFace(fo);
                    const Candidate& a = swap ? o : p;
                    const Candidate& b = swap ? p : o;
                    auto c = contactBetween(a.part, swap ? fo : fp, b.part, swap ? fp : fo, tol);
                    if (!c) continue;
                    c.value().a.item = a.item;
                    c.value().b.item = b.item;
                    out.push_back(std::move(c.value()));
                }
        }
    return out;
}

} // namespace fos::project
