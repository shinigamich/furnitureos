// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-only hide / isolate state of the 3D view (H, Shift+H, Alt+H). Never changes the
/// project: it only lists part ids (domain::PartId::str()) the viewport should not draw.
#include "fos/app/session.hpp"
#include "fos/domain/model.hpp"

#include <string>
#include <vector>

namespace fos::app {

/// Parts covered by a selection, as highlighted in the viewport: the explicitly selected parts,
/// or all parts of the primary item when none is listed, plus all parts of every extra item.
/// Model order within each item; no duplicates.
std::vector<std::string> selectedPartIds(const Selection& selection, const domain::Model& model);

class ViewVisibility {
public:
    /// Adds `parts` to the hidden set. Returns false (nothing changes) for an empty list.
    bool hide(const std::vector<std::string>& parts);
    /// Shows only `parts` (replaces any isolation, clears the hidden set). False for an empty list.
    bool isolate(const std::vector<std::string>& parts);
    /// Shows everything again.
    void showAll();
    /// Sorted, unique.
    const std::vector<std::string>& hidden() const noexcept { return hidden_; }
    const std::vector<std::string>& isolated() const noexcept { return isolated_; }
    /// True while something is hidden or isolated.
    bool active() const noexcept { return !hidden_.empty() || !isolated_.empty(); }
    /// Drops ids that are not parts of `model` (after edits); when every isolated part is gone
    /// the isolation ends. Returns true when something changed.
    bool prune(const domain::Model& model);

private:
    std::vector<std::string> hidden_, isolated_;
};

} // namespace fos::app
