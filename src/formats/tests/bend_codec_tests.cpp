// SPDX-License-Identifier: AGPL-3.0-only
// Part::bend (ADR-0009) in the JSON codec: round trip, defaults, unchanged flat parts, errors.
#include "fos/formats/codec.hpp"
#include "fos/formats/obj_export.hpp"
#include "model_equality.hpp"
#include "shape_fixtures.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using namespace fos::formats;
using ::testing::HasSubstr;

namespace {
constexpr double kHalfPi = 3.14159265358979323846 / 2;

domain::Part bentPart() {
    domain::Part p;
    p.id = domain::PartId("door/panel");
    p.name = "Radius door";
    p.role = domain::PartRole::Door;
    p.thickness = 16;
    p.width = 700;
    p.material = domain::MaterialId("mat.flex16");
    domain::PartBend b;
    b.radius = 416; // outer
    b.radiusOn = domain::BendSurface::Outer;
    b.angle = 60;
    b.direction = domain::BendDirection::TowardB;
    b.developedOn = domain::BendSurface::Outer;
    b.straightBefore = 25.5;
    p.bend = b;
    p.length = 25.5 + kHalfPi * 2 / 3 * 416 + 10; // 60 deg on the outer radius + 10 lead-out
    return p;
}

std::string partError(const Json& part) {
    auto decoded = partFromJson(part, "/p");
    EXPECT_FALSE(decoded.ok()) << part.dump();
    return decoded.ok() ? std::string() : decoded.error().message;
}
} // namespace

TEST(BendCodec, RoundTripIsLossless) {
    const domain::Part p = bentPart();
    const Json j = toJson(p);
    ASSERT_TRUE(j.contains("bend"));
    EXPECT_EQ(j["bend"]["direction"], "b");
    EXPECT_EQ(j["bend"]["radiusOn"], "outer");
    EXPECT_EQ(j["bend"]["developedOn"], "outer");
    EXPECT_EQ(j["bend"]["straightBefore"].get<double>(), 25.5);
    auto back = partFromJson(j);
    ASSERT_TRUE(back.ok()) << back.error().message;
    formats::test::expectEqual(back.value(), p, "part");
    // Re-encoding gives the same text.
    EXPECT_EQ(toJson(back.value()).dump(), j.dump());
}

TEST(BendCodec, FlatPartsHaveNoKey) {
    const domain::Part flat = formats::test::roundedPanel();
    EXPECT_FALSE(toJson(flat).contains("bend"));
    domain::Part plain;
    plain.id = domain::PartId("x");
    plain.length = 100;
    plain.width = 50;
    plain.thickness = 18;
    EXPECT_FALSE(toJson(plain).contains("bend"));
}

TEST(BendCodec, DefaultsOnLoad) {
    auto b = bendFromJson(Json{{"radius", 300}, {"angle", 90}});
    ASSERT_TRUE(b.ok()) << b.error().message;
    EXPECT_EQ(b.value().direction, domain::BendDirection::TowardA);
    EXPECT_EQ(b.value().radiusOn, domain::BendSurface::Inner);
    EXPECT_EQ(b.value().developedOn, domain::BendSurface::Neutral);
    EXPECT_EQ(b.value().straightBefore, 0);
}

TEST(BendCodec, SchemaErrors) {
    EXPECT_FALSE(bendFromJson(Json{{"angle", 90}}).ok()); // radius required
    auto bad = bendFromJson(Json{{"radius", 300}, {"angle", 90}, {"direction", "c"}}, "/b");
    ASSERT_FALSE(bad.ok());
    EXPECT_THAT(bad.error().message, HasSubstr("/b/direction"));
    EXPECT_THAT(bad.error().message, HasSubstr("\"a\", \"b\""));
    EXPECT_FALSE(bendFromJson(Json{{"radius", 300}, {"angle", 90}, {"extra", 1}}).ok());
    EXPECT_FALSE(bendFromJson(Json{{"radius", -1}, {"angle", 90}}).ok());
    auto wide = bendFromJson(Json{{"radius", 300}, {"angle", 270}}, "/b");
    ASSERT_FALSE(wide.ok());
    EXPECT_THAT(wide.error().message, HasSubstr("/b/angle: expected at most 180"));
}

TEST(BendCodec, PartChecksTheBendAgainstItsSize) {
    Json j = toJson(bentPart());
    j["length"] = 50; // shorter than lead-in + arc
    EXPECT_THAT(partError(j), HasSubstr("/p/bend: The developed length 50 mm is shorter"));
    j = toJson(bentPart());
    j["bend"]["radius"] = 10; // outer radius below the thickness
    EXPECT_THAT(partError(j), HasSubstr("no inner radius"));
    // A bend together with a shape is refused.
    Json shaped = toJson(formats::test::roundedPanel());
    shaped["bend"] = Json{{"radius", 300}, {"angle", 10}};
    EXPECT_THAT(partError(shaped), HasSubstr("cannot also have a \"shape\""));
}

TEST(BendObj, BentPartIsExportedAsItsSweptBody) {
    domain::Model m;
    domain::Assembly a;
    a.id = domain::AssemblyId("door");
    a.parts.push_back(bentPart());
    m.assemblies.push_back(a);
    ObjExportOptions options;
    options.mtlFileName = "m.mtl";
    auto out = exportObj(m, options);
    ASSERT_TRUE(out.ok()) << out.error().message;
    const std::string& obj = out.value().obj;
    EXPECT_THAT(obj, HasSubstr("# Bent parts: the panel bent along its length"));
    EXPECT_THAT(obj, HasSubstr("bent R 416 outer, 60 deg, face B inside"));
    const auto body = domain::bentPartMesh(bentPart(), kObjChordTolerance);
    std::size_t v = 0, f = 0;
    for (std::size_t pos = 0; (pos = obj.find("\nv ", pos)) != std::string::npos; ++pos) ++v;
    for (std::size_t pos = 0; (pos = obj.find("\nf ", pos)) != std::string::npos; ++pos) ++f;
    EXPECT_EQ(v, body.mesh.positions.size());
    EXPECT_EQ(f, body.mesh.triangleCount());
    // A flat model keeps the old header.
    domain::Model flat;
    EXPECT_THAT(exportObj(flat, options).value().obj, ::testing::Not(HasSubstr("Bent parts")));
}
