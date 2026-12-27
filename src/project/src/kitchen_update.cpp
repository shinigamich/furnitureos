// SPDX-License-Identifier: AGPL-3.0-only
// Stored worktop / plinth requests, rebuilding after cabinet edits (kitchen_update.hpp).
#include "fos/project/kitchen_update.hpp"

#include "cabinet_run.hpp"

#include "fos/formats/codec.hpp"
#include "fos/formats/sha256.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/project/codec.hpp"
#include "fos/project/group.hpp"
#include "fos/project/resolve.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace fos::project {
namespace {

using formats::Json;

// ------------------------------------------------------------------ requests

Json cutoutsJson(const std::vector<WorktopCutout>& cutouts) {
    Json a = Json::array();
    for (const WorktopCutout& c : cutouts) {
        Json j = {{"kind", toString(c.kind)}, {"centerX", c.centerX},    {"length", c.length},
                  {"depth", c.depth},         {"cornerRadius", c.cornerRadius}};
        if (c.frontSetback) j["frontSetback"] = *c.frontSetback;
        a.push_back(std::move(j));
    }
    return a;
}

std::vector<WorktopCutout> cutoutsFrom(const Json& a) {
    std::vector<WorktopCutout> out;
    for (const Json& j : a) {
        WorktopCutout c;
        c.kind = j.at("kind").get<std::string>() == "hob" ? WorktopCutoutKind::Hob : WorktopCutoutKind::Sink;
        c.centerX = j.at("centerX").get<double>();
        c.length = j.at("length").get<double>();
        c.depth = j.at("depth").get<double>();
        c.cornerRadius = j.at("cornerRadius").get<double>();
        if (j.contains("frontSetback")) c.frontSetback = j.at("frontSetback").get<double>();
        out.push_back(c);
    }
    return out;
}

Json requestJson(const WorktopRequest& r) {
    Json j = {{"id", r.id},
              {"name", r.name},
              {"cabinets", r.itemIds},
              {"material", r.materialId},
              {"frontBand", r.frontBandId},
              {"bandFront", r.bandFront},
              {"bandBack", r.bandBack},
              {"bandLeftEnd", r.bandLeftEnd},
              {"bandRightEnd", r.bandRightEnd},
              {"frontOverhang", r.frontOverhang},
              {"leftOverhang", r.leftOverhang},
              {"rightOverhang", r.rightOverhang},
              {"backGap", r.backGap},
              {"cutouts", cutoutsJson(r.cutouts)},
              {"rules",
               {{"edge", r.rules.minEdgeDistance},
                {"end", r.rules.minEndDistance},
                {"joint", r.rules.minJointDistance},
                {"gap", r.rules.minCutoutGap}}}};
    if (r.maxPieceLength) j["maxPieceLength"] = *r.maxPieceLength;
    if (r.corner) {
        const WorktopCorner& c = *r.corner;
        j["corner"] = {{"cabinets", c.itemIds},
                       {"frontOverhang", c.frontOverhang},
                       {"firstEndOverhang", c.firstEndOverhang},
                       {"endOverhang", c.endOverhang},
                       {"bandFirstEnd", c.bandFirstEnd},
                       {"bandEnd", c.bandEnd},
                       {"secondRunsThrough", c.secondRunsThrough},
                       {"cutouts", cutoutsJson(c.cutouts)}};
    }
    return j;
}

WorktopRequest worktopFrom(const Json& j) {
    WorktopRequest r;
    r.id = j.at("id").get<std::string>();
    r.name = j.at("name").get<std::string>();
    r.itemIds = j.at("cabinets").get<std::vector<std::string>>();
    r.materialId = j.at("material").get<std::string>();
    r.frontBandId = j.at("frontBand").get<std::string>();
    r.bandFront = j.at("bandFront").get<bool>();
    r.bandBack = j.at("bandBack").get<bool>();
    r.bandLeftEnd = j.at("bandLeftEnd").get<bool>();
    r.bandRightEnd = j.at("bandRightEnd").get<bool>();
    r.frontOverhang = j.at("frontOverhang").get<double>();
    r.leftOverhang = j.at("leftOverhang").get<double>();
    r.rightOverhang = j.at("rightOverhang").get<double>();
    r.backGap = j.at("backGap").get<double>();
    r.cutouts = cutoutsFrom(j.at("cutouts"));
    const Json& rules = j.at("rules");
    r.rules.minEdgeDistance = rules.at("edge").get<double>();
    r.rules.minEndDistance = rules.at("end").get<double>();
    r.rules.minJointDistance = rules.at("joint").get<double>();
    r.rules.minCutoutGap = rules.at("gap").get<double>();
    if (j.contains("maxPieceLength")) r.maxPieceLength = j.at("maxPieceLength").get<double>();
    if (j.contains("corner")) {
        const Json& c = j.at("corner");
        WorktopCorner corner;
        corner.itemIds = c.at("cabinets").get<std::vector<std::string>>();
        corner.frontOverhang = c.at("frontOverhang").get<double>();
        corner.firstEndOverhang = c.at("firstEndOverhang").get<double>();
        corner.endOverhang = c.at("endOverhang").get<double>();
        corner.bandFirstEnd = c.at("bandFirstEnd").get<bool>();
        corner.bandEnd = c.at("bandEnd").get<bool>();
        corner.secondRunsThrough = c.at("secondRunsThrough").get<bool>();
        corner.cutouts = cutoutsFrom(c.at("cutouts"));
        r.corner = std::move(corner);
    }
    return r;
}

Json requestJson(const PlinthRequest& r) {
    Json j = {{"id", r.id},
              {"name", r.name},
              {"cabinets", r.itemIds},
              {"material", r.materialId},
              {"setback", r.setback},
              {"returnLeft", r.returnLeft},
              {"returnRight", r.returnRight}};
    if (r.height) j["height"] = *r.height;
    if (r.maxPieceLength) j["maxPieceLength"] = *r.maxPieceLength;
    return j;
}

PlinthRequest plinthFrom(const Json& j) {
    PlinthRequest r;
    r.id = j.at("id").get<std::string>();
    r.name = j.at("name").get<std::string>();
    r.itemIds = j.at("cabinets").get<std::vector<std::string>>();
    r.materialId = j.at("material").get<std::string>();
    r.setback = j.at("setback").get<double>();
    r.returnLeft = j.at("returnLeft").get<bool>();
    r.returnRight = j.at("returnRight").get<bool>();
    if (j.contains("height")) r.height = j.at("height").get<double>();
    if (j.contains("maxPieceLength")) r.maxPieceLength = j.at("maxPieceLength").get<double>();
    return r;
}

// ------------------------------------------------------------------ record

/// Fingerprints of one piece, by what a hand edit can change.
struct Prints {
    std::string size, shape, machining, other;
};

Prints printsOf(const Item& item) {
    const Json j = toJson(item);
    const auto print = [&](std::initializer_list<const char*> keys) {
        Json part = Json::object();
        for (const char* key : keys)
            if (j.contains(key)) part[key] = j.at(key);
        return formats::sha256Hex(part.dump()).substr(0, 16);
    };
    return {print({"type", "parameters", "constraints", "orientation", "role"}), print({"contour", "bend"}),
            print({"userOperations", "hardware"}), print({"material", "edges", "grain", "partCustom"})};
}

Json axesJson(const geometry::Transform& t) {
    return Json::array({t.xAxis.x, t.xAxis.y, t.xAxis.z, t.yAxis.x, t.yAxis.y, t.yAxis.z, t.zAxis.x, t.zAxis.y, t.zAxis.z});
}

/// For every cut-out the cabinet its centre lies over and the distance from the middle of that
/// cabinet; null over a gap or a joint of two cabinets.
Json anchorsJson(const Project& project, const std::vector<std::string>& cabinetIds,
                 const std::vector<WorktopCutout>& cutouts) {
    Json out = Json::array();
    if (cutouts.empty()) return out;
    const auto run = detail::analyzeRun(project, cabinetIds, "worktop");
    for (const WorktopCutout& cutout : cutouts) {
        Json anchor;
        if (run) {
            const double x = run.value().box.min.x + cutout.centerX;
            for (const detail::RunCabinet& c : run.value().cabinets)
                if (x > c.box.min.x + detail::kRunFlushTolerance && x < c.box.max.x - detail::kRunFlushTolerance)
                    anchor = {{"cabinet", c.id}, {"offset", x - (c.box.min.x + c.box.max.x) / 2}};
        }
        out.push_back(std::move(anchor));
    }
    return out;
}

/// Moves every cut-out with a stored cabinet to the same place over that cabinet. Records without
/// anchors and cut-outs without a cabinet keep their distance from the left end of the run.
void followCabinets(const Project& project, const std::vector<std::string>& cabinetIds, const Json& anchors,
                    std::vector<WorktopCutout>& cutouts) {
    if (cutouts.empty()) return;
    const auto run = detail::analyzeRun(project, cabinetIds, "worktop");
    if (!run) return; // the planner reports why
    for (std::size_t i = 0; i < cutouts.size() && i < anchors.size(); ++i) {
        if (anchors[i].is_null()) continue;
        const std::string id = anchors[i].at("cabinet").get<std::string>();
        const double offset = anchors[i].at("offset").get<double>();
        for (const detail::RunCabinet& c : run.value().cabinets) {
            if (c.id != id) continue;
            const double x = (c.box.min.x + c.box.max.x) / 2 + offset - run.value().box.min.x;
            if (std::fabs(x - cutouts[i].centerX) > 1e-6) cutouts[i].centerX = x;
        }
    }
}

Json buildRecord(const Project& project, KitchenKind kind, Json request, const std::vector<std::string>& cabinetIds,
                 const std::vector<Item>& items) {
    Json cabinets = Json::array();
    for (const std::string& id : cabinetIds)
        if (const Item* c = project.findItem(id))
            cabinets.push_back({{"id", id}, {"name", c->name()}, {"axes", axesJson(c->placement())}});
    Json pieces = Json::array();
    for (const Item& item : items) {
        const Prints p = printsOf(item);
        pieces.push_back({{"id", item.id()},
                          {"name", item.name()},
                          {"size", p.size},
                          {"shape", p.shape},
                          {"machining", p.machining},
                          {"other", p.other},
                          {"placement", formats::toJson(item.placement())}});
    }
    return {{"kind", kind == KitchenKind::Worktop ? "worktop" : "plinth"},
            {"request", std::move(request)},
            {"cabinets", std::move(cabinets)},
            {"pieces", std::move(pieces)}};
}

void stamp(std::vector<Item>& items, const Json& record) {
    for (Item& item : items) item.extra[kKitchenBuildKey] = record;
}

bool isKitchenPanel(const Item& item) {
    const PanelItem* p = item.panel();
    return p != nullptr && (p->panel.role == domain::PartRole::Worktop || p->panel.role == domain::PartRole::Plinth);
}

/// The record of `item` when the item is one of its pieces, else nullptr.
const Json* recordOf(const Item& item) {
    if (!item.extra.is_object()) return nullptr;
    const auto it = item.extra.find(kKitchenBuildKey);
    if (it == item.extra.end() || !it->is_object()) return nullptr;
    const auto pieces = it->find("pieces");
    if (pieces == it->end() || !pieces->is_array()) return &*it; // unreadable, reported as such
    for (const Json& piece : *pieces)
        if (piece.is_object() && piece.value("id", Json()) == Json(item.id())) return &*it;
    return nullptr;
}

/// A build as found in the project.
struct Found {
    std::vector<std::string> ids; ///< Existing pieces, item order.
    const Json* record = nullptr; ///< nullptr = no stored settings.
};

std::vector<Found> findBuilds(const Project& project) {
    std::vector<Found> out;
    std::map<std::string, std::size_t> byRecord;
    for (const Item& item : project.items) {
        const Json* record = recordOf(item);
        if (record == nullptr) {
            if (isKitchenPanel(item)) out.push_back({{item.id()}, nullptr});
            continue;
        }
        const auto [it, inserted] = byRecord.emplace(record->dump(), out.size());
        if (inserted) out.push_back({{}, record});
        out[it->second].ids.push_back(item.id());
    }
    return out;
}

/// Parsed record; throws Json::exception on a malformed one.
struct Stored {
    KitchenKind kind = KitchenKind::Worktop;
    WorktopRequest worktop;
    PlinthRequest plinth;
};

Stored parseStored(const Json& record) {
    Stored s;
    s.kind = record.at("kind").get<std::string>() == "plinth" ? KitchenKind::Plinth : KitchenKind::Worktop;
    if (s.kind == KitchenKind::Worktop)
        s.worktop = worktopFrom(record.at("request"));
    else
        s.plinth = plinthFrom(record.at("request"));
    return s;
}

/// parseStored() with the cut-outs moved along with their cabinets.
Stored currentRequest(const Project& project, const Json& record) {
    Stored s = parseStored(record);
    if (s.kind != KitchenKind::Worktop || !record.contains("anchors")) return s;
    const Json& anchors = record.at("anchors");
    followCabinets(project, s.worktop.itemIds, anchors.at(0), s.worktop.cutouts);
    if (s.worktop.corner) followCabinets(project, s.worktop.corner->itemIds, anchors.at(1), s.worktop.corner->cutouts);
    return s;
}

/// Hand edits of the pieces. `rebuilt` = the freshly planned items (empty when not planned):
/// a piece that moved to where a rebuild would put it moved with its cabinets.
std::vector<KitchenHandEdit> handEditsOf(const Project& project, const Json& record, const std::vector<Item>& rebuilt) {
    std::vector<KitchenHandEdit> out;
    for (const Json& piece : record.at("pieces")) {
        KitchenHandEdit edit;
        edit.itemId = piece.at("id").get<std::string>();
        edit.name = piece.at("name").get<std::string>();
        const Item* item = project.findItem(edit.itemId);
        if (item == nullptr || recordOf(*item) == nullptr || *recordOf(*item) != record) {
            edit.deleted = true;
            out.push_back(std::move(edit));
            continue;
        }
        edit.name = item->name();
        const Prints p = printsOf(*item);
        edit.size = p.size != piece.at("size").get<std::string>();
        edit.shape = p.shape != piece.at("shape").get<std::string>();
        edit.machining = p.machining != piece.at("machining").get<std::string>();
        edit.other = p.other != piece.at("other").get<std::string>();
        if (formats::toJson(item->placement()) != piece.at("placement")) {
            edit.moved = std::none_of(rebuilt.begin(), rebuilt.end(), [&](const Item& r) {
                return geometry::approxEqual(r.placement(), item->placement(), 1e-6);
            });
        }
        if (edit.size || edit.shape || edit.machining || edit.other || edit.moved) out.push_back(std::move(edit));
    }
    return out;
}

double paramLength(const Project& project, const Item& item, bool width) {
    const PanelItem* p = item.panel();
    if (p == nullptr) return 0;
    const auto g = furniture::generatePanel(p->panel, project.libraries);
    if (!g) return 0;
    return width ? g.value().part.width : g.value().part.length;
}

/// The planned replacement of one build.
struct Rebuild {
    std::vector<Item> items; ///< Stamped.
    std::optional<domain::Material> material;
    std::optional<domain::EdgeBand> band;
    core::Diagnostics notes;
};

core::Result<Rebuild> rebuild(const Project& without, const Stored& stored) {
    Rebuild out;
    if (stored.kind == KitchenKind::Worktop) {
        auto plan = planWorktop(without, stored.worktop);
        if (!plan) return plan.error();
        out.items = plan.value().items;
        detail::stampWorktop(without, stored.worktop, plan.value(), out.items);
        out.material = plan.value().addedMaterial;
        out.band = plan.value().addedEdgeBand;
        out.notes = plan.value().notes;
    } else {
        auto plan = planPlinth(without, stored.plinth);
        if (!plan) return plan.error();
        out.items = plan.value().items;
        detail::stampPlinth(without, stored.plinth, plan.value(), out.items);
        out.notes = plan.value().notes;
    }
    return out;
}

/// Cabinets covered by the builds of one kind.
std::set<std::string> coveredCabinets(const Project& project, KitchenKind kind) {
    std::set<std::string> taken;
    for (const Found& build : findBuilds(project)) {
        if (build.record == nullptr) continue;
        const bool plinth = build.record->value("kind", std::string()) == "plinth";
        if (plinth != (kind == KitchenKind::Plinth)) continue;
        for (const Json& cabinet : build.record->at("cabinets")) taken.insert(cabinet.at("id").get<std::string>());
    }
    return taken;
}

struct Candidate {
    std::string id;
    geometry::Aabb box; ///< In the frame of the run.
};

/// Cabinets not in `taken` that stand in the row of `run`: same direction, height and depth range.
std::vector<Candidate> rowCandidates(const Project& project, const detail::CabinetRun& run, bool worktop,
                                     const std::set<std::string>& taken) {
    constexpr double kLevel = 1.0; // the builders' own tolerance for tops and floors
    std::vector<Candidate> out;
    for (const Item& item : project.items) {
        if (!item.isCabinet() || taken.count(item.id()) != 0) continue;
        const geometry::Transform relative = run.reference.inverse() * item.placement();
        if (!detail::sameRunRotation(relative) || (!worktop && std::fabs(relative.origin.z) > kLevel)) continue;
        const auto assembly = generateItem(project, item.id());
        if (!assembly || assembly.value().bounds().empty()) continue;
        const geometry::Aabb b = assembly.value().bounds().transformed(relative);
        if (worktop && std::fabs(b.max.z - run.box.max.z) > kLevel) continue;
        const double shared = std::min(b.max.y, run.box.max.y) - std::max(b.min.y, run.box.min.y);
        if (shared < std::min(b.max.y - b.min.y, run.box.max.y - run.box.min.y) / 2) continue; // another row
        out.push_back({item.id(), b});
    }
    return out;
}

/// What became of a build that lost cabinets.
struct Adapted {
    std::vector<std::string> replacements; ///< Item ids.
    int lostCutouts = 0;
};

/// Rewrites `stored` (as parsed from `record`) for the cabinets that are left and the ones now in the
/// place of deleted ones, and moves the cut-outs along. nullopt = a run has no cabinet left.
std::optional<Adapted> adaptToMissing(const Project& project, const Found& found, Stored& stored) {
    const Json& record = *found.record;
    const bool worktop = stored.kind == KitchenKind::Worktop;
    const bool corner = worktop && stored.worktop.corner.has_value();
    const Project without = withoutItems(project, found.ids);
    std::set<std::string> taken = coveredCabinets(project, stored.kind);
    Adapted out;
    for (int leg = 0; leg < (corner ? 2 : 1); ++leg) {
        std::vector<std::string>& ids =
            !worktop ? stored.plinth.itemIds : leg == 0 ? stored.worktop.itemIds : stored.worktop.corner->itemIds;
        std::vector<std::string> left, missing;
        for (const std::string& id : ids) {
            const Item* item = without.findItem(id);
            (item != nullptr && item->isCabinet() ? left : missing).push_back(id);
        }
        if (left.empty()) return std::nullopt;
        std::vector<Candidate> replacements;
        std::optional<double> oldStart; ///< Old left end of the run, in the frame of the remaining cabinets.
        double newStart = 0, newEnd = 0;
        if (!missing.empty()) {
            const auto run = detail::analyzeRun(without, left, worktop ? "worktop" : "plinth");
            if (!run) {
                ids = left; // the builder reports why
                continue;
            }
            geometry::Aabb old;
            for (const std::string& id : found.ids) {
                const auto piece = generateItem(project, id);
                if (!piece || piece.value().bounds().empty()) continue;
                const geometry::Aabb b = piece.value().bounds().transformed(run.value().reference.inverse() *
                                                                            project.findItem(id)->placement());
                old.expand(b.min);
                old.expand(b.max);
            }
            newStart = run.value().box.min.x;
            newEnd = run.value().box.max.x;
            if (!old.empty()) {
                if (worktop && !corner) oldStart = old.min.x + stored.worktop.leftOverhang;
                for (Candidate& c : rowCandidates(without, run.value(), worktop, taken)) {
                    const double middle = (c.box.min.x + c.box.max.x) / 2;
                    if (middle <= old.min.x || middle >= old.max.x) continue;
                    newStart = std::min(newStart, c.box.min.x);
                    newEnd = std::max(newEnd, c.box.max.x);
                    left.push_back(c.id);
                    taken.insert(c.id);
                    out.replacements.push_back(c.id);
                    replacements.push_back(std::move(c));
                }
            }
            ids = left;
        }
        if (!worktop) continue;

        std::vector<WorktopCutout>& cutouts = leg == 0 ? stored.worktop.cutouts : stored.worktop.corner->cutouts;
        Json anchors = record.contains("anchors") ? record.at("anchors").at(static_cast<std::size_t>(leg)) : Json::array();
        std::vector<WorktopCutout> kept;
        Json keptAnchors = Json::array();
        for (std::size_t i = 0; i < cutouts.size(); ++i) {
            WorktopCutout cut = cutouts[i];
            Json anchor = i < anchors.size() ? anchors[i] : Json();
            bool lost = false;
            if (missing.empty()) {
                // This run is complete: the cut-outs follow as usual.
            } else if (anchor.is_null()) {
                // Over a joint or a gap: stays where it is, when that place is known and still covered.
                if (oldStart) cut.centerX += *oldStart - newStart;
                lost = !oldStart || cut.centerX <= 0 || cut.centerX >= newEnd - newStart;
            } else if (std::find(missing.begin(), missing.end(), anchor.at("cabinet").get<std::string>()) != missing.end()) {
                const Candidate* now = missing.size() == 1 && replacements.size() == 1 ? &replacements.front() : nullptr;
                if (now == nullptr && oldStart) {
                    const double middle = *oldStart + cut.centerX - anchor.at("offset").get<double>();
                    for (const Candidate& c : replacements)
                        if (middle > c.box.min.x && middle < c.box.max.x) now = &c;
                }
                lost = now == nullptr;
                if (now != nullptr) anchor["cabinet"] = now->id;
            }
            if (lost) {
                ++out.lostCutouts;
                continue;
            }
            kept.push_back(cut);
            keptAnchors.push_back(std::move(anchor));
        }
        cutouts = std::move(kept);
        followCabinets(without, ids, keptAnchors, cutouts);
    }
    return out;
}

/// Cabinets standing directly beside a run of `stored` that no build of the same kind covers.
/// Only cabinets the builder accepts are returned; `stored` is extended by them.
std::vector<std::string> extendRuns(const Project& project, const Project& without, Stored& stored) {
    std::set<std::string> taken = coveredCabinets(project, stored.kind);
    std::vector<std::string> added;
    const bool worktop = stored.kind == KitchenKind::Worktop;
    const auto idsOf = [&](Stored& s, int leg) -> std::vector<std::string>& {
        return !worktop ? s.plinth.itemIds : leg == 0 ? s.worktop.itemIds : s.worktop.corner->itemIds;
    };
    const int legs = worktop && stored.worktop.corner ? 2 : 1;
    for (int leg = 0; leg < legs; ++leg) taken.insert(idsOf(stored, leg).begin(), idsOf(stored, leg).end());
    for (int leg = 0; leg < legs; ++leg) {
        if (std::none_of(without.items.begin(), without.items.end(),
                         [&](const Item& i) { return i.isCabinet() && taken.count(i.id()) == 0; }))
            break;
        const auto run = detail::analyzeRun(without, idsOf(stored, leg), "worktop");
        if (!run) continue;
        const geometry::Aabb box = run.value().box;
        const std::vector<Candidate> candidates = rowCandidates(without, run.value(), worktop, taken);
        // Walks outwards from both ends of the run; with `check` every step must build, and a refused
        // cabinet ends that side.
        const auto grow = [&](bool check) -> std::pair<Stored, std::vector<std::string>> {
            Stored grown = stored;
            std::vector<std::string> ids;
            for (const bool left : {false, true}) {
                double end = left ? box.min.x : box.max.x;
                for (bool found = true; found;) {
                    found = false;
                    for (const Candidate& c : candidates) {
                        if (std::fabs((left ? c.box.max.x : c.box.min.x) - end) > detail::kRunFlushTolerance) continue;
                        Stored next = grown;
                        idsOf(next, leg).push_back(c.id);
                        if (left && worktop) // cut-outs are measured from the left end of the run
                            for (WorktopCutout& cut : leg == 0 ? next.worktop.cutouts : next.worktop.corner->cutouts)
                                cut.centerX += end - c.box.min.x;
                        if (check && !rebuild(without, next)) continue;
                        grown = std::move(next);
                        ids.push_back(c.id);
                        end = left ? c.box.min.x : c.box.max.x;
                        found = true;
                        break;
                    }
                }
            }
            return {std::move(grown), std::move(ids)};
        };
        auto [next, ids] = grow(false); // all at once: one trial build in the usual case
        if (ids.empty()) continue;
        if (!rebuild(without, next)) std::tie(next, ids) = grow(true);
        stored = std::move(next);
        taken.insert(ids.begin(), ids.end());
        added.insert(added.end(), ids.begin(), ids.end());
    }
    return added;
}

struct Evaluation {
    KitchenBuildStatus status;
    Rebuild next;
};

/// `extend`: also cover the cabinets that were placed beside the run.
Evaluation evaluate(const Project& project, const Found& found, bool extend) {
    Evaluation e;
    KitchenBuildStatus& s = e.status;
    s.key = found.ids.front();
    s.pieceIds = found.ids;
    const Item& first = *project.findItem(s.key);
    s.name = first.name();
    if (first.panel() != nullptr && first.panel()->panel.role == domain::PartRole::Plinth) s.kind = KitchenKind::Plinth;
    if (found.record == nullptr) {
        s.problem = KitchenProblem::NoStoredSettings;
        s.message = "\"" + s.name + "\" has no stored settings (made before they were saved, or by hand); "
                    "delete it and add it again.";
        return e;
    }
    try {
        const Json& record = *found.record;
        Stored stored = parseStored(record);
        s.kind = stored.kind;
        s.name = stored.kind == KitchenKind::Worktop ? stored.worktop.name : stored.plinth.name;
        std::vector<std::string> missing, turned;
        for (const Json& cabinet : record.at("cabinets")) {
            const std::string id = cabinet.at("id").get<std::string>();
            const Item* item = project.findItem(id);
            if (item == nullptr || !item->isCabinet()) {
                missing.push_back(cabinet.at("name").get<std::string>() + " (" + id + ")");
                continue;
            }
            const Json axes = axesJson(item->placement());
            const Json& was = cabinet.at("axes");
            for (std::size_t i = 0; i < axes.size(); ++i)
                if (std::fabs(axes[i].get<double>() - was.at(i).get<double>()) > 1e-9) {
                    turned.push_back(item->name() + " (" + id + ")");
                    break;
                }
        }
        if (!missing.empty() || !turned.empty()) {
            s.problem = missing.empty() ? KitchenProblem::CabinetTurned : KitchenProblem::CabinetMissing;
            s.cabinets = missing.empty() ? turned : missing;
            std::string names;
            for (const auto& n : s.cabinets) names += (names.empty() ? "" : ", ") + n;
            s.message = (missing.empty() ? "Turned since it was made: " : "Deleted since it was made: ") + names + ".";
            s.handEdits = handEditsOf(project, record, {});
            if (s.problem == KitchenProblem::CabinetTurned || !turned.empty()) return e;
        }
        const Project without = withoutItems(project, found.ids);
        if (missing.empty()) {
            stored = currentRequest(without, record);
        } else {
            const auto adapted = adaptToMissing(project, found, stored);
            if (!adapted) return e;
            for (const std::string& id : adapted->replacements)
                s.replacements.push_back(project.findItem(id)->name() + " (" + id + ")");
            s.lostCutouts = adapted->lostCutouts;
        }
        {
            Stored extended = stored;
            for (const std::string& id : extendRuns(project, without, extended))
                s.neighbours.push_back(project.findItem(id)->name() + " (" + id + ")");
            if (extend) stored = std::move(extended);
        }
        auto next = rebuild(without, stored);
        if (!next && !missing.empty()) {
            s.refusal = next.error().message;
            return e;
        }
        if (!next) {
            s.problem = KitchenProblem::Refused;
            s.message = next.error().message;
            s.handEdits = handEditsOf(project, record, {});
            return e;
        }
        e.next = std::move(next.value());
        s.notes = e.next.notes;
        s.handEdits = handEditsOf(project, record, e.next.items);

        s.adaptable = !missing.empty();
        s.changed = s.adaptable || e.next.items.size() != found.ids.size();
        for (const Item& item : e.next.items) {
            const Item* old = project.findItem(item.id());
            KitchenPieceChange c;
            c.itemId = item.id();
            c.name = item.name();
            c.newLength = paramLength(project, item, false);
            c.newDepth = paramLength(project, item, true);
            if (c.newLength == 0) { // a generic material that is not in the library yet
                const auto& graph = item.panel()->panel.parameters;
                if (const auto v = graph.value(furniture::panel_param::kLength)) c.newLength = v.value();
                if (const auto v = graph.value(furniture::panel_param::kWidth)) c.newDepth = v.value();
            }
            if (old != nullptr && std::find(found.ids.begin(), found.ids.end(), item.id()) != found.ids.end()) {
                c.name = old->name();
                c.oldLength = paramLength(project, *old, false);
                c.oldDepth = paramLength(project, *old, true);
                const Prints a = printsOf(*old), b = printsOf(item);
                if (a.size != b.size || a.shape != b.shape || a.machining != b.machining || a.other != b.other ||
                    !geometry::approxEqual(old->placement(), item.placement(), 1e-6))
                    s.changed = true;
            } else {
                s.changed = true;
            }
            s.pieces.push_back(std::move(c));
        }
        for (const std::string& id : found.ids) {
            if (std::any_of(e.next.items.begin(), e.next.items.end(), [&](const Item& i) { return i.id() == id; }))
                continue;
            const Item& old = *project.findItem(id);
            s.pieces.push_back({id, old.name(), paramLength(project, old, false), 0, paramLength(project, old, true), 0});
        }
    } catch (const Json::exception&) {
        s.problem = KitchenProblem::Unreadable;
        s.message = "The stored settings of \"" + s.name + "\" cannot be read; delete it and add it again.";
    }
    return e;
}

/// Puts `next` in the place of the items `oldIds`; groups, names chosen by the user, unknown
/// item keys and drawing edits of surviving ids are kept.
void swapPieces(Project& project, const std::vector<std::string>& oldIds, const Json* record, Rebuild next,
                Affected& affected) {
    const auto isOld = [&](const std::string& id) { return std::find(oldIds.begin(), oldIds.end(), id) != oldIds.end(); };
    std::map<std::string, std::string> recordedName;
    if (record != nullptr && record->contains("pieces"))
        for (const Json& piece : record->at("pieces"))
            recordedName[piece.value("id", std::string())] = piece.value("name", std::string());

    std::string group;
    for (const std::string& id : oldIds)
        if (group.empty()) group = parentGroupOf(project, id);

    std::vector<std::string> newIds;
    for (Item& item : next.items) {
        newIds.push_back(item.id());
        const Item* old = isOld(item.id()) ? project.findItem(item.id()) : nullptr;
        if (old == nullptr) continue;
        const auto name = recordedName.find(item.id());
        if (name != recordedName.end() && old->name() != name->second) item.panel()->panel.name = old->name();
        for (auto it = old->extra.begin(); it != old->extra.end(); ++it)
            if (!item.extra.contains(it.key())) item.extra[it.key()] = it.value();
    }

    if (!group.empty())
        for (Group& g : project.groups)
            if (g.id == group)
                for (const std::string& id : newIds)
                    if (parentGroupOf(project, id).empty()) g.members.push_back(id);

    std::size_t at = project.items.size();
    for (std::size_t i = project.items.size(); i-- > 0;)
        if (isOld(project.items[i].id())) {
            at = i;
            project.items.erase(project.items.begin() + static_cast<std::ptrdiff_t>(i));
        }
    at = std::min(at, project.items.size());
    project.items.insert(project.items.begin() + static_cast<std::ptrdiff_t>(at), next.items.begin(), next.items.end());

    for (const std::string& id : oldIds) {
        if (std::find(newIds.begin(), newIds.end(), id) != newIds.end()) continue;
        detachFromGroups(project, id);
        affected.items.push_back(id);
        const std::string drawing = assemblyDrawingId(id);
        if (project.drawingEdits.erase(drawing) != 0) affected.drawings.push_back(drawing);
    }
    affected.items.insert(affected.items.end(), newIds.begin(), newIds.end());
    if (next.material) project.libraries.materials.push_back(*next.material), affected.libraries = true;
    if (next.band) project.libraries.edgeBands.push_back(*next.band), affected.libraries = true;
}

} // namespace

Project withoutItems(const Project& project, const std::vector<std::string>& itemIds) {
    Project out = project;
    out.items.erase(std::remove_if(out.items.begin(), out.items.end(),
                                   [&](const Item& i) {
                                       return std::find(itemIds.begin(), itemIds.end(), i.id()) != itemIds.end();
                                   }),
                    out.items.end());
    return out;
}

namespace detail {

void stampWorktop(const Project& project, const WorktopRequest& request, const WorktopPlan&,
                  std::vector<Item>& items) {
    // The settings actually used: a later rebuild must not pick another material or band.
    WorktopRequest stored = request;
    if (!items.empty()) {
        const furniture::PanelDefinition& def = items.front().panel()->panel;
        stored.materialId = def.material.str();
        for (const Item& item : items)
            for (const auto& edge : item.panel()->panel.edges)
                if (edge) stored.frontBandId = edge->str();
    }
    std::vector<std::string> cabinets = stored.itemIds;
    if (stored.corner) cabinets.insert(cabinets.end(), stored.corner->itemIds.begin(), stored.corner->itemIds.end());
    Json record = buildRecord(project, KitchenKind::Worktop, requestJson(stored), cabinets, items);
    record["anchors"] = Json::array({anchorsJson(project, stored.itemIds, stored.cutouts),
                                     stored.corner ? anchorsJson(project, stored.corner->itemIds, stored.corner->cutouts)
                                                   : Json::array()});
    stamp(items, record);
}

void stampPlinth(const Project& project, const PlinthRequest& request, const PlinthPlan& plan,
                 std::vector<Item>& items) {
    PlinthRequest stored = request;
    stored.materialId = plan.materialId;
    stamp(items, buildRecord(project, KitchenKind::Plinth, requestJson(stored), stored.itemIds, items));
}

} // namespace detail

std::vector<KitchenBuildStatus> planKitchenUpdate(const Project& project, const std::set<std::string>& extend) {
    std::vector<KitchenBuildStatus> out;
    for (const Found& found : findBuilds(project))
        out.push_back(evaluate(project, found, extend.count(found.ids.front()) != 0).status);
    return out;
}

core::Result<StoredKitchenBuild> storedKitchenBuild(const Project& project, const std::string& itemId) {
    const Item* item = project.findItem(itemId);
    if (item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".", itemId);
    const Json* record = recordOf(*item);
    if (record == nullptr)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "\"" + item->name() + "\" has no stored settings (made before they were saved, or by hand); "
                               "delete it and add it again.",
                               itemId);
    for (const Found& found : findBuilds(project)) {
        if (std::find(found.ids.begin(), found.ids.end(), itemId) == found.ids.end()) continue;
        try {
            Stored stored = parseStored(*found.record);
            const auto& cabinets = found.record->at("cabinets");
            const bool complete = std::all_of(cabinets.begin(), cabinets.end(), [&](const Json& cabinet) {
                return project.findItem(cabinet.at("id").get<std::string>()) != nullptr;
            });
            if (complete || !adaptToMissing(project, found, stored)) stored = currentRequest(project, *found.record);
            StoredKitchenBuild out;
            out.kind = stored.kind;
            out.key = found.ids.front();
            out.pieceIds = found.ids;
            if (stored.kind == KitchenKind::Worktop) out.worktop = stored.worktop;
            else out.plinth = stored.plinth;
            out.handEdits = evaluate(project, found, false).status.handEdits;
            return out;
        } catch (const Json::exception&) {
            break;
        }
    }
    return core::makeError(core::ErrorCode::InvalidArgument,
                           "The stored settings of \"" + item->name() + "\" cannot be read; delete it and add it again.",
                           itemId);
}

namespace commands {

Command updateKitchen(std::set<std::string> overwrite, std::set<std::string> extend, std::set<std::string> adapt) {
    Command c;
    c.label = CommandLabel{"Update worktops and plinths", {}};
    c.apply = [overwrite, extend, adapt](Project& p) -> core::Result<Affected> {
        Affected affected;
        // Keys first: rebuilding one build changes the item list the others are found in.
        std::vector<std::string> keys;
        for (const Found& found : findBuilds(p)) keys.push_back(found.ids.front());
        for (const std::string& key : keys) {
            for (const Found& found : findBuilds(p)) {
                if (found.ids.front() != key) continue;
                Evaluation e = evaluate(p, found, extend.count(key) != 0);
                const KitchenBuildStatus& s = e.status;
                const bool planned = s.problem == KitchenProblem::None || (s.adaptable && adapt.count(key) != 0);
                if (!planned || !s.changed) break;
                if (!s.handEdits.empty() && overwrite.count(key) == 0) break;
                const Json record = *found.record; // swapPieces erases the items that hold it
                swapPieces(p, found.ids, &record, std::move(e.next), affected);
                break;
            }
        }
        if (affected.items.empty())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "There is no worktop or plinth to update: none differs from its cabinets, or the "
                                   "ones that do cannot be updated or were edited by hand.");
        return affected;
    };
    return c;
}

Command replaceWorktop(std::string itemId, WorktopRequest request) {
    Command c;
    c.label = CommandLabel{"Edit worktop {0}", {request.name}};
    c.apply = [itemId, request](Project& p) -> core::Result<Affected> {
        auto stored = storedKitchenBuild(p, itemId);
        if (!stored) return stored.error();
        if (stored.value().kind != KitchenKind::Worktop)
            return core::makeError(core::ErrorCode::InvalidArgument, "\"" + itemId + "\" is not a worktop.", itemId);
        const std::vector<std::string> oldIds = stored.value().pieceIds;
        const Json record = *recordOf(*p.findItem(itemId));
        Stored next;
        next.kind = KitchenKind::Worktop;
        next.worktop = request;
        auto built = rebuild(withoutItems(p, oldIds), next);
        if (!built) return built.error();
        Affected affected;
        swapPieces(p, oldIds, &record, std::move(built.value()), affected);
        return affected;
    };
    return c;
}

} // namespace commands

} // namespace fos::project
