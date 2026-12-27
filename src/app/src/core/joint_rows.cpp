// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/joint_rows.hpp"
#include "fos/app/engine_text.hpp"

#include "fos/app/parameter_rows.hpp"
#include "fos/core/units.hpp"

#include <QCoreApplication>
#include <QStringList>

#include <algorithm>

namespace fos::app {
namespace {

class JointText {
    Q_DECLARE_TR_FUNCTIONS(JointText)
};

using project::ConnectorType;
using project::ContactKind;

QString name(const std::string& n, const std::string& id) { return QString::fromStdString(n.empty() ? id : n); }
QString mm(double v) { return QString::fromStdString(core::formatLength(v, 1)); }

} // namespace

QString connectorTypeText(ConnectorType type) {
    switch (type) {
    case ConnectorType::None: return JointText::tr("None");
    case ConnectorType::Confirmat: return JointText::tr("Confirmat");
    case ConnectorType::Dowel: return JointText::tr("Dowels");
    case ConnectorType::CamLock: return JointText::tr("Cam lock");
    case ConnectorType::ShelfPin: return JointText::tr("Shelf pins");
    case ConnectorType::Screw: return JointText::tr("Screws");
    }
    return {};
}

QString contactKindText(ContactKind kind) {
    switch (kind) {
    case ContactKind::EdgeToFace: return JointText::tr("Edge to face");
    case ContactKind::FaceToFace: return JointText::tr("Face to face");
    case ContactKind::EdgeToEdge: return JointText::tr("Edge to edge");
    }
    return {};
}

std::vector<ConnectorType> connectorChoices(ContactKind kind) {
    std::vector<ConnectorType> out;
    for (auto t : {ConnectorType::None, ConnectorType::Confirmat, ConnectorType::Dowel, ConnectorType::CamLock,
                   ConnectorType::ShelfPin, ConnectorType::Screw})
        if (project::connectorSupported(kind, t)) out.push_back(t);
    return out;
}

ConnectorType suggestedConnector(ContactKind kind) noexcept {
    switch (kind) {
    case ContactKind::EdgeToFace: return ConnectorType::Confirmat;
    case ContactKind::FaceToFace: return ConnectorType::Screw;
    case ContactKind::EdgeToEdge: return ConnectorType::Dowel;
    }
    return ConnectorType::None;
}

std::vector<JointRow> jointRows(const project::Project& project, const project::Resolved& resolved,
                                const std::vector<std::string>& items, double tolerance) {
    std::vector<JointRow> rows;
    for (auto& c : project::detectContacts(project, resolved.model, {tolerance, items})) {
        JointRow row;
        row.panelA = name(c.aName, c.a.part);
        row.panelB = name(c.bName, c.b.part);
        if (const project::Joint* j = project::findJoint(project, c)) {
            row.jointId = j->id;
            row.settings = j->connector;
        } else {
            row.settings.type = suggestedConnector(c.kind);
        }
        row.description = JointText::tr("%1: %2 of '%3' on %4 of '%5', %6 × %7 mm")
                              .arg(contactKindText(c.kind), QString::fromLatin1(domain::toString(c.a.face)), row.panelA,
                                   QString::fromLatin1(domain::toString(c.b.face)), row.panelB, mm(c.length), mm(c.width));
        row.contact = std::move(c);
        rows.push_back(std::move(row));
    }
    return rows;
}

project::Joint rowJoint(const JointRow& row, ConnectorType type, double tolerance) {
    project::ConnectorSettings s = row.settings;
    if (s.type != type) {
        s.type = type;
        s.hardwareId.clear(); // the default fitting of the new type
    }
    project::Joint j = project::jointFromContact(row.contact, s);
    j.id = row.jointId.value_or("");
    j.tolerance = tolerance;
    return j;
}

JointPreview previewJoint(const project::Resolved& resolved, const project::Joint& joint) {
    JointPreview p;
    project::Joint probe = joint;
    if (probe.id.empty()) probe.id = "preview";
    auto r = project::evaluateJoint(resolved.model, probe);
    if (!r) {
        // A fitting missing from the library is added by the command; preview with the generic one.
        if (r.error().context == "project.joint.hardware_missing") {
            if (auto def = project::genericJointHardware(project::hardwareIdOf(joint.connector))) {
                domain::Model model = resolved.model;
                model.hardwareCatalog.push_back(def.value());
                r = project::evaluateJoint(model, probe);
            }
        }
        if (!r) {
            p.problem = engineText(r.error().message);
            return p;
        }
    }
    p.connectors = r.value().connectorCount();
    p.holes = r.value().holeCount();
    return p;
}

QString previewText(const JointPreview& preview) {
    if (!preview.problem.isEmpty()) return preview.problem;
    return JointText::tr("%n connector(s)", nullptr, preview.connectors) + QStringLiteral(", ") +
           JointText::tr("%n hole(s)", nullptr, preview.holes);
}

std::optional<project::Command> applyJointRows(const std::vector<JointRow>& rows, const std::vector<ConnectorType>& types,
                                               double tolerance) {
    std::vector<project::Joint> joints;
    for (std::size_t i = 0; i < rows.size() && i < types.size(); ++i) {
        if (types[i] == ConnectorType::None && !rows[i].jointId) continue;
        joints.push_back(rowJoint(rows[i], types[i], tolerance));
    }
    if (joints.empty()) return std::nullopt;
    return project::commands::setJoints(std::move(joints));
}

std::vector<ItemJointRow> itemJointRows(const project::Project& project, const project::Resolved* resolved,
                                        const std::string& itemId) {
    std::vector<ItemJointRow> out;
    for (const project::Joint& j : project.joints) {
        if (j.a.item != itemId && j.b.item != itemId) continue;
        const bool isA = j.a.item == itemId;
        const project::JointEnd& other = isA ? j.b : j.a;
        const project::Item* otherItem = project.findItem(other.item);
        ItemJointRow row;
        row.jointId = j.id;
        row.otherItem = other.item;
        row.text = JointText::tr("%1 with '%2' (%3 on %4)")
                       .arg(connectorTypeText(j.connector.type),
                            otherItem ? QString::fromStdString(otherItem->name()) : QString::fromStdString(other.item),
                            QString::fromLatin1(domain::toString(j.a.face)), QString::fromLatin1(domain::toString(j.b.face)));
        if (resolved != nullptr)
            for (const auto& d : resolved->diagnostics)
                if (d.entityId == j.id && d.code.rfind("project.joint.", 0) == 0) row.status = engineText(d.message);
        out.push_back(std::move(row));
    }
    return out;
}

JointPatternInput jointPatternInput(const project::Joint& joint) {
    const project::ConnectorSettings& s = joint.connector;
    JointPatternInput in;
    in.type = s.type;
    in.count = s.count;
    in.edgeOffset = s.edgeOffset;
    in.maxSpacing = s.maxSpacing;
    QStringList parts;
    for (double p : s.positions) parts << QString::fromStdString(core::formatLength(p, 3));
    in.positions = parts.join(QStringLiteral("; "));
    in.addDowels = s.addDowels;
    in.dowelOffset = s.dowelOffset;
    return in;
}

core::Result<project::Joint> editedJoint(const project::Joint& joint, const JointPatternInput& input) {
    project::Joint j = joint;
    project::ConnectorSettings& s = j.connector;
    if (s.type != input.type) {
        s.type = input.type;
        s.hardwareId.clear(); // the default fitting of the new type
    }
    s.count = input.count;
    s.edgeOffset = input.edgeOffset;
    s.maxSpacing = input.maxSpacing;
    s.positions.clear();
    const QString list = input.positions.trimmed();
    if (!list.isEmpty()) {
        const QStringList parts = list.split(QLatin1Char(';'));
        for (int i = 0; i < parts.size(); ++i) {
            const auto v = parsePlainNumber(parts[i].trimmed());
            if (!v)
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       JointText::tr("Position %1 (“%2”) is not a distance in mm; separate the positions "
                                                     "with “;”.")
                                           .arg(i + 1)
                                           .arg(parts[i].trimmed())
                                           .toStdString());
            s.positions.push_back(*v);
        }
    }
    s.addDowels = input.type == ConnectorType::CamLock && input.addDowels;
    s.dowelOffset = input.dowelOffset;
    if (auto r = project::validateJoint(j); !r) return r.error();
    return j;
}

core::Result<project::Command> jointPatternCommand(const project::Project& project, const std::string& jointId,
                                                   const JointPatternInput& input) {
    const auto it = std::find_if(project.joints.begin(), project.joints.end(),
                                 [&](const project::Joint& j) { return j.id == jointId; });
    if (it == project.joints.end())
        return core::makeError(core::ErrorCode::NotFound, "There is no joint '" + jointId + "' in the project.", jointId);
    auto joint = editedJoint(*it, input);
    if (!joint) return joint.error();
    return project::commands::setJoint(std::move(joint).value());
}

std::vector<ConnectorType> replaceableConnectors() {
    return {ConnectorType::Confirmat, ConnectorType::Dowel, ConnectorType::CamLock, ConnectorType::ShelfPin,
            ConnectorType::Screw};
}

QString connectorUsageText(const project::Project& project, ConnectorType type, const std::vector<std::string>& items) {
    const auto inScope = [&](const std::string& id) {
        return items.empty() || std::find(items.begin(), items.end(), id) != items.end();
    };
    int joints = 0;
    for (const project::Joint& j : project.joints)
        if (j.connector.type == type && (inScope(j.a.item) || inScope(j.b.item))) ++joints;
    int cabinets = 0;
    const auto fastener = type == ConnectorType::Confirmat ? furniture::JointFastener::Confirmat
                          : type == ConnectorType::Dowel   ? furniture::JointFastener::Dowel
                                                           : furniture::JointFastener::None;
    if (fastener != furniture::JointFastener::None)
        for (const project::Item& item : project.items) {
            const furniture::CabinetDefinition* cab = item.cabinet();
            if (cab == nullptr || !inScope(item.id())) continue;
            const auto& o = cab->construction;
            bool uses = o.topFastener == fastener || o.bottomFastener == fastener || o.dividerFastener == fastener;
            const auto front = [&](const furniture::Section& s, const auto& self) -> void {
                if (s.front && s.front->drawerBox && s.front->drawerBox->joint == fastener) uses = true;
                if (s.front)
                    for (const auto& b : s.front->drawerBoxes)
                        if (b && b->joint == fastener) uses = true;
                if (s.innerDrawers && s.innerDrawers->joint == fastener) uses = true;
                for (const auto& c : s.children) self(c, self);
            };
            front(cab->interior, front);
            if (uses) ++cabinets;
        }
    return JointText::tr("%n joint(s)", nullptr, joints) + QStringLiteral(", ") +
           JointText::tr("%n cabinet(s)", nullptr, cabinets);
}

} // namespace fos::app
