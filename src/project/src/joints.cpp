// SPDX-License-Identifier: AGPL-3.0-only
// Joint tokens, connector defaults, the spacing rule, structural validation and lookups.
#include "fos/core/units.hpp"
#include "fos/hardware/catalog.hpp"
#include "fos/hardware/corner_joint.hpp"
#include "fos/machining/face.hpp"
#include "fos/project/joints.hpp"

#include <algorithm>
#include <cmath>

namespace fos::project {
namespace {

constexpr std::pair<ContactKind, const char*> kKinds[] = {
    {ContactKind::EdgeToFace, "EdgeToFace"}, {ContactKind::FaceToFace, "FaceToFace"}, {ContactKind::EdgeToEdge, "EdgeToEdge"}};
constexpr std::pair<ConnectorType, const char*> kTypes[] = {
    {ConnectorType::None, "None"},         {ConnectorType::Confirmat, "Confirmat"}, {ConnectorType::Dowel, "Dowel"},
    {ConnectorType::CamLock, "CamLock"},   {ConnectorType::ShelfPin, "ShelfPin"},   {ConnectorType::Screw, "Screw"}};

std::string num(double v) { return core::formatLength(v, 2); }

core::Error invalid(const std::string& message, const std::string& id) {
    return core::makeError(core::ErrorCode::InvalidArgument, message, id);
}

} // namespace

const char* toString(ContactKind kind) noexcept {
    for (const auto& [k, t] : kKinds)
        if (k == kind) return t;
    return "EdgeToFace";
}
const char* toString(ConnectorType type) noexcept {
    for (const auto& [k, t] : kTypes)
        if (k == type) return t;
    return "None";
}
std::optional<ContactKind> contactKindFromString(std::string_view text) noexcept {
    for (const auto& [k, t] : kKinds)
        if (text == t) return k;
    return std::nullopt;
}
std::optional<ConnectorType> connectorTypeFromString(std::string_view text) noexcept {
    for (const auto& [k, t] : kTypes)
        if (text == t) return k;
    return std::nullopt;
}

bool connectorSupported(ContactKind kind, ConnectorType type) noexcept {
    if (type == ConnectorType::None) return true;
    switch (kind) {
    case ContactKind::EdgeToFace: return true;
    case ContactKind::FaceToFace: return type == ConnectorType::Screw;
    case ContactKind::EdgeToEdge: return type == ConnectorType::Dowel;
    }
    return false;
}

std::string defaultHardwareId(ConnectorType type) {
    switch (type) {
    case ConnectorType::Confirmat: return hardware::ids::kConfirmat7x50;
    case ConnectorType::Dowel: return hardware::ids::kDowel8x30;
    case ConnectorType::CamLock: return hardware::ids::kCam15;
    case ConnectorType::ShelfPin: return hardware::ids::kShelfPin5;
    case ConnectorType::Screw: return kGenericScrewId;
    case ConnectorType::None: break;
    }
    return {};
}

std::string hardwareIdOf(const ConnectorSettings& s) { return s.hardwareId.empty() ? defaultHardwareId(s.type) : s.hardwareId; }

domain::HardwareDefinition genericScrewDefinition() {
    domain::HardwareDefinition d;
    d.id = domain::HardwareId(kGenericScrewId);
    d.kind = domain::HardwareKind::Screw;
    d.name = "Chipboard screw 4x30 (generic)";
    d.dimensionsVerified = false;
    d.params = {{hardware::keys::kLength, 30.0},
                {hardware::keys::kThroughDiameter, 4.5},
                {hardware::keys::kPilotDiameter, 2.5},
                {hardware::keys::kPilotExtraDepth, 2.0}};
    return d;
}

core::Result<domain::HardwareDefinition> genericJointHardware(const std::string& id) {
    if (id == kGenericScrewId) return genericScrewDefinition();
    return hardware::builtinDefinition(id);
}

int ruleOfThumbCount(double length) noexcept {
    if (!(length > 400.0)) return 2;
    return 2 + static_cast<int>(std::ceil((length - 400.0) / 300.0 - 1e-9));
}

core::Result<std::vector<double>> connectorPositions(double length, const ConnectorSettings& s) {
    if (!(length > 0) || !std::isfinite(length))
        return core::makeError(core::ErrorCode::ConstraintViolation,
                               "The contact length must be positive but is " + num(length) + " mm.");
    if (!s.positions.empty()) {
        std::vector<double> out = s.positions;
        for (const double p : out)
            if (!std::isfinite(p) || p < -core::kLengthEps || p > length + core::kLengthEps)
                return core::makeError(core::ErrorCode::ConstraintViolation,
                                       "The connector position " + num(p) + " mm lies outside the contact (0 to " +
                                           num(length) + " mm).");
        std::sort(out.begin(), out.end());
        return out;
    }
    if (!std::isfinite(s.edgeOffset) || s.edgeOffset < 0 || s.count < 0)
        return invalid("The edge offset (" + num(s.edgeOffset) + " mm) and connector count (" + std::to_string(s.count) +
                           ") must not be negative.",
                       "");
    if (!std::isfinite(s.maxSpacing) || s.maxSpacing < 0)
        return invalid("The maximum connector spacing must not be negative, got " + num(s.maxSpacing) + " mm.", "");
    int n = s.count;
    if (n == 0) {
        if (length <= 2 * s.edgeOffset + core::kLengthEps) return hardware::fastenerPositions(length, s.edgeOffset, length, 1);
        if (s.maxSpacing > 0) return hardware::fastenerPositions(length, s.edgeOffset, s.maxSpacing, 0);
        n = s.type == ConnectorType::ShelfPin ? 2 : ruleOfThumbCount(length);
    }
    // maxSpacing is irrelevant with an explicit count.
    return hardware::fastenerPositions(length, s.edgeOffset, length, n);
}

core::Result<void> validateJoint(const Joint& j) {
    const std::string& id = j.id;
    if (id.empty()) return invalid("A joint has an empty id.", id);
    for (const JointEnd* e : {&j.a, &j.b})
        if (e->item.empty() || e->part.empty())
            return invalid("Joint '" + id + "' has an end with an empty item or part id.", id);
    if (j.a.item == j.b.item && j.a.part == j.b.part)
        return invalid("Joint '" + id + "' connects part '" + j.a.part + "' with itself.", id);
    const bool aEdge = machining::isEdgeFace(j.a.face), bEdge = machining::isEdgeFace(j.b.face);
    const bool facesOk = (j.kind == ContactKind::EdgeToFace && aEdge && !bEdge) ||
                         (j.kind == ContactKind::FaceToFace && !aEdge && !bEdge) ||
                         (j.kind == ContactKind::EdgeToEdge && aEdge && bEdge);
    if (!facesOk)
        return invalid("Joint '" + id + "' of kind " + toString(j.kind) + " cannot join face " +
                           domain::toString(j.a.face) + " of '" + j.a.part + "' with face " + domain::toString(j.b.face) +
                           " of '" + j.b.part + "' (EdgeToFace needs an edge face L1/L2/W1/W2 on a and A/B on b).",
                       id);
    const ConnectorSettings& c = j.connector;
    if (!connectorSupported(j.kind, c.type))
        return invalid("Joint '" + id + "': " + toString(c.type) + " connectors are not available for " + toString(j.kind) +
                           " contacts.",
                       id);
    if (c.count < 0 || c.count > 1000)
        return invalid("Joint '" + id + "': the connector count must be 0 (automatic) to 1000, got " +
                           std::to_string(c.count) + ".",
                       id);
    if (!std::isfinite(c.edgeOffset) || c.edgeOffset < 0)
        return invalid("Joint '" + id + "': the edge offset must be >= 0 mm, got " + num(c.edgeOffset) + " mm.", id);
    if (c.positions.size() > 1000)
        return invalid("Joint '" + id + "' lists " + std::to_string(c.positions.size()) +
                           " connector positions; at most 1000 are allowed.",
                       id);
    for (const double p : c.positions)
        if (!std::isfinite(p) || p < 0)
            return invalid("Joint '" + id + "': connector position " + num(p) + " mm is negative or not finite.", id);
    if (!std::isfinite(c.maxSpacing) || c.maxSpacing < 0)
        return invalid("Joint '" + id + "': the maximum connector spacing must be >= 0 mm (0 = automatic), got " +
                           num(c.maxSpacing) + " mm.",
                       id);
    if (c.addDowels && c.type != ConnectorType::CamLock)
        return invalid("Joint '" + id + "': companion dowels go only with cam locks, not with " + toString(c.type) +
                           " connectors.",
                       id);
    if (c.addDowels && (!std::isfinite(c.dowelOffset) || c.dowelOffset <= 0))
        return invalid("Joint '" + id + "': the dowel offset must be > 0 mm, got " + num(c.dowelOffset) + " mm.", id);
    if (c.camFace != domain::Face::A && c.camFace != domain::Face::B)
        return invalid("Joint '" + id + "': the cam housing face must be A or B.", id);
    if (!(j.tolerance > 0) || j.tolerance > 50)
        return invalid("Joint '" + id + "': the contact tolerance must be > 0 and <= 50 mm, got " + num(j.tolerance) +
                           " mm.",
                       id);
    return {};
}

core::Result<std::vector<double>> companionDowelPositions(double length, const std::vector<double>& camPositions,
                                                          double dowelOffset) {
    std::vector<double> out;
    for (const double s : camPositions) {
        const double d = s <= length / 2 + core::kLengthEps ? s + dowelOffset : s - dowelOffset;
        if (d < -core::kLengthEps || d > length + core::kLengthEps)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   "The dowel beside the cam lock at " + num(s) + " mm would lie at " + num(d) +
                                       " mm, outside the contact (0 to " + num(length) + " mm); reduce the dowel offset.");
        out.push_back(d);
    }
    return out;
}

namespace {
bool sameEnds(const Joint& j, const Contact& c) {
    if (j.kind != c.kind) return false;
    if (j.a == c.a && j.b == c.b) return true;
    return c.kind != ContactKind::EdgeToFace && j.a == c.b && j.b == c.a;
}
} // namespace

const Joint* findJoint(const Project& project, const Contact& contact) {
    for (const Joint& j : project.joints)
        if (sameEnds(j, contact)) return &j;
    return nullptr;
}

const Joint* findJointById(const Project& project, const std::string& id) {
    for (const Joint& j : project.joints)
        if (j.id == id) return &j;
    return nullptr;
}

std::vector<std::string> jointsOfItem(const Project& project, const std::string& itemId) {
    std::vector<std::string> out;
    for (const Joint& j : project.joints)
        if (j.a.item == itemId || j.b.item == itemId) out.push_back(j.id);
    return out;
}

Joint jointFromContact(const Contact& contact, const ConnectorSettings& settings) {
    Joint j;
    j.kind = contact.kind;
    j.a = contact.a;
    j.b = contact.b;
    j.connector = settings;
    return j;
}

int JointOutput::connectorCount() const noexcept {
    int n = 0;
    for (const auto& i : placement.instances) n += i.quantity;
    return n;
}

int JointOutput::holeCount() const noexcept {
    int n = 0;
    for (const auto& po : placement.operations) n += static_cast<int>(po.operations.size());
    return n;
}

} // namespace fos::project
