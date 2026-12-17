cmake_minimum_required(VERSION 3.10)
project(XScriptCompiler CXX)

# XScript Compiler - cross platform build (Linux / macOS; also works with MSVC when
# -DXSCRIPT_USE_VFS=ON and libspk is available).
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

option(XSCRIPT_USE_VFS "Use libspk for --gamedir/--gamemod (Windows only)" OFF)
set(RAPIDXML_DIR "" CACHE PATH "Directory that contains rapidxml/rapidxml.hpp")

find_path(RAPIDXML_INCLUDE rapidxml/rapidxml.hpp
  HINTS ${RAPIDXML_DIR} /usr/include /usr/local/include /opt/homebrew/include ${CMAKE_SOURCE_DIR}/third_party)
if(NOT RAPIDXML_INCLUDE)
  message(FATAL_ERROR "RapidXML not found. Install it (apt install librapidxml-dev) or set -DRAPIDXML_DIR=<dir containing rapidxml/>")
endif()

file(GLOB LIB_SOURCES ${CMAKE_SOURCE_DIR}/XScriptLib/*.cpp)
list(FILTER LIB_SOURCES EXCLUDE REGEX "RARStubs\\.cpp$")

add_library(xscriptlib STATIC ${LIB_SOURCES})
target_include_directories(xscriptlib PUBLIC ${CMAKE_SOURCE_DIR}/XScriptLib ${RAPIDXML_INCLUDE})
if(NOT XSCRIPT_USE_VFS)
  target_compile_definitions(xscriptlib PUBLIC XSCRIPT_NO_VFS)
endif()

if(NOT WIN32)
  find_package(ZLIB REQUIRED)
  target_link_libraries(xscriptlib PUBLIC ZLIB::ZLIB)
  target_compile_options(xscriptlib PRIVATE -Wall -Wno-unknown-pragmas -Wno-sign-compare -Wno-reorder -Wno-switch)
endif()

add_executable(XScriptCompiler ${CMAKE_SOURCE_DIR}/XScript/XScript.cpp)
target_link_libraries(XScriptCompiler PRIVATE xscriptlib)
target_compile_options(XScriptCompiler PRIVATE $<$<NOT:$<BOOL:${WIN32}>>:-Wno-unknown-pragmas>)

install(TARGETS XScriptCompiler RUNTIME DESTINATION bin)
