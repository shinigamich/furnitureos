# SPDX-License-Identifier: AGPL-3.0-only
# nlohmann_json::nlohmann_json is provided by cmake/FosDependencies.cmake

fos_add_module(project
    SOURCES
        src/project.cpp
        src/resolve.cpp
        src/json_reader.cpp
        src/codec_cabinet.cpp
        src/codec_cabinet_contour.cpp
        src/codec_cabinet_sections.cpp
        src/codec_drawing.cpp
        src/codec_project.cpp
        src/file.cpp
        src/commands.cpp
        src/commands_nesting.cpp
        src/room.cpp
        src/room_geometry.cpp
        src/codec_room.cpp
        src/codec_quote.cpp
        src/document.cpp
        src/outputs.cpp
        src/limits.cpp
        src/dxf_panel.cpp
        src/components.cpp
        src/component_insert.cpp
        src/component_library.cpp
        src/batch_document.cpp
        src/batch_merge.cpp
        src/batch_outputs.cpp
        src/worktop.cpp
        src/cabinet_run.cpp
        src/plinth.cpp
        src/kitchen_update.cpp
        src/merge.cpp
        src/diff.cpp
        src/diff_model.cpp
        src/diff_format.cpp
        src/remnant_store.cpp
        src/remnant_use.cpp
        src/group.cpp
        src/group_codec.cpp
        src/group_commands.cpp
        src/assembly_model.cpp
        src/assembly_component.cpp
        src/panel_ops.cpp
        src/panel_ops_commands.cpp
        src/codec_panel_ops.cpp
        src/joints.cpp
        src/joints_detect.cpp
        src/joints_apply.cpp
        src/joints_codec.cpp
        src/joint_commands.cpp
        src/edge_banding.cpp
        src/explode.cpp
        src/explode_part.cpp
        src/bend.cpp
        src/profile_item.cpp
    DEPS fos::core fos::geometry fos::parametric fos::domain fos::machining fos::hardware fos::furniture
         fos::production fos::cutting fos::cutting_model fos::nesting fos::nesting_model fos::drawings fos::formats nlohmann_json::nlohmann_json)
target_compile_definitions(fos_project PRIVATE FOS_PROJECT_APP_VERSION="${FOS_VERSION_STRING}")

fos_add_tests(project
    SOURCES
        tests/resolve_tests.cpp
        tests/file_tests.cpp
        tests/document_tests.cpp
        tests/scenario_tests.cpp
        tests/limits_tests.cpp
        tests/contour_tests.cpp
        tests/bought_in_tests.cpp
        tests/nesting_tests.cpp
        tests/dxf_panel_tests.cpp
        tests/svg_panel_tests.cpp
        tests/component_tests.cpp
        tests/batch_tests.cpp
        tests/worktop_tests.cpp
        tests/plinth_tests.cpp
        tests/kitchen_update_tests.cpp
        tests/room_tests.cpp
        tests/room_geometry_tests.cpp
        tests/merge_tests.cpp
        tests/diff_tests.cpp
        tests/remnant_store_tests.cpp
        tests/panel_ops_tests.cpp
        tests/desk_tests.cpp
        tests/group_tests.cpp
        tests/assembly_tests.cpp
        tests/joints_tests.cpp
        tests/explode_tests.cpp
        tests/interior_hardware_tests.cpp
        tests/bend_tests.cpp
        tests/profile_item_tests.cpp
        tests/quote_terms_tests.cpp)

# Panel user machining end to end through CAM (fos::cam is not a dependency of the module itself).
if(TARGET fos_project_tests AND TARGET fos_cam)
    target_sources(fos_project_tests PRIVATE tests/panel_ops_output_tests.cpp)
    target_link_libraries(fos_project_tests PRIVATE fos::cam)
endif()

# Panel joints end to end (hardware report + CAM drill operations).
if(TARGET fos_project_tests AND TARGET fos_cam)
    target_sources(fos_project_tests PRIVATE tests/joints_output_tests.cpp)
endif()
