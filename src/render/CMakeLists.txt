# SPDX-License-Identifier: AGPL-3.0-only
# Photorealistic CPU path tracer (widget-free; geometry + domain only).
find_package(Threads REQUIRED)

fos_add_module(render
    SOURCES
        src/vec.cpp
        src/appearance.cpp
        src/texture.cpp
        src/surface_image.cpp
        src/bvh.cpp
        src/camera.cpp
        src/part_mesh.cpp
        src/scene.cpp
        src/lighting.cpp
        src/integrator.cpp
        src/thread_pool.cpp
        src/renderer.cpp
        src/image.cpp
    DEPS fos::core fos::geometry fos::domain Threads::Threads)

fos_add_tests(render
    SOURCES
        tests/bvh_tests.cpp
        tests/scene_tests.cpp
        tests/render_tests.cpp
        tests/surface_image_tests.cpp)
