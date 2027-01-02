cmake_minimum_required(VERSION 3.16)

# XScript Studio - Qt 6 front end for XScriptLib (Windows / Linux).
#
# Standalone:   cmake -S XScriptStudio -B build-studio -DCMAKE_BUILD_TYPE=Release
# From the main tree:   cmake -S . -B build -DXSCRIPT_BUILD_STUDIO=ON
#
# Needs Qt 6 (Widgets) and a C++17 compiler (Qt 6 requires C++17; XScriptLib itself stays C++14-compatible).
# Windows: point CMAKE_PREFIX_PATH at the Qt kit, e.g. -DCMAKE_PREFIX_PATH=C:/Qt/6.7.0/msvc2019_64
# (all the XScriptLib options - RAPIDXML_DIR, XSCRIPT_USE_VFS, XSCRIPT_SPK_DIR - are the ones from the main CMakeLists.txt)

if(NOT TARGET xscriptlib)
  # configured on its own (e.g. the folder opened in Visual Studio): build the library from the parent source tree
  project(XScriptStudio LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
  endif()
  set(XSCRIPT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
  include(${XSCRIPT_ROOT}/cmake/XScriptLib.cmake)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(STUDIO_SOURCES
  src/main.cpp
  src/MainWindow.cpp
  src/BuildPage.cpp
  src/BuildSettings.cpp
  src/BuildWorker.cpp
  src/ViewPage.cpp
  src/Project.cpp
  src/DocsPage.cpp
  src/XmlModel.cpp
  src/XmlEditorPage.cpp
  src/LibBridge.cpp
  src/Packager.cpp
  src/PatchPage.cpp
  src/DecompilePage.cpp
  src/ScriptViewer.cpp
  src/Theme.cpp
  src/XsLocale.cpp
  src/TextFileEditor.cpp
  src/MissionValidator.cpp
  src/LocalisationCheck.cpp
  src/Translator.cpp
  src/GameTextsPage.cpp
  src/NewScriptDialog.cpp
  src/SettingsDialog.cpp
  resources/studio.qrc)
if(WIN32)
  list(APPEND STUDIO_SOURCES resources/studio.rc)
endif()

add_executable(XScriptStudio WIN32 ${STUDIO_SOURCES})
target_include_directories(XScriptStudio PRIVATE src)
target_link_libraries(XScriptStudio PRIVATE Qt6::Widgets Qt6::Network xscriptlib)
if(MSVC)
  target_compile_options(XScriptStudio PRIVATE /utf-8 /Zc:__cplusplus)
endif()
if(WIN32)
  # copy the Qt DLLs/plugins next to the exe so it runs straight from Visual Studio
  find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${Qt6_DIR}/../../../bin" "${QT_DIR}/../../../bin")
  if(WINDEPLOYQT_EXECUTABLE)
    add_custom_command(TARGET XScriptStudio POST_BUILD
      COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations --no-system-d3d-compiler --no-opengl-sw "$<TARGET_FILE:XScriptStudio>"
      COMMENT "Deploying Qt runtime")
  endif()
endif()
# the config, xml, data and include folders go next to the program
foreach(dir config xml data include locale)
  add_custom_command(TARGET XScriptStudio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/${dir}" "$<TARGET_FILE_DIR:XScriptStudio>/${dir}"
    COMMENT "Copying ${dir}")
endforeach()
if(NOT WIN32)
  target_compile_options(XScriptStudio PRIVATE -Wall -Wno-unknown-pragmas)
endif()

# ---------------------------------------------------------------------------------------------
# Install and packages.
#   cmake --install build --prefix /opt/xscript-studio     (the program finds config/, xml/, data/, include/ and
#                                                          locale/ next to itself, so it is installed as one folder)
#   cd build && cpack -G DEB        (or TGZ, RPM)           - standalone configure only
# Windows installer: packaging/windows/XScriptStudio.nsi.  AppImage: packaging/linux/make-appimage.sh.
# ---------------------------------------------------------------------------------------------
install(TARGETS XScriptStudio RUNTIME DESTINATION .)
if(TARGET XScriptCompiler)
  install(TARGETS XScriptCompiler RUNTIME DESTINATION .)
endif()
install(DIRECTORY config xml data include locale DESTINATION . PATTERN "extract_strings.py" EXCLUDE)
install(FILES README.md LICENSE DESTINATION .)
file(GLOB XSTUDIO_VSIX "${CMAKE_CURRENT_SOURCE_DIR}/packaging/*.vsix")
if(XSTUDIO_VSIX)
  install(FILES ${XSTUDIO_VSIX} DESTINATION vscode)   # code --install-extension vscode/<file>.vsix
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../CHANGELOG.txt)
  install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../CHANGELOG.txt DESTINATION .)
endif()
if(UNIX AND NOT APPLE)
  install(FILES
    packaging/linux/integration.sh
    packaging/linux/xscript-studio.desktop
    packaging/linux/xscript-studio-mime.xml
    DESTINATION integration
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
  install(FILES resources/xs-512.png resources/xs-64.png DESTINATION integration)
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  file(READ ${CMAKE_CURRENT_SOURCE_DIR}/src/Version.h _xs_version_h)
  string(REGEX MATCH "XSTUDIO_VERSION \"([0-9.]+)\"" _xs_unused "${_xs_version_h}")
  set(XSTUDIO_VERSION "${CMAKE_MATCH_1}")
  if(NOT XSTUDIO_VERSION)
    set(XSTUDIO_VERSION "1.0")
  endif()

  set(CPACK_PACKAGE_NAME "xscript-studio")
  set(CPACK_PACKAGE_VENDOR "Cycrow")
  set(CPACK_PACKAGE_VERSION "${XSTUDIO_VERSION}")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "IDE for X3 XScript mods")
  set(CPACK_PACKAGE_DESCRIPTION "XScript Studio: projects, compiler, packager and editors for X3 XScript mods.")
  set(CPACK_PACKAGE_HOMEPAGE_URL "https://xscript.xpluginmanager.co.uk")
  set(CPACK_PACKAGE_CONTACT "Cycrow <xscript@xpluginmanager.co.uk>")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "XScript Studio")
  if(UNIX AND NOT APPLE)
    # everything lives in one folder, /opt/xscript-studio; the post-install script links the command, menu entry and icon
    set(CPACK_GENERATOR "TGZ;DEB")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/opt/xscript-studio")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_PACKAGE_FILE_NAME "xscript-studio-${XSTUDIO_VERSION}-linux-${CMAKE_SYSTEM_PROCESSOR}")
    # the maintainer scripts must be executable: copy them with the right mode
    file(COPY packaging/linux/postinst packaging/linux/prerm DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/pkgscripts
         FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    set(CPACK_DEBIAN_PACKAGE_SECTION "devel")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
      ${CMAKE_CURRENT_BINARY_DIR}/pkgscripts/postinst
      ${CMAKE_CURRENT_BINARY_DIR}/pkgscripts/prerm)
    set(CPACK_RPM_PACKAGE_LICENSE "MIT")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE ${CMAKE_CURRENT_BINARY_DIR}/pkgscripts/postinst)
    set(CPACK_RPM_PRE_UNINSTALL_SCRIPT_FILE ${CMAKE_CURRENT_BINARY_DIR}/pkgscripts/prerm)
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION "/opt")
  endif()
  include(CPack)
endif()
