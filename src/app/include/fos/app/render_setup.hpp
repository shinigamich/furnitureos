// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Render workspace view-model (widget-free): the per-material appearance overrides stored in the
/// project, the room solids of the project converted to renderer solids, and the translated
/// texts of the renderer's choices. The path tracer itself is `fos::render` (Qt-free).
#include "fos/project/commands.hpp"
#include "fos/render/renderer.hpp"
#include "fos/render/scene.hpp"

#include <QCoreApplication>
#include <QString>

#include <map>
#include <optional>
#include <string>

namespace fos::app {

/// Payload key of the overrides in Project::extra. Written only when at least one material has an
/// override, so projects without overrides stay byte-identical. JSON:
///   "renderMaterials": { "<material id>": { "color": "#RRGGBB", "roughness": 0.3,
///                                            "texture": "wood", "finish": "lacquer" }, ... }
/// Every field is optional (only the set fields are written).
inline constexpr const char* kRenderMaterialsKey = "renderMaterials";

using RenderOverrides = std::map<std::string, render::AppearanceOverride>;

/// Overrides stored in the project (empty when the key is missing). Malformed entries fail with
/// InvalidArgument naming the material id and the field.
core::Result<RenderOverrides> renderOverrides(const project::Project& project);
/// JSON of the overrides (empty overrides are skipped).
formats::Json renderOverridesToJson(const RenderOverrides& overrides);
/// Parses the JSON written by renderOverridesToJson().
core::Result<RenderOverrides> renderOverridesFromJson(const formats::Json& json);

/// One undoable command replacing the override of `materialId` (nullopt or an empty override =
/// remove it; the payload key is removed with the last override). Label "Change render appearance
/// of {0}" with the material name. Fails with NotFound for a material that is not in the library.
project::Command setRenderOverrideCommand(const std::string& materialId,
                                          std::optional<render::AppearanceOverride> appearance);

/// Room of the project as renderer solids: floor, walls (with openings cut out), ceiling and
/// skirting from project::roomSolids(); window openings become a 6 mm glass pane in the middle of
/// the wall, door openings stay open. Finishes follow the room colours and names through the
/// same keyword heuristic as materials ("Oak parquet" -> wood, "brick" -> brick); floors without a
/// keyword get tiles, walls and ceiling matte paint. Empty without a (valid) room.
std::vector<render::ExtraSolid> renderRoomSolids(const project::Project& project);
/// Interior of the room (plan bounds of the interior ring, floor to ceiling height or
/// project::kDefaultRoomHeight); nullopt without a valid room.
std::optional<geometry::Aabb> renderRoomInterior(const project::Project& project);

/// Everything buildScene() needs from the project: overrides (malformed ones ignored), room solids
/// and interior.
render::SceneOptions renderSceneOptions(const project::Project& project);

/// Translated captions of the renderer's choices.
class RenderText {
    Q_DECLARE_TR_FUNCTIONS(fos::app::RenderText)
public:
    static QString preset(render::LightPreset p);
    static QString texture(render::TextureKind t);
    static QString finish(render::Finish f);
    /// "1280 × 720 (HD)" etc.
    static QString resolution(render::ResolutionPreset r);
};

} // namespace fos::app
