// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/scene.hpp"

#include "fos/geometry/mesh.hpp"
#include "fos/viewport/profile_mesh.hpp"
#include "fos/viewport/shape_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fos::viewport {
using geometry::Vec3;

namespace {
std::vector<std::string> sortedUnique(std::vector<std::string> v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}
bool contains(const std::vector<std::string>& sorted, const std::string& id) {
    return std::binary_search(sorted.begin(), sorted.end(), id);
}
bool validSize(Vec3 s) {
    return std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.z) && s.x > 0 && s.y > 0 && s.z > 0;
}
} // namespace

domain::Color rawEdgeColor(domain::Color m) noexcept {
    const auto ch = [](double core, std::uint8_t mat) {
        return static_cast<std::uint8_t>(std::lround(0.75 * (0.7 * core + 0.3 * mat)));
    };
    return {ch(176, m.r), ch(146, m.g), ch(108, m.b)};
}

void Scene::setModel(const domain::Model& model) {
    textures_.clear();
    for (const auto& m : model.materials)
        if (!m.texture.empty()) textures_.push_back(m.texture);
    textures_ = sortedUnique(std::move(textures_));
    edgeColors_.clear();
    wallSegments_.clear();
    capVertices_.clear();
    bends_.clear();
    localBoxes_.clear();
    flatPositions_.clear();
    flatNormals_.clear();
    parts_.clear();
    valid_.clear();
    meshes_.clear();
    edges_.clear();
    diagnostics_.clear();
    for (const auto& a : model.assemblies) {
        for (const auto& p : a.parts) {
            ScenePart sp;
            sp.id = p.id.str();
            sp.size = {p.length, p.width, p.thickness};
            sp.world = a.placement * p.placement;
            const domain::Material* m = model.findMaterial(p.material);
            sp.color = m ? m->color : kFallbackColor;
            sp.hasGrain = m && m->hasGrain;
            sp.grain = p.grain;
            if (m && !m->texture.empty())
                sp.texture = static_cast<int>(std::lower_bound(textures_.begin(), textures_.end(), m->texture) -
                                              textures_.begin());
            const auto bandColor = [&](const std::optional<domain::EdgeBandId>& id) -> std::optional<domain::Color> {
                if (!id) return std::nullopt;
                const domain::EdgeBand* b = model.findEdgeBand(*id);
                return b ? std::optional(b->color) : std::nullopt; // unknown band: shown raw
            };
            std::vector<std::optional<domain::Color>> bands;
            std::vector<std::int32_t> walls;
            std::size_t caps = 0;
            const bool ok = validSize(sp.size);
            geometry::TriangleMesh mesh;
            std::vector<geometry::Edge3> edges;
            if (ok && domain::hasShape(p) && !domain::isRectangularOutline(p)) {
                auto g = makeShapedPartGeometry(domain::finishedContour(p), p.shape->cutouts, p.thickness,
                                                shapeChordTolerance(p.length, p.width));
                if (g.ok()) {
                    sp.contoured = true;
                    mesh = std::move(g.value().mesh);
                    edges = std::move(g.value().edges);
                    walls = std::move(g.value().wallSegment);
                    caps = g.value().capVertexCount;
                    for (const auto& e : p.shape->outerEdges) bands.push_back(bandColor(e));
                } else {
                    diagnostics_.push_back({core::Severity::Warning, "viewport.shape.fallback_box",
                                            "Part '" + p.name + "' is shown as its " + core::formatLength(p.length) +
                                                " x " + core::formatLength(p.width) +
                                                " mm bounding box because its contour cannot be displayed: " +
                                                g.error().message,
                                            sp.id});
                }
            }
            std::optional<BendData> bend;
            std::vector<Vec3> flatPos, flatNorm;
            if (ok && !sp.contoured && domain::isBent(p)) {
                geometry::SweptBox body = domain::bentPartMesh(p, shapeChordTolerance(p.length, p.width));
                if (!body.mesh.empty()) {
                    sp.bent = true;
                    mesh = std::move(body.mesh);
                    edges = std::move(body.edges);
                    flatPos = std::move(body.flatPositions);
                    flatNorm = std::move(body.flatNormals);
                    bend = BendData{*p.bend, p.length, p.thickness};
                    for (const domain::EdgeSide e : domain::kAllEdges) bands.push_back(bandColor(p.edge(e)));
                }
            }
            if (ok && !sp.contoured && !sp.bent) {
                mesh = geometry::makeBox(sp.size);
                edges = geometry::makeBoxEdges(sp.size);
                for (const domain::EdgeSide e : domain::kAllEdges) bands.push_back(bandColor(p.edge(e)));
            }
            edgeColors_.push_back(std::move(bands));
            wallSegments_.push_back(std::move(walls));
            capVertices_.push_back(caps);
            localBoxes_.push_back(sp.bent ? p.localBounds() : geometry::Aabb::fromSize(sp.size));
            bends_.push_back(bend);
            flatPositions_.push_back(std::move(flatPos));
            flatNormals_.push_back(std::move(flatNorm));
            valid_.push_back(ok);
            meshes_.push_back(std::move(mesh));
            edges_.push_back(std::move(edges));
            parts_.push_back(std::move(sp));
        }
        for (const auto& pr : a.profiles) addProfile(model, a, pr);
    }
}

void Scene::addProfile(const domain::Model& model, const domain::Assembly& a, const domain::ProfilePart& pr) {
    ScenePart sp;
    sp.id = pr.id.str();
    sp.profile = true;
    sp.contoured = true; // picked on its mesh
    const domain::ProfileSection* section = model.findProfileSection(pr.section);
    sp.color = section ? section->color : kFallbackColor;
    const geometry::Aabb box = pr.localBounds();
    sp.size = box.max - box.min;
    sp.world = a.placement * pr.placement * geometry::Transform::translation(box.min);
    geometry::TriangleMesh mesh;
    std::vector<geometry::Edge3> edges;
    std::size_t caps = 0;
    bool ok = validSize(sp.size);
    if (ok) {
        auto g = makeProfileGeometry(pr, profileChordTolerance(pr));
        if (g.ok()) {
            const geometry::Transform shift = geometry::Transform::translation(Vec3{} - box.min);
            mesh = geometry::transformed(g.value().mesh, shift);
            edges = geometry::transformed(g.value().edges, shift);
            caps = g.value().capVertexCount;
        } else {
            ok = false;
            diagnostics_.push_back({core::Severity::Warning, "viewport.profile.not_shown",
                                    "Profile '" + pr.name + "' cannot be displayed: " + g.error().message, sp.id});
        }
    }
    edgeColors_.emplace_back();
    wallSegments_.emplace_back();
    capVertices_.push_back(caps);
    localBoxes_.push_back(geometry::Aabb::fromSize(sp.size));
    bends_.emplace_back();
    flatPositions_.emplace_back();
    flatNormals_.emplace_back();
    valid_.push_back(ok);
    meshes_.push_back(std::move(mesh));
    edges_.push_back(std::move(edges));
    parts_.push_back(std::move(sp));
}

void Scene::setHidden(const std::vector<std::string>& ids) { hidden_ = sortedUnique(ids); }
void Scene::setIsolated(const std::vector<std::string>& ids) { isolated_ = sortedUnique(ids); }
void Scene::setSelected(const std::vector<std::string>& ids) { selected_ = sortedUnique(ids); }

bool Scene::isVisible(std::size_t i) const noexcept {
    if (i >= parts_.size() || !valid_[i]) return false;
    const std::string& id = parts_[i].id;
    if (contains(hidden_, id)) return false;
    return isolated_.empty() || contains(isolated_, id);
}

bool Scene::isSelected(std::size_t i) const noexcept { return i < parts_.size() && contains(selected_, parts_[i].id); }

geometry::Aabb Scene::visibleBounds() const {
    geometry::Aabb b;
    for (std::size_t i = 0; i < parts_.size(); ++i)
        if (isVisible(i)) b.expand(localBoxes_[i].transformed(parts_[i].world));
    return b;
}

geometry::Aabb Scene::allBounds() const {
    geometry::Aabb b;
    for (std::size_t i = 0; i < parts_.size(); ++i)
        if (valid_[i]) b.expand(localBoxes_[i].transformed(parts_[i].world));
    return b;
}

namespace {
/// Ray parameter interval [lo, hi] (hi may be +inf) on the kept side of a plane whose signed
/// distance along the ray is s(t) = s0 + t * ds; empty when lo > hi.
struct Interval {
    double lo = 0, hi = std::numeric_limits<double>::infinity();
    bool empty() const noexcept { return lo > hi; }
};
Interval keptInterval(double s0, double ds) {
    Interval k;
    if (ds == 0) {
        if (s0 < 0) k.lo = 1, k.hi = 0; // parallel, entirely on the removed side
        return k;
    }
    const double tPlane = -s0 / ds;
    if (ds > 0)
        k.lo = std::max(0.0, tPlane);
    else
        k.hi = tPlane; // lo stays 0; empty when tPlane < 0
    return k;
}
} // namespace

bool Scene::isSectionRemoved(std::size_t i) const noexcept {
    if (!section_ || i >= parts_.size()) return false;
    return classify(*section_, localBoxes_[i].transformed(parts_[i].world)) ==
           SectionSide::Removed;
}

std::optional<Scene::PickHit> Scene::pickHit(const geometry::Ray3& ray) const {
    std::optional<PickHit> best;
    for (std::size_t i = 0; i < parts_.size(); ++i) {
        if (!isVisible(i)) continue;
        const ScenePart& part = parts_[i];
        SectionSide side = SectionSide::Kept;
        if (section_) side = classify(*section_, localBoxes_[i].transformed(part.world));
        const bool meshed = part.contoured || part.bent; // picked on the display mesh
        if (side == SectionSide::Removed) continue;
        // Rigid transform: the ray parameter is the same in the part frame.
        const geometry::Transform inv = part.world.inverse();
        const geometry::Ray3 local{inv.applyPoint(ray.origin), inv.applyVector(ray.direction)};
        std::optional<double> t;
        if (side == SectionSide::Kept) {
            if (meshed) {
                if (!geometry::intersectRayAabb(local, localBoxes_[i])) continue;
                if (const auto mh = geometry::intersectRayMesh(local, meshes_[i])) t = mh->t;
            } else if (const auto hit = geometry::intersectRayOrientedBox(ray, part.size, part.world)) {
                t = hit->t;
            }
        } else {
            const Interval k = keptInterval(section_->signedDistance(ray.origin),
                                            dot(section_->keptNormal(), ray.direction));
            if (k.empty()) continue;
            if (!meshed) {
                // Convex box: the visible point is the later of box entry and plane crossing.
                const auto r = geometry::intersectRayAabb(local, geometry::Aabb::fromSize(part.size));
                if (r && std::max(r->tMin, k.lo) <= std::min(r->tMax, k.hi)) t = std::max(r->tMin, k.lo);
            } else if (k.lo > 0) {
                // The ray enters the kept side at k.lo: a back face as the first hit beyond the
                // plane means the plane point is inside the material (the cap is hit).
                const geometry::Ray3 from{local.at(k.lo), local.direction};
                if (const auto mh = geometry::intersectRayMesh(from, meshes_[i]))
                    t = mh->frontFace ? k.lo + mh->t : k.lo;
            } else if (const auto mh = geometry::intersectRayMesh(local, meshes_[i]); mh && mh->t <= k.hi) {
                t = mh->t;
            }
        }
        if (t && (!best || *t < best->t)) best = PickHit{i, *t, ray.at(*t)};
    }
    return best;
}

std::optional<std::size_t> Scene::pick(const geometry::Ray3& ray) const {
    const auto hit = pickHit(ray);
    return hit ? std::optional<std::size_t>(hit->index) : std::nullopt;
}

const std::vector<geometry::Edge3>& Scene::localEdges(std::size_t index) const {
    static const std::vector<geometry::Edge3> kEmpty;
    return index < edges_.size() ? edges_[index] : kEmpty;
}

geometry::Aabb Scene::localBounds(std::size_t index) const {
    return index < localBoxes_.size() ? localBoxes_[index] : geometry::Aabb{};
}

const geometry::TriangleMesh& Scene::localMesh(std::size_t index) const {
    static const geometry::TriangleMesh kEmpty;
    return index < meshes_.size() ? meshes_[index] : kEmpty;
}

SurfaceVertex Scene::surfaceOf(std::size_t i, std::size_t vtx, Vec3 q, Vec3 n) const {
    const ScenePart& p = parts_[i];
    const auto f = [](double v) { return static_cast<float>(v); };
    domain::Color c = p.color;
    SurfaceKind kind = SurfaceKind::BoardFace;
    Vec3 grainLocal;
    double u = 0, v = 0;
    if (p.profile) { // profile (ADR-0010): one colour all round, no grain, no bands
        u = q.x;
        v = q.y + q.z;
    } else if (std::abs(n.z) > 0.5) { // face A or B
        const bool alongWidth = p.grain == domain::GrainDirection::AlongWidth;
        grainLocal = alongWidth ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        u = alongWidth ? q.y : q.x;
        v = alongWidth ? q.x : q.y;
    } else { // side wall (narrow edge)
        const Vec3 t{-n.y, n.x, 0};
        grainLocal = t;
        u = q.x * t.x + q.y * t.y;
        v = q.z;
        std::optional<domain::Color> band;
        const auto& bands = edgeColors_[i];
        if (p.contoured) {
            const auto& walls = wallSegments_[i];
            const std::size_t w = (vtx - std::min(vtx, capVertices_[i])) / 4;
            if (w < walls.size() && walls[w] >= 0 && static_cast<std::size_t>(walls[w]) < bands.size())
                band = bands[static_cast<std::size_t>(walls[w])];
        } else if (bands.size() == 4) {
            // makeBox normals: -Y = L1, +Y = L2, -X = W1, +X = W2.
            const domain::EdgeSide side = std::abs(n.y) > std::abs(n.x) ? (n.y < 0 ? domain::EdgeSide::L1 : domain::EdgeSide::L2)
                                                                          : (n.x < 0 ? domain::EdgeSide::W1 : domain::EdgeSide::W2);
            band = bands[static_cast<std::size_t>(side)];
        }
        kind = band ? SurfaceKind::BandedEdge : SurfaceKind::RawEdge;
        c = band ? *band : rawEdgeColor(p.color);
    }
    if (bends_[i]) // bent part: q and n are flat (developed); the grain follows the bend at station q.x
        grainLocal = domain::bendSectionFrame(bends_[i]->bend, bends_[i]->length, bends_[i]->thickness, q.x)
                         .applyVector(grainLocal);
    const Vec3 g = p.hasGrain ? p.world.applyVector(grainLocal) : Vec3{};
    const bool face = kind == SurfaceKind::BoardFace;
    return {f(c.r / 255.0), f(c.g / 255.0), f(c.b / 255.0), f(u),   f(v), f(g.x), f(g.y), f(g.z),
            f(static_cast<int>(kind)), face ? f(p.texture) : -1.f};
}

Scene::Buffers Scene::buildBuffers() const {
    Buffers out;
    std::size_t n = 0;
    for (bool v : valid_) n += v ? 1 : 0;
    out.vertices.reserve(n * 24);
    out.indices.reserve(n * 36);
    out.lines.reserve(n * 24);
    out.surface.reserve(n * 24);
    auto f = [](double v) { return static_cast<float>(v); };
    for (std::size_t i = 0; i < parts_.size(); ++i) {
        if (!valid_[i]) continue;
        const auto& p = parts_[i];
        const float idx = static_cast<float>(i);
        const auto& local = meshes_[i];
        const auto mesh = geometry::transformed(local, p.world);
        const auto base = static_cast<std::uint32_t>(out.vertices.size());
        for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
            const Vec3 q = mesh.positions[v], nn = mesh.normals[v];
            out.vertices.push_back({f(q.x), f(q.y), f(q.z), f(nn.x), f(nn.y), f(nn.z), idx});
            if (p.bent && v < flatPositions_[i].size())
                out.surface.push_back(surfaceOf(i, v, flatPositions_[i][v], flatNormals_[i][v]));
            else
                out.surface.push_back(surfaceOf(i, v, local.positions[v], local.normals[v]));
        }
        for (auto k : mesh.indices) out.indices.push_back(base + k);
        for (const auto& e : geometry::transformed(edges_[i], p.world)) {
            out.lines.push_back({f(e.a.x), f(e.a.y), f(e.a.z), idx});
            out.lines.push_back({f(e.b.x), f(e.b.y), f(e.b.z), idx});
        }
    }
    return out;
}

} // namespace fos::viewport
