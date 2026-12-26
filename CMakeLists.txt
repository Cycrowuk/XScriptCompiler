cmake_minimum_required(VERSION 3.10)
project(XScriptCompiler CXX)

# XScript Compiler - cross platform build (Linux / macOS; also works with MSVC when
# -DXSCRIPT_USE_VFS=ON; Linux/macOS: -DXSCRIPT_USE_VFS=ON -DXSCRIPT_SPK_DIR=<libspk/src>).
#
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build -j
#
# Needs: a C++17 compiler, zlib, and RapidXML 1.13 (apt install librapidxml-dev,
# or pass -DRAPIDXML_DIR=<directory that contains the rapidxml folder>).

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(XSCRIPT_ROOT ${CMAKE_SOURCE_DIR})
include(${CMAKE_SOURCE_DIR}/cmake/XScriptLib.cmake)   # defines the xscriptlib target

add_executable(XScriptCompiler ${CMAKE_SOURCE_DIR}/XScript/XScript.cpp)
target_link_libraries(XScriptCompiler PRIVATE xscriptlib)
target_compile_options(XScriptCompiler PRIVATE $<$<NOT:$<BOOL:${WIN32}>>:-Wno-unknown-pragmas>)

install(TARGETS XScriptCompiler RUNTIME DESTINATION bin)

# XScript Studio (Qt 6 GUI): cmake -S . -B build -DXSCRIPT_BUILD_STUDIO=ON
option(XSCRIPT_BUILD_STUDIO "Build XScript Studio (needs Qt 6 Widgets)" OFF)
if(XSCRIPT_BUILD_STUDIO)
  add_subdirectory(XScriptStudio)
endif()
