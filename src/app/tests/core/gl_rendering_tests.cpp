// SPDX-License-Identifier: AGPL-3.0-only
// Start-up choice of the OpenGL implementation (gl_rendering.hpp).
#include "fos/app/gl_rendering.hpp"

#include <gtest/gtest.h>

namespace fos::app {
namespace {

TEST(GlRendering, ModeKeysRoundTripAndUnknownIsAutomatic) {
    for (RenderingMode m : {RenderingMode::Automatic, RenderingMode::Hardware, RenderingMode::Software})
        EXPECT_EQ(renderingModeFromKey(renderingModeKey(m)), m);
    EXPECT_EQ(renderingModeKey(RenderingMode::Software), QStringLiteral("software"));
    EXPECT_EQ(renderingModeFromKey(QStringLiteral(" Hardware ")), RenderingMode::Hardware);
    EXPECT_EQ(renderingModeFromKey(QString()), RenderingMode::Automatic);
    EXPECT_EQ(renderingModeFromKey(QStringLiteral("gpu")), RenderingMode::Automatic);
}

TEST(GlRendering, EnvironmentClassification) {
    EXPECT_EQ(glEnvironment(QString(), QString()), GlEnvironment::None);
    EXPECT_EQ(glEnvironment(QStringLiteral("software"), QString()), GlEnvironment::ForceSoftware);
    EXPECT_EQ(glEnvironment(QStringLiteral(" Software"), QString()), GlEnvironment::ForceSoftware);
    EXPECT_EQ(glEnvironment(QStringLiteral("desktop"), QString()), GlEnvironment::ForceNative);
    EXPECT_EQ(glEnvironment(QString(), QStringLiteral("1")), GlEnvironment::ForceSoftware);
    EXPECT_EQ(glEnvironment(QString(), QStringLiteral("true")), GlEnvironment::ForceSoftware);
    // "0" / "false" do not request software rendering in Mesa either.
    EXPECT_EQ(glEnvironment(QString(), QStringLiteral("0")), GlEnvironment::None);
    EXPECT_EQ(glEnvironment(QString(), QStringLiteral("FALSE")), GlEnvironment::None);
    // A software request wins over QT_OPENGL=desktop.
    EXPECT_EQ(glEnvironment(QStringLiteral("desktop"), QStringLiteral("1")), GlEnvironment::ForceSoftware);
    // Other QT_OPENGL values (angle, gles on old Qt) leave the decision to the setting.
    EXPECT_EQ(glEnvironment(QStringLiteral("angle"), QString()), GlEnvironment::None);
}

TEST(GlRendering, ProbeOnlyInAutomaticWithoutEnvironment) {
    EXPECT_TRUE(needsGlProbe(RenderingMode::Automatic, GlEnvironment::None));
    EXPECT_FALSE(needsGlProbe(RenderingMode::Automatic, GlEnvironment::ForceSoftware));
    EXPECT_FALSE(needsGlProbe(RenderingMode::Automatic, GlEnvironment::ForceNative));
    EXPECT_FALSE(needsGlProbe(RenderingMode::Hardware, GlEnvironment::None));
    EXPECT_FALSE(needsGlProbe(RenderingMode::Software, GlEnvironment::None));
}

TEST(GlRendering, DecisionPrecedence) {
    using R = GlDecisionReason;
    // Automatic follows the probe.
    EXPECT_EQ(decideGlBackend(RenderingMode::Automatic, GlEnvironment::None, true),
              (GlDecision{GlBackend::Native, R::NativeSufficient}));
    EXPECT_EQ(decideGlBackend(RenderingMode::Automatic, GlEnvironment::None, false),
              (GlDecision{GlBackend::Software, R::NativeInsufficient}));
    EXPECT_EQ(decideGlBackend(RenderingMode::Automatic, GlEnvironment::None, std::nullopt),
              (GlDecision{GlBackend::Native, R::NotProbed}));
    // The user's mode overrides the probe.
    EXPECT_EQ(decideGlBackend(RenderingMode::Hardware, GlEnvironment::None, false),
              (GlDecision{GlBackend::Native, R::UserHardware}));
    EXPECT_EQ(decideGlBackend(RenderingMode::Software, GlEnvironment::None, true),
              (GlDecision{GlBackend::Software, R::UserSoftware}));
    // The environment overrides the mode.
    EXPECT_EQ(decideGlBackend(RenderingMode::Hardware, GlEnvironment::ForceSoftware, true),
              (GlDecision{GlBackend::Software, R::EnvironmentSoftware}));
    EXPECT_EQ(decideGlBackend(RenderingMode::Software, GlEnvironment::ForceNative, std::nullopt),
              (GlDecision{GlBackend::Native, R::EnvironmentNative}));
}

TEST(GlRendering, DecisionText) {
    EXPECT_EQ(glDecisionText({GlBackend::Software, GlDecisionReason::NativeInsufficient}),
              QStringLiteral("software OpenGL (automatic: the graphics driver provides less than OpenGL 3.3)"));
    EXPECT_EQ(glDecisionText({GlBackend::Native, GlDecisionReason::UserHardware}),
              QStringLiteral("graphics driver OpenGL (Preferences: Hardware)"));
}

} // namespace
} // namespace fos::app
