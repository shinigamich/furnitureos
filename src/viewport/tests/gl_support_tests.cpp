// SPDX-License-Identifier: AGPL-3.0-only
// OpenGL requirement and the copyable description (gl_support.hpp); no context needed.
#include "fos/viewport/gl_support.hpp"

#include <gtest/gtest.h>

using fos::viewport::GlInfo;
using fos::viewport::glInfoText;
using fos::viewport::meetsViewportRequirement;

namespace {
GlInfo context(int major, int minor, bool gles = false) {
    GlInfo i;
    i.contextCreated = true;
    i.major = major;
    i.minor = minor;
    i.openGles = gles;
    return i;
}
} // namespace

TEST(GlSupport, RequirementIsDesktop33) {
    EXPECT_TRUE(meetsViewportRequirement(context(3, 3)));
    EXPECT_TRUE(meetsViewportRequirement(context(4, 0))); // 4.0 > 3.3 although minor 0 < 3
    EXPECT_TRUE(meetsViewportRequirement(context(4, 6)));
    EXPECT_FALSE(meetsViewportRequirement(context(3, 2)));
    EXPECT_FALSE(meetsViewportRequirement(context(3, 0))); // the Windows CI / old Intel case
    EXPECT_FALSE(meetsViewportRequirement(context(2, 1)));
    EXPECT_FALSE(meetsViewportRequirement(context(3, 2, true))); // OpenGL ES 3.2 is not desktop GL
    EXPECT_FALSE(meetsViewportRequirement(GlInfo{}));          // no context at all
}

TEST(GlSupport, InfoTextForReports) {
    GlInfo i = context(4, 5);
    i.vendor = QStringLiteral("Mesa");
    i.renderer = QStringLiteral("llvmpipe (LLVM 15.0.7, 256 bits)");
    i.version = QStringLiteral("4.5 (Core Profile) Mesa 23.2.1");
    EXPECT_EQ(glInfoText(i), QStringLiteral("OpenGL: 4.5\nVendor: Mesa\nRenderer: llvmpipe (LLVM 15.0.7, 256 bits)\n"
                                            "Version string: 4.5 (Core Profile) Mesa 23.2.1\nGLSL: unknown"));
    GlInfo old = context(3, 0);
    old.vendor = QStringLiteral("Intel");
    EXPECT_TRUE(glInfoText(old).startsWith(QStringLiteral("OpenGL: 3.0 (the 3D view needs desktop OpenGL 3.3)\nVendor: Intel")))
        << glInfoText(old).toStdString();
    GlInfo none;
    none.error = QStringLiteral("no OpenGL context could be created");
    EXPECT_EQ(glInfoText(none), QStringLiteral("OpenGL: unavailable (no OpenGL context could be created)"));
}
