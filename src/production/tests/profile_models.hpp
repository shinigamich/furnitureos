// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Hand-built models with profile parts (ADR-0010), shared by the profile tests.
#include "fos/domain/model.hpp"

#include <string>

namespace fos::production::testing {

inline domain::ProfilePart profilePart(const std::string& id, const std::string& name, const domain::ProfileSection& s,
                                       double length, double startAngle = 0, double endAngle = 0) {
    domain::ProfilePart p;
    p.id = domain::PartId(id);
    p.name = name;
    p.section = s.id;
    p.outline = s.outline;
    p.length = length;
    p.startCut.angle = startAngle;
    p.endCut.angle = endAngle;
    return p;
}

/// Sections: square tube 20 x 20 x 2 (6000 mm bars, 4.25 per metre) and the cove cornice
/// (2700 mm bars, unpriced). Assembly "frame": a 720 post, two 600 and two 400 tube rails
/// mitred +45 at both ends. Assembly "top": two 1200 cornice pieces and one 650 mitred 45 / 0.
inline domain::Model profileModel() {
    domain::Model m;
    auto sections = domain::builtinProfileSections();
    domain::ProfileSection tube = sections[1];
    tube.pricePerMetre = 4.25;
    domain::ProfileSection cornice = sections[5];
    m.profileSections = {tube, cornice};
    domain::Assembly frame;
    frame.id = domain::AssemblyId("frame");
    frame.name = "Frame";
    frame.profiles.push_back(profilePart("frame/post", "Post", tube, 720));
    frame.profiles.push_back(profilePart("frame/top", "Rail", tube, 600, 45, 45));
    frame.profiles.push_back(profilePart("frame/bottom", "Rail", tube, 600, 45, 45));
    frame.profiles.push_back(profilePart("frame/left", "Stile", tube, 400, 45, 45));
    frame.profiles.push_back(profilePart("frame/right", "Stile", tube, 400, 45, 45));
    domain::Assembly top;
    top.id = domain::AssemblyId("top");
    top.name = "Top";
    top.profiles.push_back(profilePart("top/front", "Cornice", cornice, 1200));
    top.profiles.push_back(profilePart("top/back", "Cornice", cornice, 1200));
    top.profiles.push_back(profilePart("top/side", "Cornice return", cornice, 650, 45, 0));
    m.assemblies = {frame, top};
    return m;
}

} // namespace fos::production::testing
