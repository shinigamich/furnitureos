// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/render_setup.hpp"
#include "fos/app/samples.hpp"
#include "fos/project/document.hpp"
#include "fos/project/file.hpp"
#include "fos/project/resolve.hpp"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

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

namespace {

std::filesystem::path fsPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

/// A picture file of `w` x `h` pixels: left half red, right half blue.
void writePicture(const QString& path, int w = 2, int h = 1) {
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(qRgb(0, 0, 255));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w / 2; ++x) img.setPixel(x, y, qRgb(255, 0, 0));
    ASSERT_TRUE(img.save(path));
}

} // namespace

TEST(RenderTextures, ImageNamesAndStoredPaths) {
    EXPECT_TRUE(isImageFileName("decors/Oak.JPG"));
    EXPECT_TRUE(isImageFileName("a.png"));
    EXPECT_FALSE(isImageFileName("marble"));
    EXPECT_FALSE(isImageFileName(""));
    const std::filesystem::path folder = fsPath(QDir::tempPath()) / "job";
    EXPECT_EQ(storedTexturePath(folder / "decors" / "oak.png", folder), "decors/oak.png");
    const std::filesystem::path outside = fsPath(QDir::tempPath()) / "other" / "oak.png";
    EXPECT_EQ(storedTexturePath(outside, folder), QString::fromStdU16String(outside.generic_u16string()).toStdString());
    EXPECT_EQ(storedTexturePath("oak.png", {}), "oak.png");
}

TEST(RenderTextures, StoredOnTheMaterialAndKeptThroughSaveAndLoad) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(QDir(dir.path()).mkdir(QStringLiteral("decors")));
    writePicture(dir.filePath(QStringLiteral("decors/oak.png")));
    project::Document doc(kitchenSample());
    const domain::Material before = doc.project().libraries.materials.at(0);
    const std::string id = before.id.str();
    const MaterialTexture t{"decors/oak.png", 1200.5, true, false};
    auto cmd = setMaterialTextureCommand(doc.project(), id, t);
    ASSERT_TRUE(cmd.ok());
    ASSERT_TRUE(doc.execute(cmd.value()));
    auto text = project::serializeProject(doc.project(), "2026-01-01T00:00:00Z");
    ASSERT_TRUE(text.ok());
    auto loaded = project::parseProject(text.value());
    ASSERT_TRUE(loaded.ok());
    const domain::Material& m = loaded.value().project.libraries.materials.at(0);
    EXPECT_EQ(m.texture, "decors/oak.png");
    EXPECT_EQ(materialTexture(m), t);
    // The relative name is found next to the project; 2 x 1 pixels at 1200.5 mm wide.
    TextureCache cache;
    QStringList problems;
    const auto images = renderMaterialImages(loaded.value().project, fsPath(dir.path()), cache, &problems);
    EXPECT_TRUE(problems.isEmpty()) << problems.join(' ').toStdString();
    ASSERT_EQ(images.size(), 1u);
    EXPECT_FLOAT_EQ(images.at(id)->widthMm, 1200.5f);
    EXPECT_FLOAT_EQ(images.at(id)->heightMm, 600.25f);
    EXPECT_TRUE(images.at(id)->mirrored);
    // One undo step removes all of it.
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.project().libraries.materials.at(0).texture, before.texture);
    EXPECT_EQ(doc.project().libraries.materials.at(0).custom, before.custom);
    // Clearing removes the name and the settings.
    ASSERT_TRUE(doc.redo());
    cmd = setMaterialTextureCommand(doc.project(), id, std::nullopt);
    ASSERT_TRUE(cmd.ok());
    ASSERT_TRUE(doc.execute(cmd.value()));
    EXPECT_EQ(doc.project().libraries.materials.at(0).texture, "");
    EXPECT_EQ(doc.project().libraries.materials.at(0).custom.count(kTextureWidthKey), 0u);
    // Refusals.
    EXPECT_FALSE(setMaterialTextureCommand(doc.project(), "mat.missing", t).ok());
    EXPECT_FALSE(setMaterialTextureCommand(doc.project(), id, MaterialTexture{"oak", 100}).ok());
    EXPECT_FALSE(setMaterialTextureCommand(doc.project(), id, MaterialTexture{"oak.png", 0.5}).ok());
}

TEST(RenderTextures, DefaultSizeAndMissingFileFallback) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    writePicture(dir.filePath(QStringLiteral("wide.png")));
    project::Project p = kitchenSample();
    domain::Material& m = p.libraries.materials.at(0);
    const std::string id = m.id.str();
    m.sheetWidth = 2070;
    m.texture = "wide.png";
    TextureCache cache;
    QStringList problems;
    // Default: the shorter side (the height) is the sheet width, the other follows: 4140 x 2070.
    auto images = renderMaterialImages(p, fsPath(dir.path()), cache, &problems);
    ASSERT_EQ(images.size(), 1u);
    EXPECT_FLOAT_EQ(images.at(id)->widthMm, 4140.0f);
    EXPECT_FLOAT_EQ(images.at(id)->heightMm, 2070.0f);
    // A missing file: no picture, the message names it, the scene is still built.
    m.texture = "gone.png";
    images = renderMaterialImages(p, fsPath(dir.path()), cache, &problems);
    EXPECT_TRUE(images.empty());
    ASSERT_EQ(problems.size(), 1);
    EXPECT_TRUE(problems[0].contains(QStringLiteral("gone.png"))) << problems[0].toStdString();
    EXPECT_TRUE(problems[0].contains(QString::fromStdString(m.name)));
    // A project never saved cannot resolve a relative name.
    problems.clear();
    EXPECT_TRUE(renderMaterialImages(p, {}, cache, &problems).empty());
    ASSERT_EQ(problems.size(), 1);
    EXPECT_TRUE(problems[0].contains(QStringLiteral("gone.png")));
}

TEST(RenderTextures, LoadingLimitsAndOneCopyPerFile) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString big = dir.filePath(QStringLiteral("big.png"));
    writePicture(big, 8192, 4);
    const auto scaled = loadTextureImage(fsPath(big));
    ASSERT_TRUE(scaled.ok());
    EXPECT_EQ(scaled.value()->width(), 4096);
    EXPECT_EQ(scaled.value()->height(), 2);
    const QString huge = dir.filePath(QStringLiteral("huge.png"));
    QImage mono(8100, 8000, QImage::Format_Mono); // 64.8 megapixels
    mono.fill(0);
    ASSERT_TRUE(mono.save(huge));
    const auto refused = loadTextureImage(fsPath(huge));
    ASSERT_FALSE(refused.ok());
    EXPECT_NE(refused.error().message.find("huge.png"), std::string::npos);
    QFile junk(dir.filePath(QStringLiteral("junk.jpg")));
    ASSERT_TRUE(junk.open(QIODevice::WriteOnly));
    junk.write("not a picture");
    junk.close();
    EXPECT_FALSE(loadTextureImage(fsPath(junk.fileName())).ok());
    const auto net = loadTextureImage("https://example.com/oak.png");
    ASSERT_FALSE(net.ok());
    EXPECT_NE(net.error().message.find("network"), std::string::npos);
    TextureCache cache;
    EXPECT_FALSE(cache.get("//server/share/oak.png").ok());
    const auto a = cache.get(fsPath(big));
    const auto b = cache.get(fsPath(big));
    ASSERT_TRUE(a.ok() && b.ok());
    EXPECT_EQ(a.value(), b.value()); // the same copy
    cache.prune();
    EXPECT_EQ(cache.size(), 1u);
    cache.prune(); // not asked for since the last prune
    EXPECT_EQ(cache.size(), 0u);
}
