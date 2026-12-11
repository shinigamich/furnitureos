// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/result.hpp"
#include "fos/domain/model.hpp"
#include "fos/formats/json.hpp"

#include <cstddef>
#include <string_view>

/// JSON codecs of the domain types. The schema of every type is documented in
/// src/formats/README.md ("Codec schemas") and is public file-format documentation.
///
/// Encoding (`toJson`) always writes every known key, lengths in mm, enumerations as
/// the stable tokens of enums.hpp.
///
/// Decoding (`...FromJson`) is strict: wrong types, out-of-range numbers, unknown
/// enumeration tokens, missing required keys and duplicate ids are errors
/// (ErrorCode::ParseError). The message starts with a JSON-pointer-like location, e.g.
/// "/assemblies/0/parts/3/length: expected a positive number, got -5"; Error::context
/// holds the location alone. `path` is the location of the decoded value inside its
/// document and only prefixes messages.
///
/// UNKNOWN KEYS are never dropped silently:
///  * Material, EdgeBand, HardwareDefinition and Part keep an unknown key `k` in their
///    `custom` map as `custom["json:k"] = <compact JSON text of the value>`, and toJson
///    writes it back as the top-level key `k`.
///  * Color, Transform, HardwareInstance, Operation, Assembly and Model have no such
///    map: an unknown key is an error naming the key and the allowed keys.
///
/// PART SHAPES (ADR-0008): a part with `shape` gets a "shape" object
/// {"outer": [vertex...], "cutouts": [[vertex...]...], "outerEdges": [null | band id...]},
/// vertex = {"x", "y"[, "bulge"]} ("bulge" omitted when 0, optional on load, default 0).
/// Rectangular parts (no shape) are written exactly as before, without the key. Decoding
/// validates the shape: geometry::validateContour for every contour, outer contour
/// counter-clockwise with bounding box [0,length]x[0,width] (kShapeBoundsTolerance),
/// cut-outs strictly inside the outer contour and disjoint from each other, `outerEdges`
/// empty or one entry per outer segment, `edges` empty, and the limits above.
namespace fos::formats {

/// Prefix of `custom` entries that carry preserved unknown JSON keys. Reserved: do not
/// use it for user-defined properties.
inline constexpr std::string_view kUnknownKeyPrefix = "json:";

/// Limits of a part shape (`Part::shape`, ADR-0008) accepted by the codec and by the OBJ
/// export. Larger shapes are rejected (ParseError naming the limit) before they are built:
/// contour validation is O(n^2) in the number of segments.
inline constexpr std::size_t kMaxContourVertices = 10000; ///< Per contour (outer or one cut-out).
inline constexpr std::size_t kMaxShapeCutouts = 1000;     ///< Cut-outs per part.
inline constexpr std::size_t kMaxShapeVertices = 20000;   ///< Outer contour + all cut-outs of one part.
/// Tolerance (mm) of the check that the outer contour's exact bounding box equals
/// [0, length] x [0, width].
inline constexpr double kShapeBoundsTolerance = 1e-6;

Json toJson(const domain::Color& color);              ///< "#RRGGBB" (upper-case hex).
Json toJson(const geometry::Transform& placement);    ///< {"origin","xAxis","yAxis","zAxis"} arrays, mm.
Json toJson(const domain::Material& material);
Json toJson(const domain::EdgeBand& edgeBand);
Json toJson(const domain::HardwareDefinition& definition);
Json toJson(const domain::HardwareInstance& instance);
Json toJson(const domain::Operation& operation);       ///< Tagged with "type": "hole" | "groove" | "pocket".
Json toJson(const domain::Part& part);
Json toJson(const domain::Assembly& assembly);
Json toJson(const domain::Model& model);

core::Result<domain::Color> colorFromJson(const Json& json, std::string_view path = "");
/// Fails unless the axes form a proper rotation (geometry::Transform::isRigid, eps 1e-9).
core::Result<geometry::Transform> transformFromJson(const Json& json, std::string_view path = "");
core::Result<domain::Material> materialFromJson(const Json& json, std::string_view path = "");
core::Result<domain::EdgeBand> edgeBandFromJson(const Json& json, std::string_view path = "");
core::Result<domain::HardwareDefinition> hardwareDefinitionFromJson(const Json& json, std::string_view path = "");
core::Result<domain::HardwareInstance> hardwareInstanceFromJson(const Json& json, std::string_view path = "");
core::Result<domain::Operation> operationFromJson(const Json& json, std::string_view path = "");
core::Result<domain::Part> partFromJson(const Json& json, std::string_view path = "");
core::Result<domain::Assembly> assemblyFromJson(const Json& json, std::string_view path = "");
core::Result<domain::Model> modelFromJson(const Json& json, std::string_view path = "");

/// PROFILES (ADR-0010). A section is {"id", "name", "manufacturer", "code", "supplier",
/// "material", "finish", "outline", "stockLength", "pricePerMetre", "color"[, "custom"]};
/// "outline" = {"outer": [vertex...], "holes": [[vertex...]...]} ("holes" written only when not
/// empty). A profile part is {"id", "name", "section", "outline", "length", "placement"
/// [, "startCut"][, "endCut"][, "custom"]}; an end cut {"angle"[, "plane": "width" | "height"]}
/// is written only when it is not square ("plane" only when "height"). Unknown keys of sections
/// and profile parts are kept in `custom` like those of materials. Decoding validates the outline
/// (domain::validateProfileOutline) and the part (domain::validateProfilePart). A model writes
/// "profileSections" and an assembly "profiles" only when not empty.
inline constexpr std::size_t kMaxProfileHoles = 100; ///< Holes per section outline.

Json toJson(const domain::ProfileOutline& outline);
Json toJson(const domain::ProfileSection& section);
Json toJson(const domain::ProfilePart& profile);
core::Result<domain::ProfileOutline> profileOutlineFromJson(const Json& json, std::string_view path = "");
core::Result<domain::ProfileSection> profileSectionFromJson(const Json& json, std::string_view path = "");
core::Result<domain::ProfilePart> profilePartFromJson(const Json& json, std::string_view path = "");
/// End cut {"angle"[, "plane": "height"]} (plane "width" is the default and not written).
Json toJson(const domain::ProfileEndCut& cut);
core::Result<domain::ProfileEndCut> profileEndCutFromJson(const Json& json, std::string_view path = "");

/// BENT PANELS (ADR-0009): a part with `bend` gets a "bend" object {"radius", "angle",
/// "direction": "a" | "b", "radiusOn": "inner" | "neutral" | "outer", "developedOn": "inner" |
/// "neutral" | "outer", "straightBefore"}; every key is written (lossless), only "radius" and
/// "angle" are required on load (defaults: "a", "inner", "neutral", 0). Flat parts are written
/// exactly as before, without the key. Decoding checks domain::checkBend against the part's
/// length and thickness and refuses a bend together with a "shape".
Json toJson(const domain::PartBend& bend);
core::Result<domain::PartBend> bendFromJson(const Json& json, std::string_view path = "");

/// toJson(model) followed by a decode of the result. Fails (with the decoder's message)
/// when the model holds values the format cannot represent or would reject on load —
/// NaN/infinite numbers, non-positive sizes, non-rigid placements, duplicate ids, ... —
/// so that a file that cannot be read back is never written.
core::Result<Json> modelToJsonChecked(const domain::Model& model);

} // namespace fos::formats
