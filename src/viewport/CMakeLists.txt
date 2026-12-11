# SPDX-License-Identifier: AGPL-3.0-only
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)

fos_add_module(viewport
    SOURCES
        include/fos/viewport/viewport_widget.hpp
        include/fos/viewport/viewport_tool.hpp
        include/fos/viewport/gl_support.hpp
        src/camera.cpp
        src/grid.cpp
        src/view_cube.cpp
        src/view_cube_overlay.cpp
        src/viewport_tool.cpp
        src/gl_shaders.cpp
        src/widget_navigation.cpp
        src/scene.cpp
        src/shape_mesh.cpp
        src/profile_mesh.cpp
        src/section.cpp
        src/snap.cpp
        src/manipulator.cpp
        src/handle_overlay.cpp
        src/dimension_overlay.cpp
        src/measure_overlay.cpp
        src/material_textures.cpp
        src/gl_support.cpp
        src/gl_renderer.cpp
        src/room_pass.cpp
        src/viewport_widget.cpp
    DEPS fos::geometry fos::domain Qt6::Widgets Qt6::OpenGLWidgets
    PRIVATE_DEPS Qt6::OpenGL)
# moc (Qt 6.4) cannot parse the C++20 concepts in libstdc++ headers reached through the
# domain headers when it sees the compiler predefines (__cplusplus = 202002L).
set_target_properties(fos_viewport PROPERTIES AUTOMOC ON AUTOMOC_COMPILER_PREDEFINES OFF)

if(FOS_BUILD_TESTS)
    # Camera, scene and widget picking: no GL context needed (offscreen Qt platform).
    add_executable(fos_viewport_tests
        tests/test_main.cpp
        tests/camera_tests.cpp
        tests/scene_tests.cpp
        tests/picking_tests.cpp
        tests/rect_golden_tests.cpp
        tests/shape_mesh_tests.cpp
        tests/snap_tests.cpp
        tests/manipulator_tests.cpp
        tests/surface_tests.cpp
        tests/navigation_tests.cpp
        tests/tool_tests.cpp
        tests/gl_support_tests.cpp
        tests/bend_tests.cpp
        tests/profile_tests.cpp)
    target_link_libraries(fos_viewport_tests PRIVATE fos::viewport GTest::gtest GTest::gmock)
    target_include_directories(fos_viewport_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    fos_set_warnings(fos_viewport_tests PRIVATE)
    gtest_discover_tests(fos_viewport_tests DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${FOS_QT_TEST_PLATFORM_ENV}")

    # GL smoke test: needs a windowing platform with OpenGL 3.3. Run under xvfb-run when
    # available; the tests GTEST_SKIP themselves when no suitable context can be created.
    add_executable(fos_viewport_gl_tests tests/test_main.cpp tests/gl_tests.cpp)
    target_link_libraries(fos_viewport_gl_tests PRIVATE fos::viewport fos::domain GTest::gtest Qt6::OpenGL)
    # The GL tests also exercise the private renderer directly (fallback path).
    target_include_directories(fos_viewport_gl_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    fos_set_warnings(fos_viewport_gl_tests PRIVATE)
    find_program(FOS_XVFB_RUN xvfb-run)
    if(FOS_XVFB_RUN)
        add_test(NAME viewport_gl COMMAND ${FOS_XVFB_RUN} -a $<TARGET_FILE:fos_viewport_gl_tests>)
    else()
        add_test(NAME viewport_gl COMMAND fos_viewport_gl_tests)
    endif()
    set_tests_properties(viewport_gl PROPERTIES LABELS gl TIMEOUT 300
        SKIP_REGULAR_EXPRESSION "\\[  SKIPPED \\]")
endif()
