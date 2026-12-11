// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Saved data of a PANEL JOINT ("connect details"): the user's choice of connector for one
/// contact between two panels of the project (normally free panel items). Plain value types,
/// stored in Project::joints; the connectors themselves (holes on both panels + a hardware
/// instance) are DERIVED by resolve() (joints.hpp: applyJoints). Lengths in mm.
#include "fos/domain/operation.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fos::project {

/// How two panels touch (joints.hpp: detectContacts).
enum class ContactKind {
    EdgeToFace, ///< An edge face (L1/L2/W1/W2) of panel a lies on face A/B of panel b (butt joint).
    FaceToFace, ///< Face A/B of panel a lies on face A/B of panel b.
    EdgeToEdge, ///< An edge face of panel a lies on an edge face of panel b.
};

/// Connector chosen for a joint. Supported combinations: connectorSupported() (joints.hpp).
enum class ConnectorType { None, Confirmat, Dowel, CamLock, ShelfPin, Screw };

/// Stable file / UI tokens: "EdgeToFace", "FaceToFace", "EdgeToEdge"; "None", "Confirmat",
/// "Dowel", "CamLock", "ShelfPin", "Screw".
const char* toString(ContactKind kind) noexcept;
const char* toString(ConnectorType type) noexcept;
std::optional<ContactKind> contactKindFromString(std::string_view text) noexcept;
std::optional<ConnectorType> connectorTypeFromString(std::string_view text) noexcept;

/// Default distance of the first / last connector from the ends of the contact, mm.
inline constexpr double kDefaultEdgeOffset = 50.0;
/// Default distance of a companion dowel from its cam lock (ConnectorSettings::addDowels), mm:
/// one 32 mm system pitch (a GENERIC choice).
inline constexpr double kDefaultDowelOffset = 32.0;
/// Default allowed gap / overlap between the touching surfaces, mm.
inline constexpr double kDefaultContactTolerance = 0.5;

/// One side of a joint: a part of the generated assembly of an item and one of its faces.
struct JointEnd {
    std::string item; ///< Project item id (= assembly id).
    std::string part; ///< Part id inside that assembly (a panel item: its PanelDefinition::id).
    domain::Face face = domain::Face::A;
    bool operator==(const JointEnd&) const = default;
};

struct ConnectorSettings {
    ConnectorType type = ConnectorType::Confirmat;
    /// Hardware definition id in the project library; empty = defaultHardwareId(type) (joints.hpp).
    std::string hardwareId;
    /// Number of connectors; 0 = the spacing rule of thumb (joints.hpp: ruleOfThumbCount).
    int count = 0;
    /// First / last connector from the ends of the contact (>= 0).
    double edgeOffset = kDefaultEdgeOffset;
    /// Explicit connector positions, mm from the START of the contact along its axis
    /// (Contact::origin along Contact::uAxis). Non-empty = overrides count and edgeOffset.
    std::vector<double> positions;
    /// Dowels: glued (only noted on the hardware instance; no effect on drilling).
    bool glue = false;
    /// CamLock: face (A or B) of panel a (the edge panel) that carries the cam housings.
    /// B by default (a GENERIC choice; set it to the hidden face of the panel).
    domain::Face camFace = domain::Face::B;
    /// Largest distance between neighbouring connectors, mm; 0 = not limited (the rule of
    /// thumb decides). Used only when count is 0 and positions is empty (joints.hpp:
    /// connectorPositions).
    double maxSpacing = 0;
    /// CamLock only: a dowel (defaultHardwareId(Dowel), hw.dowel_8x30) beside every cam lock,
    /// `dowelOffset` mm from it towards the middle of the contact (a common cam + dowel pattern;
    /// the dowels take the shear, the cams pull the joint tight).
    bool addDowels = false;
    double dowelOffset = kDefaultDowelOffset; ///< mm, > 0; used with addDowels.
    bool operator==(const ConnectorSettings&) const = default;
};

/// A saved joint. Roles of the ends by kind:
///  * EdgeToFace: a = the panel whose EDGE butts (a.face in L1..W2), b = the panel whose face
///    carries it (b.face A or B). Confirmat / screw heads sit on the face of b opposite b.face.
///  * FaceToFace: both faces A/B; a screw enters through a (head on the face opposite a.face).
///  * EdgeToEdge: both faces edge faces.
struct Joint {
    std::string id; ///< Unique in the project; also the id of the generated hardware instance.
    ContactKind kind = ContactKind::EdgeToFace;
    JointEnd a;
    JointEnd b;
    ConnectorSettings connector;
    /// Allowed gap / overlap of the surfaces when the joint is re-checked (> 0, <= 50).
    double tolerance = kDefaultContactTolerance;
    bool operator==(const Joint&) const = default;
};

} // namespace fos::project
