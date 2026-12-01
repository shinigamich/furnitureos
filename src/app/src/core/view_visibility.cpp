// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/view_visibility.hpp"

#include <algorithm>
#include <set>

namespace fos::app {

namespace {
void sortUnique(std::vector<std::string>& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
}
} // namespace

std::vector<std::string> selectedPartIds(const Selection& selection, const domain::Model& model) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    auto add = [&](const std::string& id) {
        if (seen.insert(id).second) out.push_back(id);
    };
    auto addItem = [&](const std::string& itemId) {
        if (const auto* a = model.findAssembly(domain::AssemblyId(itemId)))
            for (const auto& p : a->parts) add(p.id.str());
    };
    if (!selection.partIds.empty()) {
        for (const auto& id : selection.partIds) add(id);
    } else if (!selection.itemId.empty()) {
        addItem(selection.itemId);
    }
    for (const auto& extra : selection.extraItemIds) addItem(extra);
    return out;
}

bool ViewVisibility::hide(const std::vector<std::string>& parts) {
    if (parts.empty()) return false;
    hidden_.insert(hidden_.end(), parts.begin(), parts.end());
    sortUnique(hidden_);
    return true;
}

bool ViewVisibility::isolate(const std::vector<std::string>& parts) {
    if (parts.empty()) return false;
    isolated_ = parts;
    sortUnique(isolated_);
    hidden_.clear();
    return true;
}

void ViewVisibility::showAll() {
    hidden_.clear();
    isolated_.clear();
}

bool ViewVisibility::prune(const domain::Model& model) {
    std::set<std::string> ids;
    for (const auto& a : model.assemblies)
        for (const auto& p : a.parts) ids.insert(p.id.str());
    bool changed = false;
    for (auto* v : {&hidden_, &isolated_}) {
        const auto n = v->size();
        v->erase(std::remove_if(v->begin(), v->end(), [&](const std::string& id) { return !ids.count(id); }), v->end());
        changed = changed || v->size() != n;
    }
    return changed;
}

} // namespace fos::app
