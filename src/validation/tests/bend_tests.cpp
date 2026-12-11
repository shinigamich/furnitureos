// SPDX-License-Identifier: AGPL-3.0-only
/// Bent parts (ADR-0009): bend checks, the generic minimum-radius heuristic and interference of
/// the bent body (not of its bounding box).
#include "test_support.hpp"

#include <cmath>

using namespace fos;
using namespace fos::validation;
using namespace fos::validation::test;
using geometry::Transform;

namespace {
constexpr double kHalfPi = 3.14159265358979323846 / 2;

/// Quarter bend toward face A, R_i 300, T 18, lead-in 100, lead-out 50, 600 wide, at the origin:
/// the arc's centre is (100, *, 318); the material lies between radius 300 and 318 there.
domain::Part bentPanel(double innerRadius = 300) {
    domain::Part p = board("bent", 0, 600);
    p.name = "Radius panel";
    domain::PartBend b;
    b.radius = innerRadius;
    b.angle = 90;
    b.straightBefore = 100;
    p.bend = b;
    p.length = 100 + kHalfPi * (innerRadius + 9) + 50;
    return p;
}

/// A cube of `size` with its minimum corner at (x, y, z).
domain::Part cube(const std::string& id, double x, double y, double z, double size = 100) {
    return board(id, size, size, Transform::translation({x, y, z}), "mat.pb18", size);
}

std::size_t interferences(const ValidationReport& r) { return count(r, "validation.interference.parts"); }
} // namespace

TEST(BendValidation, ValidBendHasNoFindings) {
    const auto r = validateModel(libraryModel({bentPanel()}));
    EXPECT_EQ(count(r, "validation.bend.invalid"), 0u) << toText(r);
    EXPECT_EQ(count(r, "validation.bend.tight_radius"), 0u) << toText(r);
    EXPECT_EQ(count(r, "validation.bend.with_shape"), 0u);
}

TEST(BendValidation, TightRadiusIsAGenericHeuristicWarning) {
    // 100 < 8 x 18 = 144.
    const auto r = validateModel(libraryModel({bentPanel(100)}));
    ASSERT_EQ(count(r, "validation.bend.tight_radius"), 1u) << toText(r);
    const std::string text = toText(r);
    EXPECT_NE(text.find("inner radius of 100 mm, less than 8 x its thickness of 18 mm (144 mm)"), std::string::npos) << text;
    EXPECT_NE(text.find("Generic heuristic"), std::string::npos);
    // Exactly 8 x T is fine.
    EXPECT_EQ(count(validateModel(libraryModel({bentPanel(144)})), "validation.bend.tight_radius"), 0u);
}

TEST(BendValidation, InvalidBendAndBendWithShapeAreErrors) {
    domain::Part shortPart = bentPanel();
    shortPart.length = 200; // lead-in 100 + arc 485 do not fit
    auto r = validateModel(libraryModel({shortPart}));
    EXPECT_EQ(count(r, "validation.bend.invalid"), 1u) << toText(r);
    domain::Part shaped = bentPanel();
    shaped.shape = domain::PartShape{geometry::rectangleContour(shaped.length, 600), {}, {}};
    r = validateModel(libraryModel({shaped}));
    EXPECT_EQ(count(r, "validation.bend.with_shape"), 1u) << toText(r);
}

TEST(BendValidation, PartInsideTheCurveDoesNotInterfere) {
    // Cube x 150..250, z 80..180: inside the bent panel's bounding box (x 0..418, z 0..368), but
    // every corner is closer than 300 to the arc centre (100, 318), e.g. (250, 80): 281.3 mm.
    const auto r = validateModel(libraryModel({bentPanel(), cube("inside", 150, 0, 80)}));
    EXPECT_EQ(interferences(r), 0u) << toText(r);
    EXPECT_EQ(r.stats.partPairsTested, 1u);
}

TEST(BendValidation, PartThroughTheArcIsReported) {
    // Cube x 380..480, z 100..200: at z = 200 the material spans x 375.8 .. 395.3.
    const auto r = validateModel(libraryModel({bentPanel(), cube("through", 380, 0, 100)}));
    EXPECT_EQ(interferences(r), 1u) << toText(r);
    // On the lead-in: cube resting on face A (z = 18) of the flat part does not interfere, one
    // sunk 5 mm into it does.
    EXPECT_EQ(interferences(validateModel(libraryModel({bentPanel(), cube("on", 0, 0, 18, 50)}))), 0u);
    EXPECT_EQ(interferences(validateModel(libraryModel({bentPanel(), cube("in", 0, 0, 13, 50)}))), 1u);
}

TEST(BendValidation, AcrossAssembliesUsesTheBentBody) {
    domain::Model m = libraryModel({bentPanel()});
    domain::Assembly other;
    other.id = domain::AssemblyId("a2");
    other.name = "Other";
    other.parts = {cube("inside", 150, 0, 80)};
    m.assemblies.push_back(other);
    auto r = validateModel(m);
    EXPECT_EQ(count(r, "validation.interference.assemblies"), 0u) << toText(r);
    m.assemblies[1].parts = {cube("through", 380, 0, 100)};
    r = validateModel(m);
    EXPECT_EQ(count(r, "validation.interference.assemblies"), 1u) << toText(r);
}
