// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/assembly_model.hpp"

#include <algorithm>
#include <set>

namespace fos::project {

core::Result<domain::Assembly> groupAssembly(const Project& project, const domain::Model& model,
                                             const std::string& groupId) {
    const Group* g = project.findGroup(groupId);
    if (g == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no group \"" + groupId + "\".", groupId);
    std::vector<const domain::Assembly*> members;
    geometry::Aabb box;
    for (const auto& id : groupItems(project, groupId))
        if (const domain::Assembly* a = model.findAssembly(domain::AssemblyId(id))) {
            members.push_back(a);
            box.expand(a->bounds().transformed(a->placement));
        }
    if (members.empty())
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Group \"" + g->name + "\" (" + groupId + ") has no generated item.", groupId);
    domain::Assembly out;
    out.id = domain::AssemblyId(groupId);
    out.name = g->name;
    const geometry::Vec3 origin = box.empty() ? members.front()->placement.origin : box.min;
    out.placement = geometry::Transform::translation(origin);
    const geometry::Transform toGroup = out.placement.inverse();
    for (const domain::Assembly* a : members) {
        const geometry::Transform t = toGroup * a->placement;
        for (const auto& part : a->parts) {
            domain::Part copy = part;
            copy.placement = t * part.placement;
            out.parts.push_back(std::move(copy));
        }
        for (const auto& hw : a->hardware) {
            domain::HardwareInstance copy = hw;
            copy.position = t.applyPoint(hw.position);
            out.hardware.push_back(std::move(copy));
        }
    }
    return out;
}

namespace {

domain::Model withLibraries(const domain::Model& model) {
    domain::Model out;
    out.materials = model.materials;
    out.edgeBands = model.edgeBands;
    out.hardwareCatalog = model.hardwareCatalog;
    return out;
}

} // namespace

domain::Model assemblyModel(const Project& project, const domain::Model& model) {
    domain::Model out = withLibraries(model);
    std::set<std::string> emitted;
    for (const auto& a : model.assemblies) {
        const std::string top = topLevelGroupOf(project, a.id.str());
        if (top.empty()) {
            out.assemblies.push_back(a);
            continue;
        }
        if (!emitted.insert(top).second) continue;
        if (auto g = groupAssembly(project, model, top)) out.assemblies.push_back(std::move(g.value()));
    }
    return out;
}

core::Result<domain::Model> groupModel(const Project& project, const domain::Model& model, const std::string& groupId) {
    auto a = groupAssembly(project, model, groupId);
    if (!a) return a.error();
    domain::Model out = withLibraries(model);
    out.assemblies.push_back(std::move(a.value()));
    return out;
}

core::Result<ProductionReports> groupProductionReports(const Project& project, const Resolved& resolved,
                                                       const std::string& groupId,
                                                       const ProductionOptions& options) {
    auto m = groupModel(project, resolved.model, groupId);
    if (!m) return m.error();
    return productionReports(m.value(), options);
}

core::Result<drawings::DrawingResult> groupAssemblyDrawing(const Project& project, const Resolved& resolved,
                                                           const std::string& groupId,
                                                           const drawings::AssemblyDrawingOptions& options) {
    auto m = groupModel(project, resolved.model, groupId);
    if (!m) return m.error();
    Resolved grouped;
    grouped.model = std::move(m.value());
    return assemblyDrawing(project, grouped, groupId, options);
}

} // namespace fos::project
