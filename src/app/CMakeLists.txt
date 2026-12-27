# SPDX-License-Identifier: AGPL-3.0-only
# Module `app`: the desktop application `furnitureos` plus the widget-free, testable
# view-model library `fos_app_core` (see README.md).
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGLWidgets PrintSupport Svg Network Test LinguistTools)

set(FOS_APP_SOURCE_URL "https://github.com/shinigamich/furnitureos" CACHE STRING
    "Public location of the corresponding source code, shown in Help > About (AGPL-3.0 section 13)")

# ---------------------------------------------------------------- fos_app_core
add_library(fos_app_core STATIC
    include/fos/app/session.hpp
    src/core/version.cpp
    src/core/window_title.cpp
    src/core/project_name.cpp
    src/core/command_search.cpp
    src/core/recent_files.cpp
    src/core/autosave.cpp
    src/core/recovery_store.cpp
    src/core/templates.cpp
    src/core/command_text.cpp
    src/core/engine_text.cpp
    src/core/generated_text.cpp
    src/core/session.cpp
    src/core/edit_tools.cpp
    src/core/edit_layout.cpp
    src/core/panel_tools.cpp
    src/core/distribute_panels.cpp
    src/core/tools3d_snap.cpp
    src/core/tools3d_entry.cpp
    src/core/placement_fields.cpp
    src/core/tools3d_edit.cpp
    src/core/tools3d_gaps.cpp
    src/core/tools3d_pick.cpp
    src/core/item_clipboard.cpp
    src/core/parameter_rows.cpp
    src/core/browser_tree.cpp
    src/core/diagnostics_rows.cpp
    src/core/cutting_rows.cpp
    src/core/nesting_rows.cpp
    src/core/production_text.cpp
    src/core/drawing_request.cpp
    src/core/interior_rows.cpp
    src/core/cabinet_parts.cpp
    src/core/drawing_edits.cpp
    src/core/drawing_studio.cpp
    src/core/drawing_studio_codec.cpp
    src/core/contour_rows.cpp
    src/core/bend_rows.cpp
    src/core/resize.cpp
    src/core/component_browser.cpp
    src/core/batch_editor.cpp
    src/core/quote_rows.cpp
    src/core/library_editor.cpp
    src/core/library_text.cpp
    src/core/corner_rows.cpp
    src/core/desk_rows.cpp
    src/core/merge_rows.cpp
    src/core/workshop_offcuts.cpp
    src/core/appliance_text.cpp
    src/core/worktop_form.cpp
    src/core/cabinet_run_form.cpp
    src/core/plinth_form.cpp
    src/core/packing_rows.cpp
    src/core/plan_view.cpp
    src/core/room_edit.cpp
    src/core/label_export.cpp
    src/core/edge_banding_rows.cpp
    src/core/project_compare.cpp
    src/core/inner_drawer_rows.cpp
    src/core/document_text.cpp src/core/job_pack_export.cpp
    src/core/cnc_export.cpp
    src/core/update_version.cpp
    src/core/update_release.cpp
    src/core/update_inflate.cpp
    src/core/update_zip.cpp
    src/core/update_plan.cpp
    src/core/relaunch.cpp
    src/core/samples.cpp
    src/core/panel_ops_rows.cpp
    src/core/joint_rows.cpp
    src/core/view_visibility.cpp
    src/core/theme.cpp
    src/core/theme_style.cpp
    src/core/group_actions.cpp
    src/core/context_actions.cpp
    src/core/gl_rendering.cpp
    src/core/projection_edit.cpp
    src/core/projection_shape.cpp
    src/core/projection_edit_ops.cpp
    src/core/projection_edit_snap.cpp
    src/core/projection_osnap.cpp
    src/core/projection_transform.cpp
    src/core/projection_fill.cpp
    src/core/projection_select.cpp
    src/core/projection_machining.cpp
    src/core/part_editing.cpp
    src/core/render_setup.cpp
    src/core/profile_tools.cpp
    resources/samples.qrc)
add_library(fos::app_core ALIAS fos_app_core)
# moc (Qt 6.4) cannot parse libstdc++ C++20 concepts with the compiler predefines (see viewport).
set_target_properties(fos_app_core PROPERTIES AUTOMOC ON AUTOMOC_COMPILER_PREDEFINES OFF AUTORCC ON)
target_include_directories(fos_app_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# CNC programs (cnc_export.hpp): toolpaths, simulation and .fostools tables.
target_link_libraries(fos_app_core PUBLIC fos::cam fos::formats_cam)
target_link_libraries(fos_app_core PUBLIC fos::project fos::validation fos::printing fos::render Qt6::Core Qt6::Gui)
target_compile_definitions(fos_app_core PRIVATE
    FOS_APP_VERSION="${FOS_VERSION_STRING}" FOS_APP_SOURCE_URL="${FOS_APP_SOURCE_URL}")
fos_set_warnings(fos_app_core PRIVATE)

if(FOS_BUILD_TESTS)
    add_executable(fos_app_core_tests
        tests/core/test_main.cpp
        tests/core/basics_tests.cpp
        tests/core/recovery_tests.cpp
        tests/core/session_tests.cpp
        tests/core/edit_tools_tests.cpp
        tests/core/panel_tools_tests.cpp
        tests/core/tools3d_tests.cpp
        tests/core/tools3d_gaps_tests.cpp
        tests/core/tools3d_pick_tests.cpp
        tests/core/placement_tests.cpp
        tests/core/parameter_tests.cpp
        tests/core/views_tests.cpp
        tests/core/interior_tests.cpp
        tests/core/cabinet_parts_tests.cpp
        tests/core/drawing_edit_tests.cpp
        tests/core/drawing_studio_tests.cpp
        tests/core/drawing_sheets_tests.cpp
        tests/core/cutting_settings_tests.cpp
        tests/core/contour_tests.cpp
        tests/core/bend_tests.cpp
        tests/core/drawer_dxf_tests.cpp
        tests/core/resize_tests.cpp
        tests/core/component_tests.cpp
        tests/core/batch_editor_tests.cpp
        tests/core/quote_tests.cpp
        tests/core/library_editor_tests.cpp
        tests/core/corner_tests.cpp
        tests/core/desk_tests.cpp
        tests/core/merge_tests.cpp
        tests/core/workshop_offcuts_tests.cpp
        tests/core/appliance_tests.cpp
        tests/core/worktop_tests.cpp
        tests/core/engine_text_tests.cpp
        tests/core/plinth_tests.cpp
        tests/core/packing_tests.cpp
        tests/core/plan_view_tests.cpp
        tests/core/room_edit_tests.cpp
        tests/core/label_export_tests.cpp
        tests/core/production_extras_tests.cpp
        tests/core/inner_drawer_tests.cpp
        tests/core/pictorial_tests.cpp
        tests/core/overview_drawing_tests.cpp
        tests/core/job_pack_tests.cpp
        tests/core/cnc_export_tests.cpp
        tests/core/update_tests.cpp
        tests/core/theme_tests.cpp
        tests/core/panel_ops_tests.cpp
        tests/core/joint_rows_tests.cpp
        tests/core/relaunch_tests.cpp
        tests/core/view_visibility_tests.cpp
        tests/core/context_actions_tests.cpp
        tests/core/interior_hardware_tests.cpp
        tests/core/group_tests.cpp
        tests/core/gl_rendering_tests.cpp
        tests/core/render_setup_tests.cpp
        tests/core/projection_edit_tests.cpp
        tests/core/projection_shape_tests.cpp
        tests/core/projection_osnap_tests.cpp
        tests/core/projection_transform_tests.cpp
        tests/core/projection_fill_tests.cpp
        tests/core/projection_select_tests.cpp
        tests/core/projection_machining_tests.cpp
        tests/core/project_tabs_tests.cpp
        tests/core/part_editing_tests.cpp
        tests/core/profile_tools_tests.cpp)
    target_link_libraries(fos_app_core_tests PRIVATE fos::app_core Qt6::Test GTest::gtest GTest::gmock)
    target_compile_definitions(fos_app_core_tests PRIVATE FOS_SOURCE_ROOT="${PROJECT_SOURCE_DIR}/src")
    fos_set_warnings(fos_app_core_tests PRIVATE)
    gtest_discover_tests(fos_app_core_tests DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${FOS_QT_TEST_PLATFORM_ENV}")
endif()

# ---------------------------------------------------------------- furnitureos (GUI)
# The 3D viewport is module `viewport` (contract: src/viewport/include/fos/viewport/
# viewport_widget.hpp). Without it the executable cannot be linked, so it is skipped.
if(NOT TARGET fos::viewport)
    message(STATUS "app: fos::viewport is not configured - building fos_app_core only (no furnitureos executable)")
    return()
endif()

set(FOS_APP_GUI_SOURCES
    src/gui/main.cpp
    src/gui/main_window.hpp
    src/gui/main_window.cpp
    src/gui/main_window_files.cpp
    src/gui/main_window_actions.cpp
    src/gui/edit_tools_controller.hpp
    src/gui/edit_tools_controller.cpp
    src/gui/group_controller.hpp
    src/gui/group_controller.cpp
    src/gui/context_menu.hpp
    src/gui/context_menu.cpp
    src/gui/context_menu_panel.cpp
    src/gui/tool_base.hpp
    src/gui/tool_base.cpp
    src/gui/value_box.hpp
    src/gui/value_box.cpp
    src/gui/tool_move.hpp
    src/gui/tool_move.cpp
    src/gui/tool_rotate.hpp
    src/gui/tool_rotate.cpp
    src/gui/tool_draw_panel.hpp
    src/gui/tool_draw_panel.cpp
    src/gui/tool_push_pull.hpp
    src/gui/tool_push_pull.cpp
    src/gui/tool_face_edit.hpp
    src/gui/tool_face_edit.cpp
    src/gui/part_convert.hpp
    src/gui/part_convert.cpp
    src/gui/tool_oriented_panel.hpp
    src/gui/tool_oriented_panel.cpp
    src/gui/dimension_edit.hpp
    src/gui/dimension_edit.cpp
    src/gui/tool_controller.hpp
    src/gui/tool_controller.cpp
    src/gui/transform_dialog.hpp
    src/gui/transform_dialog.cpp
    src/gui/add_panel_dialog.hpp
    src/gui/add_panel_dialog.cpp
    src/gui/main_window_start.cpp
    src/gui/project_host.hpp
    src/gui/shell_window.hpp
    src/gui/shell_window.cpp
    src/gui/header_bar.hpp
    src/gui/header_bar.cpp
    src/gui/command_palette.hpp
    src/gui/command_palette.cpp
    src/gui/header_widgets.hpp
    src/gui/header_widgets.cpp
    src/gui/project_tab_bar.hpp
    src/gui/project_tab_bar.cpp
    src/gui/window_frame.hpp
    src/gui/window_frame.cpp
    src/gui/window_frame_win.cpp
    src/gui/welcome_dialog.hpp
    src/gui/welcome_dialog.cpp
    src/gui/project_browser.hpp
    src/gui/project_browser.cpp
    src/gui/inspector_panel.hpp
    src/gui/inspector_panel.cpp
    src/gui/inspector_placement.cpp
    src/gui/collapsible_section.hpp
    src/gui/collapsible_section.cpp
    src/gui/flow_layout.hpp
    src/gui/flow_layout.cpp
    src/gui/inspector_cabinet.cpp
    src/gui/inspector_desk.cpp
    src/gui/interior_editor.hpp
    src/gui/interior_editor.cpp
    src/gui/form_widgets.hpp
    src/gui/diagnostics_panel.hpp
    src/gui/diagnostics_panel.cpp
    src/gui/drawings_workspace.hpp
    src/gui/drawings_workspace.cpp
    src/gui/drawing_annotations.hpp
    src/gui/drawing_annotations.cpp
    src/gui/drawing_studio.hpp
    src/gui/drawing_studio.cpp
    src/gui/drawing_studio_canvas.hpp
    src/gui/drawing_studio_canvas.cpp
    src/gui/drawing_studio_modify.cpp
    src/gui/production_workspace.hpp
    src/gui/production_workspace.cpp
    src/gui/cutting_workspace.hpp
    src/gui/cutting_workspace.cpp
    src/gui/cutting_workshop.cpp
    src/gui/nesting_settings_form.hpp
    src/gui/nesting_settings_form.cpp
    src/gui/dialogs.hpp
    src/gui/dialogs.cpp
    src/gui/recovery_dialog.hpp
    src/gui/recovery_dialog.cpp
    src/gui/settings.hpp
    src/gui/settings.cpp
    src/gui/gl_startup.hpp
    src/gui/gl_startup.cpp
    src/gui/theme_manager.hpp
    src/gui/theme_manager.cpp
    src/gui/theme_editor.hpp
    src/gui/theme_editor.cpp
    src/gui/enum_text.hpp
    src/gui/enum_text.cpp
    src/gui/shape_editor.hpp
    src/gui/shape_editor.cpp
    src/gui/bend_editor.hpp
    src/gui/bend_editor.cpp
    src/gui/profile_editor.hpp
    src/gui/profile_editor.cpp
    src/gui/add_profile_dialog.hpp
    src/gui/add_profile_dialog.cpp
    src/gui/library_profile_page.cpp
    src/gui/profile_cutting_box.hpp
    src/gui/profile_cutting_box.cpp
    src/gui/panel_ops_preview.hpp
    src/gui/panel_ops_preview.cpp
    src/gui/panel_ops_dialog.hpp
    src/gui/panel_ops_dialog.cpp
    src/gui/panel_ops_properties.hpp
    src/gui/panel_ops_properties.cpp
    src/gui/joint_dialog.hpp
    src/gui/joint_dialog.cpp
    src/gui/interior_hardware_dialogs.hpp
    src/gui/interior_hardware_dialogs.cpp
    src/gui/joint_inspector.hpp
    src/gui/joint_inspector.cpp
    src/gui/import_dxf_dialog.hpp
    src/gui/import_dxf_dialog.cpp
    src/gui/view_tools.hpp
    src/gui/view_tools.cpp
    src/gui/view_navigation.hpp
    src/gui/view_navigation.cpp
    src/gui/component_browser.hpp
    src/gui/component_browser.cpp
    src/gui/batch_window.hpp
    src/gui/batch_window.cpp
    src/gui/batch_window_summary.cpp
    src/gui/quote_workspace.hpp
    src/gui/quote_workspace.cpp
    src/gui/packing_workspace.hpp
    src/gui/packing_workspace.cpp
    src/gui/library_window.hpp
    src/gui/library_window.cpp
    src/gui/library_forms.cpp
    src/gui/worktop_dialog.hpp
    src/gui/worktop_dialog.cpp
    src/gui/plinth_dialog.hpp
    src/gui/plinth_dialog.cpp
    src/gui/plan_workspace.hpp
    src/gui/plan_workspace.cpp
    src/gui/plan_canvas.hpp
    src/gui/plan_canvas.cpp
    src/gui/room_dialog.hpp
    src/gui/room_dialog.cpp
    src/gui/projection_controller.hpp
    src/gui/projection_controller.cpp
    src/gui/projection_canvas.hpp
    src/gui/projection_canvas.cpp
    src/gui/projection_canvas_input.cpp
    src/gui/projection_canvas_tools.cpp
    src/gui/projection_canvas_overlay.cpp
    src/gui/projection_canvas_features.cpp
    src/gui/projection_canvas_details.cpp
    src/gui/projection_tool_options.hpp
    src/gui/projection_tool_options.cpp
    src/gui/projection_workspace.hpp
    src/gui/projection_workspace.cpp
    src/gui/render_workspace.hpp
    src/gui/render_workspace.cpp
    src/gui/edge_banding_view.hpp
    src/gui/edge_banding_view.cpp
    src/gui/compare_dialog.hpp
    src/gui/compare_dialog.cpp
    src/gui/merge_dialog.hpp
    src/gui/merge_dialog.cpp
    src/gui/inner_drawers_box.hpp
    src/gui/inner_drawers_box.cpp
    src/gui/job_pack_dialog.hpp
    src/gui/job_pack_dialog.cpp
    src/gui/cnc_dialog.hpp
    src/gui/cnc_dialog.cpp
    src/gui/update_dialog.hpp
    src/gui/update_dialog.cpp
    src/gui/update_controller.hpp
    src/gui/update_controller.cpp
    src/gui/icons.hpp
    src/gui/icons.cpp
    src/gui/empty_state_overlay.hpp
    src/gui/empty_state_overlay.cpp
    resources/icons.qrc)

# Everything except main.cpp goes into a static library shared by the executable and the
# GUI smoke test.
list(FILTER FOS_APP_GUI_SOURCES EXCLUDE REGEX "main\\.cpp$")
add_library(fos_app_gui STATIC ${FOS_APP_GUI_SOURCES})
set_target_properties(fos_app_gui PROPERTIES AUTOMOC ON AUTOMOC_COMPILER_PREDEFINES OFF AUTORCC ON)
target_include_directories(fos_app_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/gui)
target_link_libraries(fos_app_gui PUBLIC fos::app_core fos::viewport
    Qt6::Widgets Qt6::OpenGLWidgets Qt6::PrintSupport Qt6::Svg Qt6::Network)
if(WIN32)
    # Custom title bar (src/gui/window_frame_win.cpp): DwmExtendFrameIntoClientArea.
    target_link_libraries(fos_app_gui PRIVATE dwmapi)
endif()
fos_set_warnings(fos_app_gui PRIVATE)

qt_add_executable(furnitureos src/gui/main.cpp)
target_link_libraries(furnitureos PRIVATE fos_app_gui)
fos_set_warnings(furnitureos PRIVATE)
# A GUI application: no console window on Windows.
set_target_properties(furnitureos PROPERTIES WIN32_EXECUTABLE ON)
fos_add_windows_version_resource(furnitureos "FurnitureOS furniture CAD/CAM")
install(TARGETS furnitureos RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Translations: `cmake --build <dir> --target update_translations` runs lupdate over the
# sources of fos_app_core and the GUI; the .qm files are compiled by lrelease and embedded
# as resources under :/i18n/.
set(FOS_APP_TS_FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/furnitureos_uk.ts
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/furnitureos_en.ts)
get_target_property(_fos_core_sources fos_app_core SOURCES)
list(FILTER _fos_core_sources EXCLUDE REGEX "\\.qrc$")
list(TRANSFORM _fos_core_sources PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
set(_fos_gui_sources ${FOS_APP_GUI_SOURCES} src/gui/main.cpp)
list(FILTER _fos_gui_sources EXCLUDE REGEX "\\.qrc$")
list(TRANSFORM _fos_gui_sources PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
qt_add_translations(furnitureos
    TS_FILES ${FOS_APP_TS_FILES}
    SOURCES ${_fos_core_sources} ${_fos_gui_sources}
    INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/src/gui
    LUPDATE_OPTIONS -no-obsolete -locations none
    RESOURCE_PREFIX /i18n
    OUTPUT_TARGETS _fos_qm_targets)

if(FOS_BUILD_TESTS)
    # GUI smoke test: needs an X display; run under xvfb-run when available. Without a
    # display the test skips itself (label `gui`).
    add_executable(fos_app_gui_tests tests/gui/gui_smoke_tests.cpp tests/gui/shape_gui_tests.cpp tests/gui/bend_gui_tests.cpp
        tests/gui/drawer_gui_tests.cpp tests/gui/edit_tools_gui_tests.cpp tests/gui/walkthrough_gui_tests.cpp
        tests/gui/toolbar_gui_tests.cpp tests/gui/context_menu_gui_tests.cpp tests/gui/workflow_gui_tests.cpp
        tests/gui/projection_gui_tests.cpp tests/gui/shell_gui_tests.cpp tests/gui/style_gui_tests.cpp
        tests/gui/projection_tools_gui_tests.cpp tests/gui/projection_machining_gui_tests.cpp
        tests/gui/chrome_gui_tests.cpp tests/gui/room_gui_tests.cpp tests/gui/drawing_studio_gui_tests.cpp
        tests/gui/drawing_sheets_gui_tests.cpp tests/gui/profile_gui_tests.cpp
        tests/gui/interior_hardware_gui_tests.cpp)
    target_link_libraries(fos_app_gui_tests PRIVATE fos_app_gui Qt6::Test GTest::gtest)
    fos_set_warnings(fos_app_gui_tests PRIVATE)
    target_sources(fos_app_gui_tests PRIVATE tests/gui/render_picture_gui_tests.cpp)
    target_sources(fos_app_gui_tests PRIVATE tests/gui/delete_key_gui_tests.cpp)
    target_sources(fos_app_gui_tests PRIVATE tests/gui/engine_text_gui_tests.cpp)
    target_sources(fos_app_gui_tests PRIVATE tests/gui/quote_gui_tests.cpp)
    target_sources(fos_app_gui_tests PRIVATE tests/gui/cnc_gui_tests.cpp)
    target_sources(fos_app_gui_tests PRIVATE tests/gui/worktop_gui_tests.cpp)
    # The test loads the compiled Ukrainian catalogue from the build tree.
    target_compile_definitions(fos_app_gui_tests PRIVATE
        FOS_APP_QM_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(fos_app_gui_tests furnitureos)
    find_program(FOS_XVFB_RUN xvfb-run)
    if(FOS_XVFB_RUN)
        add_test(NAME app_gui_smoke
                 COMMAND ${FOS_XVFB_RUN} -a -s "-screen 0 1600x1000x24" $<TARGET_FILE:fos_app_gui_tests>)
        # The X server above, even when the caller exported QT_QPA_PLATFORM=offscreen: Qt's
        # offscreen platform does not support QOpenGLWidget (the 3D view) and crashes in it.
        set_tests_properties(app_gui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=xcb")
    else()
        add_test(NAME app_gui_smoke COMMAND fos_app_gui_tests)
    endif()
    set_tests_properties(app_gui_smoke PROPERTIES LABELS gui SKIP_RETURN_CODE 77 TIMEOUT 1500)
endif()
