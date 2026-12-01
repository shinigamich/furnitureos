// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/joint_commands.hpp"

#include "fos/core/units.hpp"
#include "fos/project/resolve.hpp"

#include <algorithm>
#include <set>

namespace fos::project {
namespace {

bool sameEnds(const Joint& x, const Joint& y) {
    if (x.kind != y.kind) return false;
    if (x.a == y.a && x.b == y.b) return true;
    return x.kind != ContactKind::EdgeToFace && x.a == y.b && x.b == y.a;
}

/// Item ids in project order.
std::vector<std::string> ordered(const Project& p, const std::set<std::string>& ids) {
    std::vector<std::string> out;
    for (const Item& i : p.items)
        if (ids.count(i.id()) != 0) out.push_back(i.id());
    return out;
}

/// Upserts one joint; records touched items and whether the library changed.
core::Result<void> upsert(Project& p, Joint joint, std::set<std::string>& touched, bool& libraries) {
    for (const JointEnd* e : {&joint.a, &joint.b})
        if (p.findItem(e->item) == nullptr)
            return core::makeError(core::ErrorCode::NotFound,
                                   "The project has no furniture item \"" + e->item + "\" for the joint.", e->item);
    Joint* target = nullptr;
    if (joint.id.empty()) {
        for (Joint& j : p.joints)
            if (sameEnds(j, joint)) target = &j;
        joint.id = target != nullptr ? target->id : newJointId(p);
    } else {
        for (Joint& j : p.joints)
            if (j.id == joint.id) target = &j;
    }
    if (auto v = validateJoint(joint); !v) return v.error();
    for (const Joint& j : p.joints)
        if (&j != target && sameEnds(j, joint))
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Joint '" + j.id + "' already connects these two faces; edit or remove it first.",
                                   j.id);
    if (joint.connector.type != ConnectorType::None) {
        const std::string hw = hardwareIdOf(joint.connector);
        const bool present = std::any_of(p.libraries.hardware.begin(), p.libraries.hardware.end(),
                                         [&](const domain::HardwareDefinition& d) { return d.id.str() == hw; });
        if (!present) {
            auto def = genericJointHardware(hw);
            if (!def)
                return core::makeError(core::ErrorCode::NotFound,
                                       "Joint '" + joint.id + "' uses hardware '" + hw +
                                           "', which is neither in the library nor a built-in generic fitting.",
                                       hw);
            p.libraries.hardware.push_back(def.value());
            libraries = true;
        }
    }
    touched.insert(joint.a.item);
    touched.insert(joint.b.item);
    if (target != nullptr) *target = std::move(joint);
    else p.joints.push_back(std::move(joint));
    return {};
}

Affected affected(const Project& p, const std::set<std::string>& touched, bool libraries) {
    Affected a;
    a.items = ordered(p, touched);
    a.libraries = libraries;
    return a;
}

} // namespace

std::string newJointId(const Project& project) {
    std::set<std::string> used;
    for (const Joint& j : project.joints) used.insert(j.id);
    for (int n = 1;; ++n) {
        std::string id = "joint." + std::to_string(n);
        if (used.count(id) == 0) return id;
    }
}

namespace commands {

Command setJoint(Joint joint) {
    const std::string a = joint.a.item, b = joint.b.item;
    Command c;
    c.label = {"Connect {0} and {1}", {a, b}};
    c.apply = [joint = std::move(joint)](Project& p) -> core::Result<Affected> {
        std::set<std::string> touched;
        bool libs = false;
        if (auto r = upsert(p, joint, touched, libs); !r) return r.error();
        return affected(p, touched, libs);
    };
    return c;
}

Command setJoints(std::vector<Joint> joints) {
    Command c;
    c.label = {"Connect panels ({0} joints)", {std::to_string(joints.size())}};
    c.apply = [joints = std::move(joints)](Project& p) -> core::Result<Affected> {
        std::set<std::string> touched;
        bool libs = false;
        for (const Joint& j : joints)
            if (auto r = upsert(p, j, touched, libs); !r) return r.error();
        return affected(p, touched, libs);
    };
    return c;
}

Command removeJoint(std::string jointId) {
    Command c;
    c.label = {"Remove joint {0}", {jointId}};
    c.apply = [jointId](Project& p) -> core::Result<Affected> {
        const auto it = std::find_if(p.joints.begin(), p.joints.end(), [&](const Joint& j) { return j.id == jointId; });
        if (it == p.joints.end())
            return core::makeError(core::ErrorCode::NotFound, "The project has no joint \"" + jointId + "\".", jointId);
        std::set<std::string> touched{it->a.item, it->b.item};
        p.joints.erase(it);
        return affected(p, touched, false);
    };
    return c;
}

Command autoConnect(std::vector<std::string> itemIds, ConnectorSettings settings, double tolerance) {
    Command c;
    c.label = {"Connect panels with {0}", {toString(settings.type)}};
    c.apply = [itemIds = std::move(itemIds), settings, tolerance](Project& p) -> core::Result<Affected> {
        auto resolved = resolve(p);
        if (!resolved) return resolved.error();
        ContactOptions options;
        options.tolerance = tolerance;
        options.items = itemIds;
        std::set<std::string> touched;
        bool libs = false;
        int connected = 0;
        for (const Contact& contact : detectContacts(p, resolved.value().model, options)) {
            if (!connectorSupported(contact.kind, settings.type)) continue;
            Joint j = jointFromContact(contact, settings);
            j.tolerance = tolerance;
            if (auto r = upsert(p, std::move(j), touched, libs); !r) return r.error();
            ++connected;
        }
        if (connected == 0)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   std::string("No contact between the panels can take ") + toString(settings.type) +
                                       " connectors (contact tolerance " + core::formatLength(tolerance, 2) + " mm).");
        return affected(p, touched, libs);
    };
    return c;
}

} // namespace commands
} // namespace fos::project
