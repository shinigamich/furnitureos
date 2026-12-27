// SPDX-License-Identifier: AGPL-3.0-only
#include "job_pack_sections.hpp"

#include "fos/core/units.hpp"
#include "fos/production/html.hpp"

namespace fos::production::jobpack {
namespace {

std::string esc(std::string_view s) { return escapeXml(s); }
std::string mm(double v) { return core::formatLength(v); }
std::string metres(double mmValue) { return core::formatLength(mmValue / 1000.0, 3); }

std::string th(const Say& say, std::initializer_list<const char*> cells) {
    std::string out = "<thead><tr>";
    for (const char* c : cells) out += "<th>" + say(c) + "</th>";
    return out + "</tr></thead>\n";
}

std::string td(const std::string& escapedCell, const char* cls = nullptr) {
    return cls ? "<td class=\"" + std::string(cls) + "\">" + escapedCell + "</td>"
               : "<td>" + escapedCell + "</td>";
}

std::string preMillHtml(const Say& say, double preMill) {
    return preMill > 0 ? "<p class=\"note\">" + say(preMillJobNote(preMill)) + "</p>\n" : std::string();
}

std::string bandTitle(const Say& say, const domain::EdgeBandId& id, const std::string& name, bool missing) {
    return missing ? say("{0} (MISSING edge band)", {id.str()}) : esc(name + " (" + id.str() + ")");
}

} // namespace

std::string Say::operator()(const std::string& text, std::initializer_list<std::string> values) const {
    const std::string form = escapeXml(translate_ ? translate_(text) : text);
    std::string out;
    for (std::size_t i = 0; i < form.size(); ++i) {
        const bool insert = form[i] == '{' && i + 2 < form.size() && form[i + 2] == '}' && form[i + 1] >= '0' &&
                            static_cast<std::size_t>(form[i + 1] - '0') < values.size();
        if (!insert) {
            out += form[i];
            continue;
        }
        out += escapeXml(*(values.begin() + (form[i + 1] - '0')));
        i += 2;
    }
    return out;
}

std::string emptyNote(const Say& say) { return "<p class=\"empty\">" + say("none") + "</p>\n"; }

std::string edgeBandingJobsHtml(const Say& say, const EdgeBandingJobs& jobs) {
    if (jobs.groups.empty() && jobs.contour.empty()) return emptyNote(say);
    std::string out = "<p class=\"note\">" + say(kBandingOrderNote) + " " +
                      say("Overhang per strip end: {0} mm. Lengths in mm.", {mm(jobs.overhangPerEnd)}) + "</p>\n";
    for (const auto& g : jobs.groups) {
        out += "<h3>" + bandTitle(say, g.edgeBandId, g.name, g.missing);
        if (!g.missing) out += say(" - {0} x {1} mm", {mm(g.thickness), mm(g.width)});
        out += "</h3>\n<p>" +
               say("{0} edge(s), applied {1} m, strips incl. overhang {2} m",
                   {std::to_string(g.edgeCount), metres(g.totalEdgeLength), metres(g.totalStripLength)}) +
               "</p>\n" + preMillHtml(say, g.preMill) +
               "<table>\n" +
               th(say, {"No.", "Part", "Part ID", "Cut L x W", "Edge", "Step", "Cut edge", "Edge length", "Strip length",
                   "Note"}) +
               "<tbody>\n";
        for (const auto& p : g.parts)
            for (std::size_t i = 0; i < p.edges.size(); ++i) {
                const auto& e = p.edges[i];
                out += "<tr>";
                if (i == 0) {
                    const std::string span = std::to_string(p.edges.size());
                    out += "<td rowspan=\"" + span + "\">" + std::to_string(p.partNumber) + "</td><td rowspan=\"" +
                           span + "\">" + esc(p.partName) + "</td><td rowspan=\"" + span + "\">" +
                           esc(p.partId.str()) + "</td><td rowspan=\"" + span + "\">" +
                           esc(mm(p.cutLength) + " x " + mm(p.cutWidth)) + "</td>";
                }
                out += td(esc(domain::toString(e.side))) +
                       td(std::to_string(e.step) + "/" + std::to_string(p.stepsTotal)) + td(esc(mm(e.cutEdgeLength))) +
                       td(esc(mm(e.edgeLength))) + td(esc(mm(e.stripLength))) +
                       td(i == 0 && p.otherBands ? say("other edges carry another band") : "");
                out += "</tr>\n";
            }
        out += "</tbody>\n</table>\n";
    }
    if (!jobs.contour.empty()) {
        out += "<h3>" + say("Shaped parts") + ": " + say(kContourBandingNote) + "</h3>\n<table>\n" +
               th(say, {"No.", "Part", "Part ID", "Blank L x W", "Band", "Strip", "Applied length", "Strip length"}) +
               "<tbody>\n";
        for (const auto& c : jobs.contour) {
            const std::string head = td(std::to_string(c.partNumber)) + td(esc(c.partName)) + td(esc(c.partId.str())) +
                                     td(esc(mm(c.cutLength) + " x " + mm(c.cutWidth)));
            if (c.strips.empty()) {
                out += "<tr>" + head + td("") + td("") + td(say("lengths unavailable (see warnings)")) + td("") + "</tr>\n";
                continue;
            }
            for (std::size_t i = 0; i < c.strips.size(); ++i) {
                const auto& s = c.strips[i];
                out += "<tr>" + head + td(esc(s.edgeBandId.str())) + td(std::to_string(i + 1)) + td(esc(mm(s.length))) +
                       td(esc(mm(s.stripLength))) + "</tr>\n";
            }
        }
        out += "</tbody>\n</table>\n";
        for (const auto& t : jobs.contourTotals)
            out += "<p>" + bandTitle(say, t.edgeBandId, t.name, t.missing) + ": " +
                   say("{0} contour strip(s), applied {1} m, strips {2} m",
                       {std::to_string(t.stripCount), metres(t.totalLength), metres(t.totalStripLength)}) +
                   "</p>\n" + preMillHtml(say, t.preMill);
    }
    return out;
}

std::string packingHtml(const Say& say, const PackingList& list) {
    if (list.assemblies.empty()) return emptyNote(say);
    std::string out = "<p class=\"note\">" +
                      say("Packages: panels stacked flat, largest at the bottom (simple first-fit heuristic); size = "
                          "largest panel + 2 x {0} mm padding; weight limit {1} kg. Weights are panels only, from "
                          "material densities; never estimated.",
                          {mm(list.options.padding), core::formatLength(list.options.maxPackageWeightKg, 2)}) +
                      "</p>\n";
    const auto weight = [&](const std::optional<double>& kg) {
        return kg ? say("{0} kg", {core::formatLength(*kg, 2)}) : say(weightText(kg));
    };
    for (const auto& a : list.assemblies) {
        out += "<h3>" + esc(a.assemblyName) + " (" + esc(a.assemblyId.str()) + ")</h3>\n";
        if (!a.packages.empty()) {
            out += "<table>\n" +
                   th(say, {"Package", "Size L x W x H (mm)", "Weight", "No.", "Panel", "Material", "L x W x T (mm)",
                       "Panel weight", "Packed"}) +
                   "<tbody>\n";
            for (const auto& p : a.packages) {
                std::string flags;
                if (p.overweight) flags += " " + say("OVERWEIGHT");
                if (p.oversize) flags += " " + say("OVERSIZE");
                for (std::size_t i = 0; i < p.parts.size(); ++i) {
                    const auto& part = p.parts[i];
                    out += "<tr>";
                    if (i == 0) {
                        const std::string span = std::to_string(p.parts.size());
                        out += "<td rowspan=\"" + span + "\"><strong>" + esc(p.id) + "</strong>" + flags +
                               "</td><td rowspan=\"" + span + "\">" +
                               esc(mm(p.length) + " x " + mm(p.width) + " x " + mm(p.height)) + "</td><td rowspan=\"" +
                               span + "\">" + weight(p.weightKg) + "</td>";
                    }
                    out += td(std::to_string(part.partNumber)) + td(esc(part.name)) + td(esc(part.materialName)) +
                           td(esc(mm(part.length) + " x " + mm(part.width) + " x " + mm(part.thickness))) +
                           td(weight(part.weightKg)) + td("<span class=\"box\"></span>", "c") + "</tr>\n";
                }
            }
            out += "</tbody>\n</table>\n";
        }
        if (!a.bag.empty()) {
            out += "<p><strong>" + say("Hardware bag {0}", {a.bag.id}) + "</strong></p>\n<table>\n" +
                   th(say, {"Group", "Hardware", "Article", "Kind", "Qty", "Total length (m)", "Packed"}) + "<tbody>\n";
            for (const auto& [group, lines] :
                 {std::pair{"Fittings", &a.bag.fittings}, std::pair{"Fasteners", &a.bag.fasteners}})
                for (const auto& l : *lines)
                    out += "<tr>" + td(say(group)) +
                           td(l.unknownDefinition ? say("{0} (UNKNOWN DEFINITION)", {l.name}) : esc(l.name)) + td(esc(l.article)) +
                           td(say(domain::toString(l.kind))) + td(std::to_string(l.quantity)) +
                           td(l.totalLengthM > 0 ? esc(core::formatLength(l.totalLengthM, 3)) : "") +
                           td("<span class=\"box\"></span>", "c") + "</tr>\n";
            out += "</tbody>\n</table>\n";
        }
    }
    return out;
}

std::string assemblySheetsHtml(const Say& say, const AssemblySheets& sheets) {
    if (sheets.sheets.empty()) return emptyNote(say);
    std::string out = "<p class=\"note\">" + say(kAssemblyOrderNote) + "</p>\n";
    for (const auto& s : sheets.sheets) {
        out += "<div class=\"item\"><h3>" + esc(s.assemblyName) + " (" + esc(s.assemblyId.str()) + ")</h3>\n<ol>\n";
        for (const auto& step : s.steps) {
            out += "<li><strong>" + say(step.title) + "</strong> - " + say(step.instruction) + "\n";
            if (!step.parts.empty()) {
                out += "<br>" + say("Parts") + ": ";
                for (std::size_t i = 0; i < step.parts.size(); ++i)
                    out += (i ? ", " : "") + std::string("#") + std::to_string(step.parts[i].partNumber) + " " +
                           esc(step.parts[i].name);
                out += "\n";
            }
            if (!step.hardware.empty()) {
                out += "<br>" + say("Hardware") + ": ";
                for (std::size_t i = 0; i < step.hardware.size(); ++i) {
                    const auto& h = step.hardware[i];
                    out += (i ? ", " : "") + std::to_string(h.quantity) + " x " +
                           (h.unknownDefinition ? say("{0} (UNKNOWN DEFINITION)", {h.name}) : esc(h.name));
                }
                out += "\n";
            }
            out += "</li>\n";
        }
        out += "</ol></div>\n";
    }
    return out;
}

} // namespace fos::production::jobpack
