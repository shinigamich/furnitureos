// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/commands.hpp"
#include "fos/project/components.hpp"

#include "fos/furniture/edit.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/project/limits.hpp"
#include "fos/project/group.hpp"
#include "fos/project/profile_item.hpp"

#include <algorithm>
#include <cmath>
#include <charconv>

namespace fos::project {

std::string CommandLabel::english() const {
    std::string out;
    for (std::size_t i = 0; i < key.size(); ++i) {
        if (key[i] == '{') {
            const std::size_t close = key.find('}', i);
            if (close != std::string::npos) {
                const std::string index = key.substr(i + 1, close - i - 1);
                std::size_t n = 0;
                const auto [ptr, ec] = std::from_chars(index.data(), index.data() + index.size(), n);
                if (ec == std::errc() && ptr == index.data() + index.size() && !index.empty() && n < args.size()) {
                    out += args[n];
                    i = close;
                    continue;
                }
            }
        }
        out += key[i];
    }
    return out;
}

namespace commands {
namespace {

using furniture::CabinetDefinition;
using furniture::EditResult;
using furniture::Libraries;

std::string number(double v) {
    char buf[64];
    const auto [ptr, ec] = std::to_chars(buf, buf + sizeof buf, v);
    return ec == std::errc() ? std::string(buf, ptr) : std::string("?");
}

core::Error noItem(const std::string& id) {
    return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + id + "\".", id);
}

std::vector<std::string> allItemIds(const Project& p) {
    std::vector<std::string> ids;
    for (const auto& item : p.items) ids.push_back(item.id());
    return ids;
}

Affected items(std::vector<std::string> ids) {
    Affected a;
    a.items = std::move(ids);
    return a;
}

/// Command that edits one cabinet through the atomic furniture editing API.
Command cabinetEdit(std::string itemId, CommandLabel label,
                    std::function<core::Result<EditResult>(CabinetDefinition&, const Libraries&)> edit,
                    std::string mergeKey = {}) {
    Command c;
    c.label = std::move(label);
    c.mergeKey = std::move(mergeKey);
    c.apply = [itemId = std::move(itemId), edit = std::move(edit)](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        CabinetDefinition* cab = item->cabinet();
        if (cab == nullptr)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Item \"" + itemId + "\" is a panel; this edit applies to cabinets only.", itemId);
        auto r = edit(*cab, p.libraries);
        if (!r) return r.error();
        return items({itemId});
    };
    return c;
}

/// Label argument: the item name when it exists at execution time is not known here, so the
/// label carries the item id; the UI may map it to the display name.
CommandLabel label(std::string key, std::vector<std::string> args) { return {std::move(key), std::move(args)}; }

/// Library ids an item references: delegates to project::libraryReferences(), the single
/// complete list (drawer materials, drawer-box slides, all hardware selections) shared with
/// components, so "in use" checks can never miss a reference.
using Refs = LibraryRefs;
Refs referencesOf(const Item& item) { return libraryReferences(item); }

template <class T, class Pick>
Command upsert(T entry, const char* what, Pick pick) {
    Command c;
    c.label = label(std::string("Edit ") + what + " {0}", {entry.name});
    c.apply = [entry = std::move(entry), pick, what](Project& p) -> core::Result<Affected> {
        if (entry.id.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, std::string("A ") + what + " needs a non-empty id.");
        auto& list = pick(p.libraries);
        const auto it = std::find_if(list.begin(), list.end(), [&](const T& e) { return e.id == entry.id; });
        if (it == list.end()) list.push_back(entry);
        else *it = entry;
        Affected a = items(allItemIds(p));
        a.libraries = true;
        return a;
    };
    return c;
}

template <class Pick, class RefList>
Command removeEntry(std::string id, const char* what, Pick pick, RefList refList) {
    Command c;
    c.label = label(std::string("Remove ") + what + " {0}", {id});
    c.apply = [id = std::move(id), what, pick, refList](Project& p) -> core::Result<Affected> {
        auto& list = pick(p.libraries);
        const auto it = std::find_if(list.begin(), list.end(), [&](const auto& e) { return e.id.str() == id; });
        if (it == list.end())
            return core::makeError(core::ErrorCode::NotFound, std::string("The library has no ") + what + " \"" + id + "\".", id);
        std::string users;
        for (const auto& item : p.items) {
            const auto refs = refList(referencesOf(item));
            if (std::find(refs.begin(), refs.end(), id) != refs.end()) users += (users.empty() ? "\"" : ", \"") + item.id() + "\"";
        }
        if (!users.empty())
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   std::string("The ") + what + " \"" + id + "\" cannot be removed because it is used by " +
                                       users + ".",
                                   id);
        list.erase(it);
        Affected a = items(allItemIds(p));
        a.libraries = true;
        return a;
    };
    return c;
}

} // namespace

// ------------------------------------------------------------------ parameters

Command setParameter(std::string itemId, std::string name, double value) {
    Command c;
    c.label = label("Set {1} of {0} to {2}", {itemId, name, number(value)});
    c.mergeKey = "parameter:" + itemId + ":" + name;
    c.apply = [itemId, name, value](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (auto* cab = item->cabinet()) {
            auto r = furniture::setParameter(*cab, p.libraries, name, value);
            if (!r) return r.error();
        } else if (auto* prof = item->profile()) {
            ProfileItem edited = *prof;
            if (auto r = setProfileParameter(edited, name, value); !r) return r.error();
            if (auto gen = generateProfileItem(edited, p.libraries); !gen) return gen.error(); // end cuts must still fit
            *prof = std::move(edited);
        } else {
            auto r = item->panel()->panel.parameters.setValue(name, value);
            if (!r) return r.error();
        }
        return items({itemId});
    };
    return c;
}

Command setParameterExpression(std::string itemId, std::string name, std::string expression) {
    Command c;
    c.label = label("Set {1} of {0} to {2}", {itemId, name, expression});
    c.mergeKey = "parameter:" + itemId + ":" + name;
    c.apply = [itemId, name, expression](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (auto* cab = item->cabinet()) {
            auto r = furniture::setParameterExpression(*cab, p.libraries, name, expression);
            if (!r) return r.error();
        } else if (item->isProfile()) {
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Profile item \"" + itemId + "\" has no parameter graph; set \"" + name +
                                       "\" to a number instead of the expression \"" + expression + "\".",
                                   itemId);
        } else {
            auto r = item->panel()->panel.parameters.setExpression(name, expression);
            if (!r) return r.error();
        }
        return items({itemId});
    };
    return c;
}

Command resetParameter(std::string itemId, std::string name) {
    return cabinetEdit(itemId, label("Reset {1} of {0}", {itemId, name}),
                       [name](CabinetDefinition& d, const Libraries& l) { return furniture::resetParameter(d, l, name); });
}

// ------------------------------------------------------------------ cabinet structure

Command setConstruction(std::string itemId, furniture::ConstructionOptions options) {
    return cabinetEdit(itemId, label("Change construction of {0}", {itemId}),
                       [options](CabinetDefinition& d, const Libraries& l) { return furniture::setConstruction(d, l, options); });
}

Command setMaterials(std::string itemId, furniture::MaterialAssignment materials) {
    return cabinetEdit(itemId, label("Change materials of {0}", {itemId}),
                       [materials](CabinetDefinition& d, const Libraries& l) { return furniture::setMaterials(d, l, materials); });
}

Command setHardware(std::string itemId, furniture::HardwareSelection hardware) {
    return cabinetEdit(itemId, label("Change hardware of {0}", {itemId}),
                       [hardware](CabinetDefinition& d, const Libraries& l) { return furniture::setHardware(d, l, hardware); });
}

Command setPartOverride(std::string itemId, std::string slot, std::optional<furniture::PartOverride> override) {
    return cabinetEdit(itemId, label("Change part {1} of {0}", {itemId, slot}),
                       [slot, override](CabinetDefinition& d, const Libraries& l) {
                           return furniture::setPartOverride(d, l, slot, override);
                       });
}

Command setPartContour(std::string itemId, std::string slot, std::optional<furniture::ContourSpec> contour) {
    return cabinetEdit(itemId,
                       label(contour ? "Set contour of part {1} of {0}" : "Remove contour of part {1} of {0}", {itemId, slot}),
                       [slot, contour](CabinetDefinition& d, const Libraries& l) {
                           return furniture::setPartContour(d, l, slot, contour);
                       });
}

Command setInterior(std::string itemId, furniture::Section root) {
    return cabinetEdit(itemId, label("Change interior of {0}", {itemId}),
                       [root](CabinetDefinition& d, const Libraries& l) { return furniture::setInterior(d, l, root); });
}

Command replaceSection(std::string itemId, std::string path, furniture::Section section) {
    return cabinetEdit(itemId, label("Change section {1} of {0}", {itemId, path}),
                       [path, section](CabinetDefinition& d, const Libraries& l) {
                           return furniture::replaceSection(d, l, path, section);
                       });
}

Command setShelfCount(std::string itemId, std::string path, int count) {
    return cabinetEdit(itemId, label("Set shelf count of section {1} of {0} to {2}", {itemId, path, std::to_string(count)}),
                       [path, count](CabinetDefinition& d, const Libraries& l) {
                           return furniture::setShelfCount(d, l, path, count);
                       });
}

Command setShelfRule(std::string itemId, std::string path, std::optional<furniture::SpacingRule> rule) {
    return cabinetEdit(itemId,
                       label(rule ? "Place shelves of section {1} of {0} by rule" : "Remove shelves of section {1} of {0}",
                             {itemId, path}),
                       [path, rule](CabinetDefinition& d, const Libraries& l) {
                           return furniture::setShelfRule(d, l, path, rule);
                       });
}

Command setDividerRule(std::string itemId, std::string path, furniture::SplitDirection direction,
                       std::optional<furniture::SpacingRule> rule) {
    return cabinetEdit(itemId,
                       label(rule ? "Place dividers of section {1} of {0} by rule" : "Remove dividers of section {1} of {0}",
                             {itemId, path}),
                       [path, direction, rule](CabinetDefinition& d, const Libraries& l) {
                           return furniture::setDividerRule(d, l, path, direction, rule);
                       });
}

Command setFront(std::string itemId, std::string path, std::optional<furniture::FrontSpec> front) {
    return cabinetEdit(itemId, label(front ? "Set front of section {1} of {0}" : "Remove front of section {1} of {0}", {itemId, path}),
                       [path, front](CabinetDefinition& d, const Libraries& l) { return furniture::setFront(d, l, path, front); });
}

Command splitSection(std::string itemId, std::string path, furniture::SplitDirection direction,
                     std::vector<furniture::SectionSize> sizes) {
    return cabinetEdit(itemId, label("Split section {1} of {0} into {2}", {itemId, path, std::to_string(sizes.size())}),
                       [path, direction, sizes](CabinetDefinition& d, const Libraries& l) {
                           return furniture::splitSection(d, l, path, direction, sizes);
                       });
}

Command setSectionSize(std::string itemId, std::string path, furniture::SectionSize size) {
    return cabinetEdit(itemId, label("Resize section {1} of {0}", {itemId, path}),
                       [path, size](CabinetDefinition& d, const Libraries& l) {
                           return furniture::setSectionSize(d, l, path, size);
                       },
                       "section-size:" + itemId + ":" + path);
}

// ------------------------------------------------------------------ panels

Command setPanel(std::string itemId, furniture::PanelDefinition panel) {
    Command c;
    c.label = label("Change panel {0}", {itemId});
    c.apply = [itemId, panel](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (item->panel() == nullptr)
            return core::makeError(core::ErrorCode::InvalidArgument, "Item \"" + itemId + "\" is a cabinet, not a panel.", itemId);
        if (panel.id.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Panel item \"" + itemId + "\" needs a non-empty part id.", itemId);
        item->panel()->panel = panel;
        return items({itemId});
    };
    return c;
}

Command setPanelContour(std::string itemId, std::optional<furniture::ContourSpec> contour) {
    Command c;
    c.label = label(contour ? "Set contour of panel {0}" : "Remove contour of panel {0}", {itemId});
    c.apply = [itemId, contour](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (item->panel() == nullptr)
            return core::makeError(core::ErrorCode::InvalidArgument, "Item \"" + itemId + "\" is a cabinet, not a panel.", itemId);
        furniture::PanelDefinition panel = item->panel()->panel;
        panel.contour = contour;
        if (auto generated = furniture::generatePanel(panel, p.libraries); !generated) return generated.error();
        item->panel()->panel = std::move(panel);
        return items({itemId});
    };
    return c;
}

// ------------------------------------------------------------------ items

Command addItem(Item item, std::optional<std::size_t> position) {
    Command c;
    c.label = label("Add {0}", {item.name()});
    c.apply = [item, position](Project& p) -> core::Result<Affected> {
        const std::string& id = item.id();
        if (id.empty()) return core::makeError(core::ErrorCode::InvalidArgument, "A new furniture item needs a non-empty id.");
        if (p.findItem(id) != nullptr)
            return core::makeError(core::ErrorCode::AlreadyExists, "The project already has a furniture item \"" + id + "\".", id);
        if (!item.placement().isRigid())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The placement of \"" + id + "\" is not a proper rotation plus translation.", id);
        if (const auto* pn = item.panel(); pn != nullptr && pn->panel.id.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Panel item \"" + id + "\" needs a non-empty part id.", id);
        if (const auto* pr = item.profile(); pr != nullptr && pr->partId.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Profile item \"" + id + "\" needs a non-empty part id.", id);
        const std::size_t at = std::min(position.value_or(p.items.size()), p.items.size());
        p.items.insert(p.items.begin() + static_cast<std::ptrdiff_t>(at), item);
        Affected a = items({id});
        // Generic fittings the item needs that the built-in catalogue lacks (desk legs).
        if (const auto* cab = item.cabinet())
            for (auto& hw : furniture::requiredGenericHardware(*cab))
                if (p.libraries.findHardware(hw.id) == nullptr) {
                    p.libraries.hardware.push_back(std::move(hw));
                    a.libraries = true;
                }
        return a;
    };
    return c;
}

Command removeItem(std::string itemId) {
    Command c;
    c.label = label("Remove {0}", {itemId});
    c.apply = [itemId](Project& p) -> core::Result<Affected> {
        const auto it = std::find_if(p.items.begin(), p.items.end(), [&](const Item& i) { return i.id() == itemId; });
        if (it == p.items.end()) return noItem(itemId);
        p.items.erase(it);
        detachFromGroups(p, itemId); // group membership and bindings of the item (group.hpp)
        Affected a = items({itemId});
        const std::string drawing = assemblyDrawingId(itemId);
        if (p.drawingEdits.erase(drawing) != 0) a.drawings.push_back(drawing);
        return a;
    };
    return c;
}

Command duplicateItem(std::string itemId, std::string newId, std::string newName, geometry::Transform placement) {
    Command c;
    c.label = label("Duplicate {0} as {1}", {itemId, newName});
    c.apply = [itemId, newId, newName, placement](Project& p) -> core::Result<Affected> {
        const auto it = std::find_if(p.items.begin(), p.items.end(), [&](const Item& i) { return i.id() == itemId; });
        if (it == p.items.end()) return noItem(itemId);
        if (newId.empty()) return core::makeError(core::ErrorCode::InvalidArgument, "The copy needs a non-empty id.");
        if (p.findItem(newId) != nullptr)
            return core::makeError(core::ErrorCode::AlreadyExists, "The project already has a furniture item \"" + newId + "\".", newId);
        if (!placement.isRigid())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The placement of \"" + newId + "\" is not a proper rotation plus translation.", newId);
        Item copy = *it;
        if (auto* cab = copy.cabinet()) {
            cab->id = domain::AssemblyId(newId);
            cab->name = newName;
            cab->placement = placement;
        } else if (auto* prof = copy.profile()) {
            prof->id = domain::AssemblyId(newId);
            prof->name = newName;
            prof->partId = domain::PartId(newId + "/profile");
            prof->placement = placement;
        } else {
            PanelItem& pn = *copy.panel();
            pn.id = domain::AssemblyId(newId);
            pn.panel.name = newName;
            const domain::PartId oldPart = pn.panel.id;
            pn.panel.id = domain::PartId(newId + "/panel");
            pn.placement = placement;
            for (auto& hw : pn.hardware) { // fittings carried by the panel follow the copy
                hw.id = domain::HardwareInstanceId(newId + "/" + hw.id.str());
                std::replace(hw.parts.begin(), hw.parts.end(), oldPart, pn.panel.id);
            }
        }
        p.items.insert(it + 1, std::move(copy));
        return items({newId});
    };
    return c;
}

Command setPlacement(std::string itemId, geometry::Transform placement) {
    Command c;
    c.label = label("Move {0}", {itemId});
    c.mergeKey = "placement:" + itemId;
    c.apply = [itemId, placement](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (!placement.isRigid())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The placement of \"" + itemId + "\" is not a proper rotation plus translation.", itemId);
        if (auto* cab = item->cabinet()) cab->placement = placement;
        else if (auto* prof = item->profile()) prof->placement = placement;
        else item->panel()->placement = placement;
        return items({itemId});
    };
    return c;
}

Command renameItem(std::string itemId, std::string name) {
    Command c;
    c.label = label("Rename {0} to {1}", {itemId, name});
    c.apply = [itemId, name](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (auto* cab = item->cabinet()) cab->name = name;
        else if (auto* prof = item->profile()) prof->name = name;
        else item->panel()->panel.name = name;
        return items({itemId});
    };
    return c;
}

// ------------------------------------------------------------------ libraries

Command upsertMaterial(domain::Material material) {
    return upsert(std::move(material), "material", [](Libraries& l) -> auto& { return l.materials; });
}
Command upsertEdgeBand(domain::EdgeBand edgeBand) {
    const double allowance = edgeBand.preMillAllowance;
    std::string id = edgeBand.id.str();
    Command c = upsert(std::move(edgeBand), "edge band", [](Libraries& l) -> auto& { return l.edgeBands; });
    c.apply = [apply = std::move(c.apply), allowance, id = std::move(id)](Project& p) -> core::Result<Affected> {
        if (!std::isfinite(allowance) || allowance < 0)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The pre-milling allowance of edge band \"" + id +
                                       "\" must be 0 mm or more, got " + core::formatLength(allowance) + " mm.",
                                   id);
        return apply(p);
    };
    return c;
}
Command upsertHardware(domain::HardwareDefinition definition) {
    return upsert(std::move(definition), "hardware definition", [](Libraries& l) -> auto& { return l.hardware; });
}
Command removeMaterial(std::string materialId) {
    return removeEntry(std::move(materialId), "material", [](Libraries& l) -> auto& { return l.materials; },
                       [](const Refs& r) { return r.materials; });
}
Command removeEdgeBand(std::string edgeBandId) {
    return removeEntry(std::move(edgeBandId), "edge band", [](Libraries& l) -> auto& { return l.edgeBands; },
                       [](const Refs& r) { return r.edgeBands; });
}
Command removeHardware(std::string hardwareId) {
    return removeEntry(std::move(hardwareId), "hardware definition", [](Libraries& l) -> auto& { return l.hardware; },
                       [](const Refs& r) { return r.hardware; });
}

// ------------------------------------------------------------------ drawings

Command setDrawingEdits(std::string drawingId, std::optional<drawings::DrawingEdits> edits) {
    Command c;
    c.label = label(edits ? "Edit drawing {0}" : "Reset drawing {0}", {drawingId});
    c.apply = [drawingId, edits](Project& p) -> core::Result<Affected> {
        if (drawingId.empty()) return core::makeError(core::ErrorCode::InvalidArgument, "A drawing id must not be empty.");
        if (edits) p.drawingEdits[drawingId] = *edits;
        else p.drawingEdits.erase(drawingId);
        Affected a;
        a.drawings = {drawingId};
        return a;
    };
    return c;
}

Command setElementEdit(std::string drawingId, std::string elementId, std::optional<drawings::ElementEdit> edit) {
    Command c;
    c.label = label(edit ? "Edit {1} in drawing {0}" : "Reset {1} in drawing {0}", {drawingId, elementId});
    c.mergeKey = "element:" + drawingId + ":" + elementId;
    c.apply = [drawingId, elementId, edit](Project& p) -> core::Result<Affected> {
        if (drawingId.empty() || elementId.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Drawing and element ids must not be empty.");
        if (edit) {
            p.drawingEdits[drawingId].elements[elementId] = *edit;
        } else if (auto it = p.drawingEdits.find(drawingId); it != p.drawingEdits.end()) {
            it->second.elements.erase(elementId);
            if (it->second.empty()) p.drawingEdits.erase(it);
        }
        Affected a;
        a.drawings = {drawingId};
        return a;
    };
    return c;
}

// ------------------------------------------------------------------ settings

namespace {
/// Rejects settings the cutting optimiser would refuse later, with a message naming the field.
core::Result<void> checkCuttingSettings(const CuttingSettings& s) {
    const auto bad = [](const std::string& what, double v) {
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Cutting setting '" + what + "' must be a finite number >= 0 mm, got " +
                                   core::formatLength(v, 3) + ".");
    };
    const std::pair<const char*, double> lengths[] = {
        {"kerf", s.kerf},           {"trim left", s.trim.left},         {"trim right", s.trim.right},
        {"trim top", s.trim.top},   {"trim bottom", s.trim.bottom},     {"minimum remnant length", s.minRemnantLength},
        {"minimum remnant width", s.minRemnantWidth}};
    for (const auto& [what, v] : lengths)
        if (!std::isfinite(v) || v < 0) return bad(what, v);
    if (s.maxStages != 0 && s.maxStages < 2)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Cutting setting 'maximum stages' must be 0 (unlimited) or at least 2, got " +
                                   std::to_string(s.maxStages) + ".");
    for (const Remnant& r : s.remnants) {
        if (!std::isfinite(r.length) || !std::isfinite(r.width) || r.length <= 0 || r.width <= 0)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Remnant '" + r.id + "' must have a positive length and width, got " +
                                       core::formatLength(r.length, 3) + " x " + core::formatLength(r.width, 3) + " mm.");
        constexpr int kMaxRemnantQuantity = 10000;
        if (r.quantity < 1 || r.quantity > kMaxRemnantQuantity)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Remnant '" + r.id + "' must have a quantity from 1 to " +
                                       std::to_string(kMaxRemnantQuantity) + ", got " + std::to_string(r.quantity) + ".");
    }
    return {};
}
} // namespace

Command setCuttingSettings(std::optional<std::string> materialId, std::optional<CuttingSettings> settings) {
    Command c;
    c.label = label(materialId ? "Change cutting settings of {0}" : "Change default cutting settings",
                    {materialId.value_or("")});
    c.apply = [materialId, settings](Project& p) -> core::Result<Affected> {
        if (settings)
            if (auto ok = checkCuttingSettings(*settings); !ok) return ok.error();
        if (!materialId) {
            if (!settings)
                return core::makeError(core::ErrorCode::InvalidArgument, "The default cutting settings cannot be removed.");
            p.cutting.defaults = *settings;
        } else if (settings) {
            if (materialId->empty()) return core::makeError(core::ErrorCode::InvalidArgument, "A material id must not be empty.");
            p.cutting.materials[*materialId] = *settings;
        } else {
            p.cutting.materials.erase(*materialId);
        }
        Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

Command setMetadata(Metadata metadata) {
    Command c;
    c.label = label("Edit project properties", {});
    c.apply = [metadata](Project& p) -> core::Result<Affected> {
        if (metadata.id.empty()) return core::makeError(core::ErrorCode::InvalidArgument, "The project id must not be empty.");
        p.metadata = metadata;
        Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

Command setSettings(ProjectSettings settings) {
    Command c;
    c.label = label("Change project settings", {});
    c.apply = [settings](Project& p) -> core::Result<Affected> {
        if (settings.backupCount < 0 || settings.backupCount > limits::kMaxBackupCount)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The backup count must be from 0 to " + std::to_string(limits::kMaxBackupCount) +
                                       " (is " + std::to_string(settings.backupCount) + ").");
        if (settings.room)
            if (auto ok = checkRoomSettings(*settings.room); !ok) return ok.error();
        p.settings = settings;
        Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

Command setCustom(formats::Json custom) {
    Command c;
    c.label = label("Edit custom project data", {});
    c.apply = [custom](Project& p) -> core::Result<Affected> {
        if (!custom.is_object())
            return core::makeError(core::ErrorCode::InvalidArgument, "Custom project data must be a JSON object.");
        p.custom = custom;
        Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

} // namespace commands
} // namespace fos::project
