cmake_minimum_required(VERSION 3.15)
project(DaVinciPlugins LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# DaVinciPlugins workspace: one shared OpenFX SDK, shared helpers, and one
# folder per plugin under Plugins/. Only BarryShape is enabled for now;
# BarryStroke and BarryRemoveBg can be added later with e.g.
#   cmake -S . -B build -A x64 -DBARRY_ENABLED_PLUGINS="BarryShape;BarryStroke"
# (see README.md, "Adding a new plugin").
# ---------------------------------------------------------------------------
set(BARRY_ENABLED_PLUGINS "BarryShape" CACHE STRING
    "Semicolon-separated plugins under Plugins/ to build")

# Shared OpenFX SDK (third-party, not committed; see OpenFX/README.md).
# Candidates: the workspace SDK folder first, then the legacy layout with an
# "openfx" sibling folder next to this workspace.
include("${CMAKE_CURRENT_SOURCE_DIR}/Shared/cmake/BarryOpenFXSDK.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/Shared/cmake/BarryPlugin.cmake")
barry_find_openfx_sdk(
  "${CMAKE_CURRENT_SOURCE_DIR}/OpenFX/SDK"
  "${CMAKE_CURRENT_SOURCE_DIR}/../openfx")
message(STATUS "Using OpenFX SDK: ${OFX_SDK_DIR}")

# Shared code for future plugins (currently empty on purpose: no working
# BarryShape code was moved here just for the folder structure). Plugins may
# link this interface target to get the Shared/include search path.
add_library(BarryShared INTERFACE)
target_include_directories(BarryShared INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/Shared/include")
target_compile_features(BarryShared INTERFACE cxx_std_17)

enable_testing()

foreach(plugin IN LISTS BARRY_ENABLED_PLUGINS)
  set(plugin_dir "${CMAKE_CURRENT_SOURCE_DIR}/Plugins/${plugin}")
  if(NOT EXISTS "${plugin_dir}/CMakeLists.txt")
    message(FATAL_ERROR
      "Plugin '${plugin}' selected but Plugins/${plugin}/CMakeLists.txt does not exist.\n"
      "Create the plugin folder first (see README.md) or remove it from BARRY_ENABLED_PLUGINS.")
  endif()
  add_subdirectory("Plugins/${plugin}")
endforeach()
