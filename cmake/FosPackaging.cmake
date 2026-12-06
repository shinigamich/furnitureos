# Installation-time runtime deployment and CPack packaging.
# SPDX-License-Identifier: AGPL-3.0-only
#
# Windows portable distribution:
#   cmake --build build --config Release
#   cmake --install build --config Release --prefix dist/FurnitureOS   (runs windeployqt)
#   cpack --config build/CPackConfig.cmake -C Release                   (ZIP + SHA256)
# The result runs from any folder without installation or administrator rights.
# The per-user setup.exe is built from that folder by Inno Setup (packaging/windows/furnitureos.iss);
# the release workflow (.github/workflows/release.yml) does both. See docs/development/releasing.md.

# The full version (X.Y.Z plus optional pre-release suffix) for scripts: the release workflow
# compares it with the pushed tag.
file(WRITE "${PROJECT_BINARY_DIR}/fos-version.txt" "${FOS_VERSION_STRING}\n")

option(FOS_DEPLOY_QT "Run windeployqt at install time (Windows, GUI builds)" ON)

if(WIN32 AND FOS_BUILD_GUI AND FOS_DEPLOY_QT AND TARGET furnitureos)
    get_target_property(_fos_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_fos_qt_bin "${_fos_qmake}" DIRECTORY)
    find_program(FOS_WINDEPLOYQT windeployqt HINTS "${_fos_qt_bin}" NO_DEFAULT_PATH)
    if(NOT FOS_WINDEPLOYQT)
        find_program(FOS_WINDEPLOYQT windeployqt)
    endif()
    if(FOS_WINDEPLOYQT)
        # --compiler-runtime copies the MSVC runtime DLLs (vcruntime/msvcp) so the folder also
        # runs on machines without the Visual C++ Redistributable.
        # opengl32sw.dll (Mesa llvmpipe software OpenGL 3.3+, from the Qt bin folder) MUST be
        # deployed: the application switches to it at start-up when the graphics driver gives
        # less than OpenGL 3.3 (old Intel graphics, Remote Desktop, VMs; src/app/src/gui/
        # gl_startup.cpp). windeployqt copies it by default: never pass --no-opengl-sw. When it
        # did not (older windeployqt), it is copied from the Qt bin folder below; a missing file
        # is reported here and fails packaging/windows/check-deployment.ps1.
        install(CODE "
            execute_process(
                COMMAND \"${FOS_WINDEPLOYQT}\" --release --compiler-runtime --no-system-d3d-compiler
                        --no-quick-import --no-translations
                        \"\${CMAKE_INSTALL_PREFIX}/furnitureos.exe\"
                RESULT_VARIABLE _fos_deploy_result)
            if(NOT _fos_deploy_result EQUAL 0)
                message(FATAL_ERROR \"windeployqt failed with \${_fos_deploy_result}\")
            endif()
            if(NOT EXISTS \"\${CMAKE_INSTALL_PREFIX}/opengl32sw.dll\")
                if(EXISTS \"${_fos_qt_bin}/opengl32sw.dll\")
                    file(INSTALL \"${_fos_qt_bin}/opengl32sw.dll\" DESTINATION \"\${CMAKE_INSTALL_PREFIX}\")
                else()
                    message(WARNING \"opengl32sw.dll is not in ${_fos_qt_bin}: computers without OpenGL 3.3 \"
                                    \"will have no 3D view. Install Qt with its opengl32sw package.\")
                endif()
            endif()")
    else()
        message(WARNING "windeployqt not found: the installed application will lack the Qt runtime.")
    endif()
endif()

set(CPACK_PACKAGE_NAME "FurnitureOS")
set(CPACK_PACKAGE_VENDOR "FurnitureOS contributors")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Free, open-source furniture CAD/CAM")
set(CPACK_PACKAGE_VERSION "${FOS_VERSION_STRING}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_CHECKSUM SHA256)
if(WIN32)
    set(CPACK_GENERATOR ZIP)
    set(CPACK_SYSTEM_NAME "windows-x64")
else()
    set(CPACK_GENERATOR TGZ)
    set(CPACK_SYSTEM_NAME "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(CPACK_PACKAGE_FILE_NAME "FurnitureOS-${FOS_VERSION_STRING}-${CPACK_SYSTEM_NAME}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
set(CPACK_PACKAGE_DIRECTORY "${PROJECT_BINARY_DIR}/packages")
include(CPack)
