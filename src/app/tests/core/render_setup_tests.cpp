// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/render_setup.hpp"
#include "fos/app/samples.hpp"
#include "fos/project/document.hpp"
#include "fos/project/file.hpp"
#include "fos/project/resolve.hpp"

#include <QDir>
#include <QImage>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <thread>

using namespace fos;
using namespace fos::app;

namespace {

project::Project kitchenSample() {
    for (const SampleProject& s : sampleProjects()) {
        const QByteArray text = sampleProjectText(s);
        if (!text.contains("Kitchen")) continue;
        auto loaded = project::parseProject(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
        if (loaded) return loaded.value().project;
    }
    ADD_FAILURE() << "kitchen sample not found";
    return {};
}

/// A room around the kitchen run: back wall behind the cabinets, a window in the right wall.
void addRoom(project::Project& p, const domain::Model& model) {
    geometry::Aabb b;
    for (const auto& a : model.assemblies) b.expand(a.bounds().transformed(a.placement));
    project::RoomSettings r;
    r.origin = {b.min.x - 1200, -3000};
    r.width = b.size().x + 2400;
    r.depth = b.max.y + 3000;
    r.height = 2600;
    r.wallThickness = 150;
    r.ceiling = true;
    r.floorName = "Oak parquet";
    r.floorColor = domain::Color{176, 132, 90};
    r.wallColor = domain::Color{232, 226, 214};
    r.skirtingHeight = 80;
    project::RoomOpening w;
    w.id = "window-1";
    w.wall = 1; // right wall
    w.offset = 900;
    w.width = 1400;
    w.height = 1300;
    w.sill = 900;
    r.openings.push_back(w);
    p.settings.room = r;
}

} // namespace

TEST(RenderSetup, OverridesRoundTripAndCommand) {
    RenderOverrides o;
    render::AppearanceOverride a;
    a.color = domain::Color{0x12, 0xAB, 0xEF};
    a.roughness = 0.25;
    a.texture = render::TextureKind::Marble;
    a.finish = render::Finish::Lacquer;
    o["mat.x"] = a;
    o["mat.empty"] = {};
    const formats::Json j = renderOverridesToJson(o);
    EXPECT_EQ(j.size(), 1u); // empty overrides are not written
    EXPECT_EQ(j["mat.x"]["color"], "#12ABEF");
    auto back = renderOverridesFromJson(j);
    ASSERT_TRUE(back.ok());
    EXPECT_EQ(back.value().at("mat.x"), a);
    // Malformed entries name the material.
    auto bad = renderOverridesFromJson(formats::Json::parse(R"({"m1": {"roughness": 2}})"));
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("'m1'"), std::string::npos);
    EXPECT_FALSE(renderOverridesFromJson(formats::Json::parse(R"({"m1": {"texture": "plaid"}})")).ok());

    // Command: the key appears with the first override and disappears with the last; undo works.
    project::Document doc(kitchenSample());
    const std::string mat = doc.project().libraries.materials.at(0).id.str();
    EXPECT_FALSE(doc.project().extra.contains(kRenderMaterialsKey));
    ASSERT_TRUE(doc.execute(setRenderOverrideCommand(mat, a)));
    ASSERT_TRUE(doc.project().extra.contains(kRenderMaterialsKey));
    EXPECT_EQ(renderOverrides(doc.project()).value().at(mat), a);
    ASSERT_TRUE(doc.execute(setRenderOverrideCommand(mat, std::nullopt)));
    EXPECT_FALSE(doc.project().extra.contains(kRenderMaterialsKey));
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(doc.project().extra.contains(kRenderMaterialsKey));
    EXPECT_FALSE(doc.execute(setRenderOverrideCommand("mat.missing", a)));
    // Saved and loaded with the project.
    auto text = project::serializeProject(doc.project(), "2026-01-01T00:00:00Z");
    ASSERT_TRUE(text.ok());
    auto loaded = project::parseProject(text.value());
    ASSERT_TRUE(loaded.ok());
    EXPECT_EQ(renderOverrides(loaded.value().project).value().at(mat), a);
}

TEST(RenderSetup, RoomSolidsAndKitchenRender) {
    project::Project p = kitchenSample();
    auto resolved = project::resolve(p);
    ASSERT_TRUE(resolved.ok());
    EXPECT_TRUE(renderRoomSolids(p).empty()); // no room yet
    addRoom(p, resolved.value().model);
    const auto solids = renderRoomSolids(p);
    ASSERT_FALSE(solids.empty());
    int floors = 0, ceilings = 0, glass = 0;
    for (const auto& s : solids) {
        floors += s.kind == render::SolidKind::Floor ? 1 : 0;
        ceilings += s.kind == render::SolidKind::Ceiling ? 1 : 0;
        glass += s.appearance && s.appearance->finish == render::Finish::Glass ? 1 : 0;
    }
    EXPECT_EQ(floors, 1);
    EXPECT_EQ(ceilings, 1);
    EXPECT_EQ(glass, 1); // the window pane
    const auto interior = renderRoomInterior(p);
    ASSERT_TRUE(interior);
    EXPECT_NEAR(interior->max.z, 2600.0, 1e-9);

    // Customer look: sage-green lacquered board, oak worktop (stored as overrides).
    RenderOverrides o;
    for (const auto& m : p.libraries.materials) {
        if (m.kind == domain::MaterialKind::Particleboard && m.name.find("worktop") == std::string::npos)
            o[m.id.str()] = {domain::Color{108, 124, 104}, 0.25, std::nullopt, render::Finish::Lacquer};
        if (m.name.find("worktop") != std::string::npos)
            o[m.id.str()] = {domain::Color{186, 140, 96}, std::nullopt, render::TextureKind::Wood, render::Finish::Wood};
    }
    p.extra[kRenderMaterialsKey] = renderOverridesToJson(o);
    const render::SceneOptions opts = renderSceneOptions(p);
    EXPECT_EQ(opts.overrides.size(), o.size());
    auto scene = std::make_shared<const render::Scene>(render::buildScene(resolved.value().model, opts));
    EXPECT_TRUE(scene->hasCeiling);
    const char* dir = std::getenv("FOS_RENDER_SAMPLE_DIR");
    const geometry::Vec3 c = (geometry::Vec3{scene->furnitureMin.x, scene->furnitureMin.y, scene->furnitureMin.z} +
                              geometry::Vec3{scene->furnitureMax.x, scene->furnitureMax.y, scene->furnitureMax.z}) * 0.5;
    render::RenderCamera cam;
    cam.eye = {c.x + 900, -2300, 1650};
    cam.target = {c.x - 100, c.y, 750};
    cam.fovYDeg = 50;
    for (const auto preset : {render::LightPreset::Day, render::LightPreset::Evening, render::LightPreset::Studio}) {
        auto light = std::make_shared<const render::Lighting>(render::makeLighting(preset, *scene));
        render::RenderSettings s;
        s.width = dir ? 1280 : 96;
        s.height = dir ? 720 : 54;
        render::Renderer r(scene, light, cam, s);
        if (!dir) {
            r.renderPasses(4);
            const render::Image8 img = r.snapshot({});
            double sum = 0;
            for (std::size_t i = 0; i < img.rgba.size(); i += 4) sum += img.rgba[i + 1];
            const double mean = sum / (static_cast<double>(img.rgba.size()) / 4.0);
            EXPECT_GT(mean, 25.0) << RenderText::preset(preset).toStdString(); // not black
            EXPECT_LT(mean, 240.0) << RenderText::preset(preset).toStdString(); // not blown out
            continue;
        }
        const std::string name = RenderText::preset(preset).toLower().toStdString();
        r.start();
        const auto save = [&](const std::string& suffix) {
            const int spp = r.samples();
            const double secs = r.elapsedSeconds();
            const render::Image8 img = r.snapshot({});
            QImage q(img.rgba.data(), img.width, img.height, img.width * 4, QImage::Format_RGBA8888);
            const QString path = QDir(dir).filePath(QString::fromStdString(name + suffix + ".png"));
            EXPECT_TRUE(q.save(path));
            std::printf("%s: %d spp after %.1f s\n", path.toStdString().c_str(), spp, secs);
        };
        std::this_thread::sleep_for(std::chrono::seconds(5));
        save("-5s");
        const double total = preset == render::LightPreset::Day ? 60.0 : 30.0;
        while (r.elapsedSeconds() < total) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        r.stop();
        save("-final");
    }
}
