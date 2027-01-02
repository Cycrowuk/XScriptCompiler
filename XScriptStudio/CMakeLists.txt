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
