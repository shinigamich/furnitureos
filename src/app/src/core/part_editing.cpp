// SPDX-License-Identifier: AGPL-3.0-only
// Hand editing of single parts: selection modes, Convert to panels on the session, face edits of
// Edges mode (part_editing.hpp).
#include "fos/app/part_editing.hpp"

#include "fos/app/tools3d_pick.hpp"
#include "fos/project/group.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace fos::app {
namespace {

class PartEditText {
    Q_DECLARE_TR_FUNCTIONS(PartEditText)
};

core::Error invalid(const std::string& message, const std::string& entity = {}) {
    return core::makeError(core::ErrorCode::InvalidArgument, message, entity);
}

QString mm(double v) { return QString::number(v, 'f', std::abs(v - std::round(v)) < 1e-6 ? 0 : 1); }

double component(geometry::Vec3 v, Axis a) { return a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z; }

geometry::Vec3 axisVector(Axis a, double s) {
    return a == Axis::X ? geometry::Vec3{s, 0, 0} : a == Axis::Y ? geometry::Vec3{0, s, 0} : geometry::Vec3{0, 0, s};
}

const char* axisName(Axis a) { return a == Axis::X ? "x" : a == Axis::Y ? "y" : "z"; }

void addUnique(std::vector<std::string>& list, const std::string& id) {
    if (std::find(list.begin(), list.end(), id) == list.end()) list.push_back(id);
}

bool contains(const std::vector<std::string>& list, const std::string& id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}

} // namespace

SelectMode nextSelectMode(SelectMode mode) noexcept {
    switch (mode) {
    case SelectMode::Items: return SelectMode::Parts;
    case SelectMode::Parts: return SelectMode::Edges;
    case SelectMode::Edges: return SelectMode::Items;
    }
    return SelectMode::Parts;
}

QString selectModeText(SelectMode mode) {
    switch (mode) {
    case SelectMode::Items: return PartEditText::tr("Items");
    case SelectMode::Parts: return PartEditText::tr("Parts");
    case SelectMode::Edges: return PartEditText::tr("Edges");
    }
    return {};
}

std::vector<std::string> withWholeGroups(const project::Project& project, const std::vector<std::string>& itemIds) {
    std::vector<std::string> out;
    for (const auto& id : itemIds) {
        const std::string top = project::topLevelGroupOf(project, id);
        if (top.empty()) {
            addUnique(out, id);
            continue;
        }
        addUnique(out, id); // the clicked item stays the primary one
        for (const auto& member : project::groupItems(project, top)) addUnique(out, member);
    }
    return out;
}

Selection clickSelection(const Session& session, SelectMode mode, const std::string& partId, bool additive) {
    const Selection& current = session.selection();
    if (partId.empty()) return additive ? current : Selection{};
    const std::string owner = session.itemOfPart(partId);
    if (owner.empty()) return current;
    const project::Project& project = session.project();
    if (mode == SelectMode::Items) {
        const auto ids = withWholeGroups(project, {owner});
        Selection s;
        if (!additive) {
            s.extraItemIds = ids;
            return s;
        }
        auto all = current.allItems();
        if (contains(all, owner))
            all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string& id) { return contains(ids, id); }),
                      all.end());
        else
            for (const auto& id : ids) addUnique(all, id);
        s.extraItemIds = all;
        return s;
    }
    if (!additive) return Selection{owner, {partId}};
    const project::Item* item = project.findItem(owner);
    if (item != nullptr && item->isCabinet() && current.itemId == owner && current.extraItemIds.empty()) {
        Selection s = current; // toggle the part within the same cabinet
        const auto it = std::find(s.partIds.begin(), s.partIds.end(), partId);
        if (it != s.partIds.end()) s.partIds.erase(it);
        else s.partIds.push_back(partId);
        if (s.partIds.empty()) s.itemId.clear();
        return s;
    }
    auto all = current.allItems();
    const auto it = std::find(all.begin(), all.end(), owner);
    if (it != all.end()) all.erase(it);
    else all.push_back(owner);
    Selection s;
    s.extraItemIds = all;
    return s;
}

std::vector<std::string> boxSelectParts(const std::vector<ScreenPart>& parts, geometry::Vec2 from, geometry::Vec2 to) {
    const bool window = to.x >= from.x;
    const geometry::Vec2 lo{std::min(from.x, to.x), std::min(from.y, to.y)};
    const geometry::Vec2 hi{std::max(from.x, to.x), std::max(from.y, to.y)};
    std::vector<std::string> out;
    for (const auto& p : parts) {
        const bool inside = p.min.x >= lo.x && p.min.y >= lo.y && p.max.x <= hi.x && p.max.y <= hi.y;
        const bool touching = p.max.x >= lo.x && p.min.x <= hi.x && p.max.y >= lo.y && p.min.y <= hi.y;
        if (window ? inside : touching) addUnique(out, p.partId);
    }
    return out;
}

Selection boxSelection(const Session& session, SelectMode mode, const std::vector<std::string>& partIds,
                       bool additive) {
    const project::Project& project = session.project();
    std::vector<std::string> items = additive ? session.selection().allItems() : std::vector<std::string>{};
    std::vector<std::string> hitItems;
    for (const auto& pid : partIds)
        if (const std::string owner = session.itemOfPart(pid); !owner.empty()) addUnique(hitItems, owner);
    if (mode == SelectMode::Items) {
        for (const auto& id : withWholeGroups(project, hitItems)) addUnique(items, id);
        Selection s;
        s.extraItemIds = items;
        return s;
    }
    // Parts of the first cabinet hit become its part selection (when nothing else is selected).
    std::string cabinet;
    std::vector<std::string> cabinetParts;
    for (const auto& pid : partIds) {
        const std::string owner = session.itemOfPart(pid);
        const project::Item* item = project.findItem(owner);
        if (item == nullptr) continue;
        if (!item->isCabinet()) {
            addUnique(items, owner);
        } else if (cabinet.empty() || cabinet == owner) {
            cabinet = owner;
            cabinetParts.push_back(pid);
        } else {
            addUnique(items, owner);
        }
    }
    if (!cabinet.empty() && items.empty()) return Selection{cabinet, cabinetParts};
    if (!cabinet.empty()) addUnique(items, cabinet);
    Selection s;
    s.extraItemIds = items;
    return s;
}

std::optional<TemplatePart> selectedTemplatePart(const Session& session) {
    const Selection& s = session.selection();
    if (s.partIds.empty() || !s.extraItemIds.empty()) return std::nullopt;
    if (!project::canExplode(session.project(), s.itemId)) return std::nullopt;
    return TemplatePart{s.itemId, s.partIds.front()};
}

std::string convertibleSelection(const Session& session) {
    const Selection& s = session.selection();
    if (!s.extraItemIds.empty()) return {};
    return project::canExplode(session.project(), s.itemId) ? s.itemId : std::string{};
}

core::Result<project::ExplodeResult> convertToPanels(Session& session, const std::string& itemId) {
    project::Project probe = session.project();
    auto result = project::explodeItem(probe, itemId); // the report (and a dry run of the command)
    if (!result) return result.error();
    const Selection before = session.selection();
    if (auto r = session.execute(project::commands::explodeToPanels(itemId)); !r) return r.error();
    if (before.itemId == itemId && !before.partIds.empty()) {
        std::vector<std::string> ids;
        for (const auto& pid : before.partIds)
            if (const auto it = result.value().itemOfPart.find(pid); it != result.value().itemOfPart.end())
                ids.push_back(it->second);
        // One part: the part selection of its panel (Parts / Edges mode), several: their panels.
        if (ids.size() == 1) session.setSelection(Selection{ids.front(), {before.partIds.front()}});
        else session.selectItems(ids);
    } else if (before.itemId == itemId) {
        session.selectItems(result.value().panelItemIds);
    }
    return result;
}

QString convertReport(const project::ExplodeResult& result) {
    QString text = PartEditText::tr("Converted to %n free panel(s)", nullptr, static_cast<int>(result.panelItemIds.size()));
    text += PartEditText::tr(" (%n machining operation(s) kept", nullptr, result.convertedOperations);
    text += PartEditText::tr(", %n fitting(s) kept)", nullptr, result.carriedHardware);
    if (!result.droppedBindings.empty()) {
        QStringList names;
        for (const auto& d : result.droppedBindings)
            names << QStringLiteral("%1.%2").arg(QString::fromStdString(d.groupId), QString::fromStdString(d.binding.parameter));
        text += PartEditText::tr("; group bindings removed (they drove the cabinet): %1").arg(names.join(QStringLiteral(", ")));
    }
    return text + QStringLiteral(".");
}

core::Result<FaceEdit> faceEditTarget(const project::Project& project, const PickedFace& face, bool forceMove) {
    const project::Item* item = project.findItem(face.itemId);
    if (item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "Item '" + face.itemId + "' does not exist.", face.itemId);
    if (item->isCabinet())
        return invalid("This part belongs to the template cabinet '" + item->name() +
                           "'; convert it to panels to edit it freely.",
                       face.itemId);
    FaceEdit out;
    out.itemId = face.itemId;
    out.partId = face.partId;
    out.normal = axisVector(face.axis, face.positive ? 1.0 : -1.0);
    out.thickness = component(face.partBox.max - face.partBox.min, face.axis);
    if (!forceMove && isEdgeFace(face)) {
        auto t = pushPullTarget(project, face);
        if (!t) return t.error();
        out.kind = FaceEditKind::Resize;
        out.value = t.value().value;
        out.resize = t.value();
        return out;
    }
    out.kind = FaceEditKind::Move;
    out.value = face.offset;
    return out;
}

core::Result<project::Command> faceEditCommand(const project::Project& project, const FaceEdit& edit, double distance) {
    if (!std::isfinite(distance) || std::abs(distance) < 1e-9)
        return invalid("The face was not moved (distance " + std::to_string(distance) + " mm).");
    if (edit.kind == FaceEditKind::Resize && edit.resize) return pushPullCommand(project, *edit.resize, distance);
    return translateItemsCommand(project, {edit.itemId}, edit.normal * distance);
}

QString faceDescription(const project::Resolved& resolved, const PickedFace& face) {
    const domain::Part* part = nullptr;
    for (const auto& a : resolved.model.assemblies)
        if ((part = a.findPart(domain::PartId(face.partId))) != nullptr) break;
    const QString name = part ? QString::fromStdString(part->name) : QString::fromStdString(face.partId);
    QString text = part ? PartEditText::tr("%1: %2 × %3 × %4 mm")
                              .arg(name, mm(part->length), mm(part->width), mm(part->thickness))
                        : name;
    const auto [u, v] = planeAxes(face.axis);
    const double a = component(face.rect.max - face.rect.min, u), b = component(face.rect.max - face.rect.min, v);
    if (isEdgeFace(face))
        text += PartEditText::tr(" · edge %1 × %2 mm").arg(mm(std::max(a, b)), mm(std::min(a, b)));
    else
        text += PartEditText::tr(" · face %1 × %2 mm at %3 = %4")
                    .arg(mm(a), mm(b), QString::fromLatin1(axisName(face.axis)), mm(face.offset));
    return text;
}

} // namespace fos::app
