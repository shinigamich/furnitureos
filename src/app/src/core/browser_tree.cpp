// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/browser_tree.hpp"

#include "fos/app/appliance_text.hpp"
#include "fos/app/corner_rows.hpp"
#include "fos/app/desk_rows.hpp"
#include "fos/core/units.hpp"

namespace fos::app {
namespace {
std::string sizeText(double a, double b, double c) {
    return core::formatLength(a) + " × " + core::formatLength(b) + " × " + core::formatLength(c);
}
} // namespace

std::vector<BrowserNode> buildBrowserTree(const project::Project& project, const project::Resolved* resolved) {
    std::vector<BrowserNode> nodes;
    for (const auto& item : project.items) {
        BrowserNode node;
        node.kind = BrowserNode::Kind::Item;
        node.id = item.id();
        node.label = item.name();
        node.isCabinet = item.isCabinet();
        node.generated = false;
        if (const auto* cabinet = item.cabinet())
            node.detail = (isDesk(*cabinet)           ? deskDescription(*cabinet)
                           : isApplianceGap(*cabinet) ? applianceGapDescription(*cabinet)
                                                      : cornerDescription(*cabinet))
                              .toStdString();
        const domain::Assembly* assembly = resolved ? resolved->model.findAssembly(domain::AssemblyId(item.id())) : nullptr;
        if (assembly) {
            node.generated = true;
            if (const auto* prof = item.profile(); prof != nullptr && assembly->parts.empty()) {
                // A free profile (ADR-0010): one row for the item and its profile part.
                node.singlePartId = prof->partId.str();
                const domain::ProfileSection* section = project.libraries.findProfileSection(prof->section);
                node.detail = (section ? section->name : prof->section.str()) + ", L " + core::formatLength(prof->length);
            } else if (assembly->parts.size() == 1) {
                // A free panel: one row for the item and its part.
                const auto& part = assembly->parts.front();
                node.singlePartId = part.id.str();
                if (node.detail.empty()) node.detail = sizeText(part.length, part.width, part.thickness);
            } else {
                if (node.detail.empty()) {
                    const auto size = assembly->bounds().size();
                    node.detail = sizeText(size.x, size.y, size.z);
                }
                for (const auto& part : assembly->parts) {
                    BrowserNode p;
                    p.kind = BrowserNode::Kind::Part;
                    p.id = part.id.str();
                    p.label = part.name;
                    p.detail = sizeText(part.length, part.width, part.thickness);
                    node.children.push_back(std::move(p));
                }
            }
        }
        nodes.push_back(std::move(node));
    }
    return nodes;
}

} // namespace fos::app
