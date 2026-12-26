# Shared by the main CMakeLists.txt and XScriptStudio/CMakeLists.txt: defines the `xscriptlib` static library.
# Expects XSCRIPT_ROOT (the folder that contains XScriptLib/) to be set by the includer.

option(XSCRIPT_USE_VFS "Use libspk for --gamedir/--gamemod (libspk built from source on Linux)" OFF)
set(RAPIDXML_DIR "" CACHE PATH "Directory that contains rapidxml/rapidxml.hpp")

find_path(RAPIDXML_INCLUDE rapidxml/rapidxml.hpp
  HINTS ${RAPIDXML_DIR} /usr/include /usr/local/include /opt/homebrew/include ${XSCRIPT_ROOT}/third_party
        # the NuGet package the Visual Studio solution restores (build XScript.sln once to get it)
        ${XSCRIPT_ROOT}/packages/rapidxml.1.13/build/native/include
        ${XSCRIPT_ROOT}/packages/rapidxml/build/native/include)
if(NOT RAPIDXML_INCLUDE)
  message(FATAL_ERROR "RapidXML not found. Install it (apt install librapidxml-dev) or set "
    "-DRAPIDXML_DIR=<dir containing rapidxml/rapidxml.hpp>, e.g. <solution>/packages/rapidxml.1.13/build/native/include "
    "(restore the NuGet package by building XScript.sln once).")
endif()

file(GLOB LIB_SOURCES ${XSCRIPT_ROOT}/XScriptLib/*.cpp)
list(FILTER LIB_SOURCES EXCLUDE REGEX "RARStubs\\.cpp$")

add_library(xscriptlib STATIC ${LIB_SOURCES})
target_include_directories(xscriptlib PUBLIC ${XSCRIPT_ROOT}/XScriptLib ${RAPIDXML_INCLUDE})
# the library stays C++14 like the Visual Studio project (the compiler/Studio executables can be newer)
set_target_properties(xscriptlib PROPERTIES CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON)
if(WIN32)
  target_compile_definitions(xscriptlib PUBLIC UNICODE _UNICODE)
endif()

if(XSCRIPT_USE_VFS)
  # libspk built from source: -DXSCRIPT_SPK_DIR=<path to libspk/src>
  if(NOT XSCRIPT_SPK_DIR)
    message(FATAL_ERROR "XSCRIPT_USE_VFS needs -DXSCRIPT_SPK_DIR=<libspk/src directory>")
  endif()
  add_subdirectory(${XSCRIPT_SPK_DIR} ${CMAKE_BINARY_DIR}/libspk)
  target_link_libraries(xscriptlib PUBLIC spk)
elseif(WIN32)
  # Windows: the prebuilt libspk (libspk64.lib, the game .cat/.dat reader) used by the Visual Studio solution.
  # Expected at <root>/libspk/include and <root>/libspk/lib/{Debug,Release}/libspk64.lib (override: -DXSCRIPT_LIBSPK_DIR=...).
  # Without it the library is built with XSCRIPT_NO_VFS (game data is read from an extracted Data folder).
  set(XSCRIPT_LIBSPK_DIR "${XSCRIPT_ROOT}/libspk" CACHE PATH "libspk folder containing include/ and lib/{Debug,Release}/libspk64.lib")
  set(_spk_dbg "${XSCRIPT_LIBSPK_DIR}/lib/Debug/libspk64.lib")
  set(_spk_rel "${XSCRIPT_LIBSPK_DIR}/lib/Release/libspk64.lib")
  if(EXISTS "${XSCRIPT_LIBSPK_DIR}/include/spk.h" AND (EXISTS "${_spk_dbg}" OR EXISTS "${_spk_rel}"))
    add_library(spk64 STATIC IMPORTED)
    if(EXISTS "${_spk_dbg}")
      set_target_properties(spk64 PROPERTIES IMPORTED_LOCATION_DEBUG "${_spk_dbg}")
    else()
      set_target_properties(spk64 PROPERTIES MAP_IMPORTED_CONFIG_DEBUG Release)
    endif()
    if(EXISTS "${_spk_rel}")
      set_target_properties(spk64 PROPERTIES IMPORTED_LOCATION_RELEASE "${_spk_rel}")
    else()
      set_target_properties(spk64 PROPERTIES MAP_IMPORTED_CONFIG_RELEASE Debug)
    endif()
    set_target_properties(spk64 PROPERTIES MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release MAP_IMPORTED_CONFIG_MINSIZEREL Release
      INTERFACE_INCLUDE_DIRECTORIES "${XSCRIPT_LIBSPK_DIR}/include")
    target_link_libraries(xscriptlib PUBLIC spk64)
    message(STATUS "libspk found in ${XSCRIPT_LIBSPK_DIR} - game directory support enabled")
  else()
    target_compile_definitions(xscriptlib PUBLIC XSCRIPT_NO_VFS)
    message(STATUS "libspk not found in ${XSCRIPT_LIBSPK_DIR} - building without game directory support (set -DXSCRIPT_LIBSPK_DIR=...)")
  endif()
else()
  target_compile_definitions(xscriptlib PUBLIC XSCRIPT_NO_VFS)
endif()

if(NOT WIN32 AND NOT XSCRIPT_USE_VFS)
  find_package(ZLIB REQUIRED)
  target_link_libraries(xscriptlib PUBLIC ZLIB::ZLIB)
  target_compile_options(xscriptlib PRIVATE -Wall -Wno-unknown-pragmas -Wno-sign-compare -Wno-reorder -Wno-switch)
endif()
