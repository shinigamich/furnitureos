// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/diagnostic.hpp"
#include "fos/domain/model.hpp"
#include "fos/geometry/mesh.hpp"
#include "fos/render/appearance.hpp"
#include "fos/render/bvh.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// The renderer's scene: every visible surface as triangles in the PROJECT frame (mm), each with
/// an appearance and a planar (u, v) mapping in mm. Built from a resolved domain::Model plus
/// optional room solids; derived presentation data only.
namespace fos::render {

/// Kind of a non-furniture solid (room geometry).
enum class SolidKind { Floor, Wall, Ceiling, Other };

/// A closed triangle mesh in the project frame, e.g. a wall with its window openings.
struct ExtraSolid {
    SolidKind kind = SolidKind::Other;
    geometry::TriangleMesh mesh; ///< Project frame, mm, outward CCW triangles.
    std::optional<Appearance> appearance; ///< nullopt = the SceneOptions default for `kind`.
    /// Unit direction into the room seen from this solid (e.g. -outward normal of a wall, +Z for
    /// the floor): triangles whose normal points within 60 degrees of it face the interior.
    /// nullopt = decided by the room interior centre (SceneOptions::roomInterior).
    std::optional<geometry::Vec3> inward;
    /// Room geometry (kFlagRoom: seen by the camera only from the room side). False for e.g.
    /// furniture-like extra objects.
    bool room = true;
};

/// Surface finishes of the room (UI choices).
struct RoomFinish {
    Appearance floor{Finish::Melamine, {0.55f, 0.52f, 0.48f}, 0.35f, TextureKind::Tiles};
    Appearance wall{Finish::Matte, {0.80f, 0.78f, 0.74f}, 1.0f, TextureKind::None};
    Appearance ceiling{Finish::Matte, {0.85f, 0.85f, 0.84f}, 1.0f, TextureKind::None};
};

struct SceneOptions {
    /// Appearance overrides by material id (domain::Material::id).
    std::map<std::string, AppearanceOverride> overrides;
    /// Pictures of board materials by material id (see SurfaceImage). Applied before the
    /// overrides; board faces and matching edge bands show them.
    std::map<std::string, std::shared_ptr<const SurfaceImage>> images;
    /// Room geometry (floor, walls with openings, ceiling), project frame.
    std::vector<ExtraSolid> roomSolids;
    /// Interior of the room (inner wall faces, floor to ceiling), when known: used to decide which
    /// side of a wall the camera may see through and to place the ceiling lights. When nullopt
    /// and room solids exist, the bounding box of the solids is used.
    std::optional<geometry::Aabb> roomInterior;
    RoomFinish finish;
    /// Adds a ground slab (20 mm thick, 6 m beyond the furniture and room on every side): its top
    /// is the floor at z = 0 (finish.floor) when no solid of kind Floor is given, otherwise it
    /// lies at z = -60 as grey outdoor paving around the room.
    bool defaultFloor = true;
    /// Draw stand-ins for hardware: bar handles (HardwareKind::Handle) as a bar on two posts.
    bool hardware = true;
};

/// Bit flags of a scene triangle.
enum TriangleFlags : std::uint32_t {
    kFlagRoom = 1u,           ///< Room geometry: the camera sees it only from the room interior.
    kFlagInteriorFacing = 2u, ///< Room triangle whose front faces the room interior.
};

/// Shading data of one triangle.
struct TriangleShading {
    V3 normal;        ///< Unit geometric normal (outward; CCW corners).
    V3 uAxis;         ///< u = dot(p, uAxis) + uOffset (mm).
    float uOffset = 0;
    V3 vAxis;
    float vOffset = 0;
    std::uint32_t appearance = 0; ///< Index into Scene::appearances.
    std::uint32_t flags = 0;
    float seed = 0;   ///< Per part/solid texture decorrelation.
};

/// Light strip candidate under a wall cabinet (used by the Evening preset): a rectangle facing
/// down, project frame.
struct StripLight {
    V3 corner, edgeU, edgeV;
};

struct Scene {
    Bvh bvh;
    std::vector<TriangleShading> shading; ///< Same order as the BVH input triangles.
    std::vector<Appearance> appearances;
    V3 furnitureMin{0, 0, 0}, furnitureMax{0, 0, 0}; ///< Bounds of the furniture (no room).
    bool hasFurniture = false;
    std::optional<geometry::Aabb> roomInterior;   ///< Set when room solids were given.
    bool hasCeiling = false;
    std::vector<StripLight> stripLights;
    /// Parts that could not be meshed exactly (drawn as their box), by part id.
    std::vector<core::Diagnostic> diagnostics;
    std::size_t partCount = 0;
};

/// Builds the scene: every part of every assembly as its real shape (boxes, or contoured
/// outlines extruded with their cut-outs; chord tolerance clamp(max(L, W) / 2000, 0.05, 0.5) mm)
/// transformed by Assembly::placement * Part::placement; faces A/B use the part's grain
/// direction for u; banded edges use the band colour, raw edges the board core colour.
/// Never fails: unmeshable contours fall back to the box with a diagnostic
/// `render.shape.fallback_box`.
Scene buildScene(const domain::Model& model, const SceneOptions& options);

/// Appearance used for a part (material lookup + overrides; glass panes are always Glass).
Appearance partAppearance(const domain::Part& part, const domain::Model& model,
                          const std::map<std::string, AppearanceOverride>& overrides,
                          const std::map<std::string, std::shared_ptr<const SurfaceImage>>& images = {});

} // namespace fos::render
