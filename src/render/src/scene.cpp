// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/scene.hpp"

#include "part_mesh.hpp"

#include <algorithm>
#include <cmath>

namespace fos::render {
using geometry::Transform;
using geometry::Vec3;

namespace {

class Builder {
public:
    explicit Builder(Scene& scene) : scene_(scene) {}

    std::uint32_t appearance(const Appearance& a) {
        for (std::size_t i = 0; i < scene_.appearances.size(); ++i)
            if (scene_.appearances[i] == a) return static_cast<std::uint32_t>(i);
        scene_.appearances.push_back(a);
        return static_cast<std::uint32_t>(scene_.appearances.size() - 1);
    }

    /// Adds a world-space triangle with a planar mapping given by world axes through `frameOrigin`.
    void add(Vec3 a, Vec3 b, Vec3 c, Vec3 normal, Vec3 uAxis, Vec3 vAxis, Vec3 frameOrigin, std::uint32_t app,
             std::uint32_t flags, float seed) {
        tris_.push_back({toV3(a), toV3(b), toV3(c)});
        TriangleShading s;
        s.normal = normalize(toV3(normal));
        s.uAxis = toV3(uAxis);
        s.vAxis = toV3(vAxis);
        s.uOffset = static_cast<float>(-geometry::dot(uAxis, frameOrigin));
        s.vOffset = static_cast<float>(-geometry::dot(vAxis, frameOrigin));
        s.appearance = app;
        s.flags = flags;
        s.seed = seed;
        scene_.shading.push_back(s);
    }

    /// Box [0,size] in frame `t` with one appearance and a planar mapping per face.
    void addBox(const Transform& t, Vec3 size, std::uint32_t app, float seed, std::uint32_t flags = 0) {
        const geometry::TriangleMesh m = geometry::makeBox(size);
        addMesh(geometry::transformed(m, t), app, seed, flags, nullptr);
    }

    /// World mesh with planar mapping by the dominant normal axis (floor: x/y; walls: along the
    /// wall / z). `interior` (optional) sets kFlagInteriorFacing.
    void addMesh(const geometry::TriangleMesh& m, std::uint32_t app, float seed, std::uint32_t flags,
                 const geometry::Aabb* interior, const std::optional<Vec3>& inward = std::nullopt) {
        for (std::size_t t = 0; t < m.triangleCount(); ++t) {
            const Vec3 a = m.positions[m.indices[3 * t]], b = m.positions[m.indices[3 * t + 1]],
                       c = m.positions[m.indices[3 * t + 2]];
            const Vec3 n = geometry::normalized(geometry::cross(b - a, c - a));
            if (geometry::length(n) < 0.5) continue; // degenerate
            Vec3 u{1, 0, 0}, v{0, 1, 0};
            if (std::abs(n.z) < 0.7) {
                u = geometry::normalized(Vec3{-n.y, n.x, 0});
                v = {0, 0, 1};
            }
            std::uint32_t f = flags;
            if (inward) {
                if (geometry::dot(n, *inward) > 0.5) f |= kFlagInteriorFacing;
            } else if (interior != nullptr) {
                const Vec3 centroid = (a + b + c) * (1.0 / 3.0);
                if (geometry::dot(n, interior->center() - centroid) > 0) f |= kFlagInteriorFacing;
            }
            add(a, b, c, n, u, v, {}, app, f, seed);
        }
    }

    std::vector<Triangle> takeTriangles() { return std::move(tris_); }

private:
    Scene& scene_;
    std::vector<Triangle> tris_;
};

float seedOf(std::size_t index) { return static_cast<float>((index * 2654435761u) % 1000u) / 1000.0f; }

Appearance handleAppearance() { return {Finish::BrushedMetal, {0.62f, 0.62f, 0.64f}, 0.3f, TextureKind::None}; }

/// Bar handle stand-in on its front: two posts at the holes and a 12 x 12 mm bar 24..36 mm in
/// front of the face, 20 mm past each hole.
void addHandle(Builder& b, const domain::Assembly& asm_, const domain::HardwareInstance& inst, std::uint32_t app,
               float seed) {
    if (inst.parts.empty()) return;
    const domain::Part* front = asm_.findPart(inst.parts.front());
    if (front == nullptr) return;
    std::vector<Vec3> holes;
    for (const domain::Operation& op : front->operations) {
        if (op.source != inst.id.str()) continue;
        if (const auto* h = std::get_if<domain::Hole>(&op.shape); h && (h->face == domain::Face::A || h->face == domain::Face::B))
            holes.push_back({h->u, h->v, 0});
    }
    // Outward face: the one facing away from the assembly centre.
    const Vec3 partCentre = front->placement.applyPoint(front->localBounds().center());
    const Vec3 zAsm = front->placement.applyVector({0, 0, 1});
    const bool outA = geometry::dot(zAsm, partCentre - asm_.bounds().center()) >= 0;
    const double faceZ = outA ? front->thickness : 0.0;
    Vec3 h1, dir{1, 0, 0};
    double spacing = 128;
    if (holes.size() >= 2) {
        h1 = holes[0];
        const Vec3 d = holes[1] - holes[0];
        spacing = geometry::length(d);
        if (spacing < 1) return;
        dir = d * (1.0 / spacing);
    } else {
        const Transform inv = front->placement.inverse();
        const Vec3 c = inv.applyPoint(inst.position);
        h1 = {c.x - spacing / 2, c.y, 0};
    }
    h1.z = faceZ;
    Vec3 out{0, 0, outA ? 1.0 : -1.0};
    if (domain::isBent(*front)) {
        // Bent front (ADR-0009): the holes are flat coordinates; map them onto the bent face.
        const Vec3 p1 = domain::bendPoint(*front, h1);
        const Vec3 p2 = domain::bendPoint(*front, h1 + dir * spacing);
        out = domain::bendVector(*front, h1.x, out);
        Vec3 d = p2 - p1;
        d = d - out * geometry::dot(d, out);
        const double dl = geometry::length(d);
        if (dl < 1) return;
        dir = d * (1.0 / dl);
        spacing = geometry::length(p2 - p1);
        h1 = p1;
    }
    const Vec3 side = geometry::cross(out, dir);
    // Handle frame (x along the holes, z outwards) -> part frame -> world.
    const Transform hf = Transform::fromAxes(dir, side, h1);
    const Transform world = asm_.placement * front->placement * hf;
    const auto box = [&](Vec3 lo, Vec3 size) { b.addBox(world * Transform::translation(lo), size, app, seed); };
    box({-5, -5, 0}, {10, 10, 24});
    box({spacing - 5, -5, 0}, {10, 10, 24});
    box({-20, -6, 24}, {spacing + 40, 12, 12});
}

} // namespace

Appearance partAppearance(const domain::Part& part, const domain::Model& model,
                          const std::map<std::string, AppearanceOverride>& overrides,
                          const std::map<std::string, std::shared_ptr<const SurfaceImage>>& images) {
    const domain::Material* m = model.findMaterial(part.material);
    Appearance a = m ? appearanceFor(*m) : Appearance{Finish::Melamine, linearFromSrgb8(160, 160, 160), 0.5f, TextureKind::None};
    if (const auto it = images.find(part.material.str()); m != nullptr && it != images.end()) a.image = it->second;
    if (const auto it = overrides.find(part.material.str()); it != overrides.end()) a = applyOverride(a, it->second);
    if (domain::isGlassPane(part) && a.finish != Finish::Glass) {
        a.finish = Finish::Glass;
        a.albedo = V3{0.92f, 0.96f, 0.94f};
        a.roughness = 0;
        a.texture = TextureKind::None;
        a.image = nullptr;
    }
    return a;
}

/// Profile parts (ADR-0010): the section's colour, with finish and texture guessed by the same
/// keyword heuristic as boards from the section's name, material and finish text. Overrides are
/// looked up by the section id.
Appearance profileAppearance(const domain::ProfilePart& part, const domain::Model& model,
                             const std::map<std::string, AppearanceOverride>& overrides) {
    domain::Material m;
    m.kind = domain::MaterialKind::Other;
    m.hasGrain = false;
    if (const domain::ProfileSection* sec = model.findProfileSection(part.section)) {
        m.name = sec->name + " " + sec->material;
        m.texture = sec->finish;
        m.color = sec->color;
    } else {
        m.color = {160, 160, 160};
    }
    Appearance a = appearanceFor(m);
    if (const auto it = overrides.find(part.section.str()); it != overrides.end()) a = applyOverride(a, it->second);
    return a;
}

Scene buildScene(const domain::Model& model, const SceneOptions& options) {
    Scene scene;
    Builder b(scene);
    geometry::Aabb furniture;
    std::size_t partIndex = 0;
    for (const domain::Assembly& asm_ : model.assemblies) {
        for (const domain::Part& part : asm_.parts) {
            const std::size_t index = partIndex++;
            if (!(part.length > 0 && part.width > 0 && part.thickness > 0)) continue;
            const Transform world = asm_.placement * part.placement;
            const domain::Material* mat = model.findMaterial(part.material);
            const Appearance board = partAppearance(part, model, options.overrides, options.images);
            const std::uint32_t boardApp = b.appearance(board);
            const bool glass = board.finish == Finish::Glass;
            const std::uint32_t rawApp = glass ? boardApp : b.appearance(rawEdgeAppearance(mat));
            const domain::Color boardColor = mat ? mat->color : domain::Color{160, 160, 160};
            std::vector<detail::PartTriangle> tris;
            if (part.shape) {
                const double tol = std::clamp(std::max(part.length, part.width) / 2000.0, 0.05, 0.5);
                auto shaped = detail::shapedTriangles(part, tol);
                if (shaped.ok()) {
                    tris = std::move(shaped.value());
                } else {
                    scene.diagnostics.push_back({core::Severity::Warning, "render.shape.fallback_box",
                                                 "The outline of part '" + part.name + "' could not be triangulated (" +
                                                     shaped.error().message + "); it is rendered as its box.",
                                                 part.id.str()});
                }
            }
            if (domain::isBent(part))
                tris = detail::bentTriangles(part, std::clamp(std::max(part.length, part.width) / 2000.0, 0.05, 0.5));
            if (tris.empty()) tris = detail::boxTriangles(part);
            const float seed = seedOf(index);
            const bool alongWidth = part.grain == domain::GrainDirection::AlongWidth;
            const Vec3 grainU = world.applyVector(alongWidth ? Vec3{0, 1, 0} : Vec3{1, 0, 0});
            const Vec3 grainV = world.applyVector(alongWidth ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
            for (const detail::PartTriangle& t : tris) {
                const Vec3 n = world.applyVector(t.normal);
                std::uint32_t app = boardApp;
                Vec3 u = grainU, v = grainV;
                Vec3 frameOrigin = world.origin;
                if (t.localFrame) {
                    // Bent part: texture along the bent length (developed station), see PartTriangle.
                    const bool swap = t.cap && alongWidth;
                    u = world.applyVector(swap ? t.widthAxis : t.lengthAxis);
                    v = world.applyVector(swap ? t.lengthAxis : t.widthAxis);
                    frameOrigin = world.applyPoint(t.uvOrigin);
                }
                if (!t.cap) {
                    if (!t.localFrame) {
                        u = world.applyVector({-t.normal.y, t.normal.x, 0});
                        v = world.applyVector({0, 0, 1});
                    }
                    if (!glass) {
                        const domain::EdgeBand* band =
                            (t.band != nullptr && t.band->has_value()) ? model.findEdgeBand(**t.band) : nullptr;
                        app = band ? b.appearance(edgeBandAppearance(*band, board, boardColor)) : rawApp;
                    }
                }
                // A picture seen from face B must not read mirrored: turn it half a turn there.
                if (t.cap && !t.localFrame && t.normal.z < 0 && board.image != nullptr) v = v * -1.0;
                b.add(world.applyPoint(t.a), world.applyPoint(t.b), world.applyPoint(t.c), n, u, v, frameOrigin, app, 0,
                      seed);
            }
            furniture.expand(part.localBounds().transformed(world));
            ++scene.partCount;
        }
        for (const domain::ProfilePart& prof : asm_.profiles) {
            const std::size_t index = partIndex++;
            const geometry::Rect2 sb = domain::sectionBounds(prof.outline);
            const double size = std::max(sb.max.x - sb.min.x, sb.max.y - sb.min.y);
            auto tris = detail::profileTriangles(prof, std::clamp(size / 1000.0, 0.02, 0.5));
            if (!tris) {
                scene.diagnostics.push_back({core::Severity::Warning, "render.profile.skipped",
                                             "Profile '" + prof.name + "' could not be meshed (" + tris.error().message +
                                                 "); it is not rendered.",
                                             prof.id.str()});
                continue;
            }
            const Transform world = asm_.placement * prof.placement;
            const std::uint32_t app = b.appearance(profileAppearance(prof, model, options.overrides));
            const float seed = seedOf(index);
            for (const detail::PartTriangle& t : tris.value()) {
                // Texture u along the profile length on the walls; the section plane on the caps.
                const Vec3 u = world.applyVector(t.cap ? Vec3{0, 1, 0} : Vec3{1, 0, 0});
                const Vec3 v = world.applyVector(t.cap ? Vec3{0, 0, 1} : geometry::cross(t.normal, Vec3{1, 0, 0}));
                b.add(world.applyPoint(t.a), world.applyPoint(t.b), world.applyPoint(t.c), world.applyVector(t.normal),
                      u, v, world.origin, app, 0, seed);
            }
            furniture.expand(prof.localBounds().transformed(world));
            ++scene.partCount;
        }
        // Light strip candidates under wall cabinets (assembly bottom above 1200 mm).
        const geometry::Aabb ab = asm_.bounds();
        const geometry::Aabb wb = ab.transformed(asm_.placement);
        if (!ab.empty() && wb.min.z > 1200.0 && ab.size().x > 120.0 && ab.size().y > 100.0) {
            const Vec3 corner{ab.min.x + 40, ab.min.y + 40, ab.min.z - 1};
            const Vec3 eu{0, 20, 0}, ev{ab.size().x - 80, 0, 0};
            scene.stripLights.push_back({toV3(asm_.placement.applyPoint(corner)), toV3(asm_.placement.applyVector(eu)),
                                         toV3(asm_.placement.applyVector(ev))});
        }
        if (options.hardware) {
            const std::uint32_t app = b.appearance(handleAppearance());
            for (const domain::HardwareInstance& inst : asm_.hardware) {
                const domain::HardwareDefinition* def = model.findHardware(inst.definition);
                if (def != nullptr && def->kind == domain::HardwareKind::Handle) addHandle(b, asm_, inst, app, 0.5f);
            }
        }
    }
    scene.hasFurniture = !furniture.empty();
    if (scene.hasFurniture) {
        scene.furnitureMin = toV3(furniture.min);
        scene.furnitureMax = toV3(furniture.max);
    }

    // Room.
    bool hasFloor = false;
    geometry::Aabb roomBounds;
    for (const ExtraSolid& s : options.roomSolids) roomBounds.expand(geometry::bounds(s.mesh));
    if (!options.roomSolids.empty()) scene.roomInterior = options.roomInterior ? *options.roomInterior : roomBounds;
    std::size_t solidIndex = 0;
    for (const ExtraSolid& s : options.roomSolids) {
        Appearance a = s.appearance ? *s.appearance
                       : s.kind == SolidKind::Floor ? options.finish.floor
                       : s.kind == SolidKind::Ceiling ? options.finish.ceiling
                                                      : options.finish.wall;
        hasFloor = hasFloor || s.kind == SolidKind::Floor;
        scene.hasCeiling = scene.hasCeiling || s.kind == SolidKind::Ceiling;
        const geometry::Aabb* interior = scene.roomInterior ? &*scene.roomInterior : nullptr;
        b.addMesh(s.mesh, b.appearance(a), seedOf(1000 + solidIndex++), s.room ? kFlagRoom : 0u, interior, s.inward);
    }
    if (options.defaultFloor) {
        // Ground slab. With a room floor it lies 60 mm lower (outdoor paving seen through the
        // windows and around the walls), otherwise its top is the floor at z = 0.
        geometry::Aabb f = furniture.empty() ? geometry::Aabb{{-500, -500, 0}, {500, 500, 0}} : furniture;
        if (scene.roomInterior) f.expand(*scene.roomInterior);
        const double margin = 6000, top = hasFloor ? -60.0 : 0.0;
        const Vec3 lo{f.min.x - margin, f.min.y - margin, top - 20}, size{f.size().x + 2 * margin, f.size().y + 2 * margin, 20};
        const Appearance paving{Finish::Matte, {0.30f, 0.29f, 0.27f}, 1.0f, TextureKind::Concrete};
        b.addBox(Transform::translation(lo), size, b.appearance(hasFloor ? paving : options.finish.floor), 0.37f);
    }
    scene.bvh.build(b.takeTriangles());
    return scene;
}

} // namespace fos::render
