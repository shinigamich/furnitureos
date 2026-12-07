// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Project browser view-model: items -> generated assembly -> parts.
#include "fos/project/resolve.hpp"

#include <string>
#include <vector>

namespace fos::app {

struct BrowserNode {
    enum class Kind { Item, Part };
    Kind kind = Kind::Item;
    std::string id;     ///< Item id or part id.
    std::string label;  ///< Item / part name.
    /// Part: finished size "L x W x T" (mm). Item: the summary of a corner cabinet
    /// (cornerDescription()), an appliance gap (applianceGapDescription()) or a desk / table
    /// (deskDescription()), translated; otherwise the finished size "L x W x T" of a one-part item
    /// (a free panel) or the envelope "W x D x H" of a generated item with several parts.
    std::string detail;
    bool isCabinet = false;  ///< Item nodes: cabinet (true) or free panel (false).
    bool generated = true;   ///< Item nodes: false when the generator refused the item.
    /// Item nodes of a generated item with exactly ONE part: that part's id (the row stands for
    /// the part too and has no children); empty otherwise.
    std::string singlePartId;
    std::vector<BrowserNode> children;
};

/// One node per project item (project order). A generated item with several parts has its
/// parts (model order) as children; a generated item with one part (a free panel) is a single
/// row (no children, singlePartId set); an item that was not generated has no children.
/// `resolved` may be null (structural resolve failure): items only.
std::vector<BrowserNode> buildBrowserTree(const project::Project& project, const project::Resolved* resolved);

} // namespace fos::app
