cmake_minimum_required(VERSION 3.15)

# Buildable two ways:
#  - as part of the DaVinciPlugins workspace (root CMakeLists.txt does
#    add_subdirectory(Plugins/BarryShape); the root project() already ran
#    and already included the Shared/cmake helpers), or
#  - standalone within the workspace:
#    cmake -S Plugins/BarryShape -B <build-dir>
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(BarryShape LANGUAGES CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The standalone Windows installer uses this for the VS2026 generator. Keep
# the option opt-in so existing non-VS2026 builds are not unnecessarily broken.
option(BARRY_REQUIRE_CMAKE_4_2 "Require CMake 4.2+ for Visual Studio 18 2026" OFF)
if(BARRY_REQUIRE_CMAKE_4_2 AND CMAKE_VERSION VERSION_LESS 4.2)
  message(FATAL_ERROR
    "BarryShape's Visual Studio 18 2026 generator requires CMake 4.2 or newer.\n"
    "Install CMake 4.2+ and rerun build-install.bat.")
endif()

# ---------------------------------------------------------------------------
# Standalone maths tests (no OpenFX SDK needed). Run with: ctest --test-dir build
# Target/test names are prefixed with the plugin name: CMake target names
# are global across the workspace, so BarryStroke's "FillTest" must not
# collide with this plugin's.
# ---------------------------------------------------------------------------
option(BARRYSHAPE_BUILD_TESTS "Build the standalone maths tests" ON)
if(BARRYSHAPE_BUILD_TESTS)
  enable_testing()
  file(GLOB BARRY_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
  foreach(test_src IN LISTS BARRY_TEST_SOURCES)
    get_filename_component(test_name "${test_src}" NAME_WE)
    set(test_target "BarryShape${test_name}")
    add_executable(${test_target} "${test_src}")
    target_include_directories(${test_target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME ${test_target} COMMAND ${test_target})
  endforeach()
endif()

# ---------------------------------------------------------------------------
# Shared OpenFX SDK lookup (see Shared/cmake/BarryOpenFXSDK.cmake).
# In a workspace build the root CMakeLists has already included the helper
# and resolved OFX_SDK_DIR. Standalone, resolve it here, trying:
#   -DOFX_SDK_DIR / $OFX_SDK_DIR, <workspace>/OpenFX/SDK, legacy ../openfx
# next to this plugin folder, and ../../../openfx next to the workspace.
# ---------------------------------------------------------------------------
if(NOT COMMAND barry_find_openfx_sdk)
  set(_barry_sdk_helper "${CMAKE_CURRENT_SOURCE_DIR}/../../Shared/cmake/BarryOpenFXSDK.cmake")
  if(NOT EXISTS "${_barry_sdk_helper}")
    message(FATAL_ERROR
      "Shared/cmake/BarryOpenFXSDK.cmake not found relative to this plugin.\n"
      "Build from the workspace root, or standalone within the DaVinciPlugins\n"
      "workspace (Plugins/BarryShape next to Shared/ and OpenFX/).")
  endif()
  include("${_barry_sdk_helper}")
  unset(_barry_sdk_helper)
endif()
barry_find_openfx_sdk(
  "${CMAKE_CURRENT_SOURCE_DIR}/../../OpenFX/SDK"
  "${CMAKE_CURRENT_SOURCE_DIR}/../openfx"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../openfx")

# ---------------------------------------------------------------------------
# The plugin target + .ofx.bundle staging, via the shared helper
# (Shared/cmake/BarryPlugin.cmake) - the same call every plugin makes.
# This stages <build>/bundle/BarryShape.ofx.bundle with
# Contents/Info.plist (from resources/Info.plist.in) and
# Contents/<Win64|MacOS|Linux>/BarryShape.ofx.
# ---------------------------------------------------------------------------
if(NOT COMMAND barry_add_plugin)
  set(_barry_plugin_helper "${CMAKE_CURRENT_SOURCE_DIR}/../../Shared/cmake/BarryPlugin.cmake")
  if(NOT EXISTS "${_barry_plugin_helper}")
    message(FATAL_ERROR
      "Shared/cmake/BarryPlugin.cmake not found relative to this plugin.\n"
      "Build from the workspace root, or standalone within the DaVinciPlugins\n"
      "workspace (Plugins/BarryShape next to Shared/ and OpenFX/).")
  endif()
  include("${_barry_plugin_helper}")
  unset(_barry_plugin_helper)
endif()

barry_add_plugin(BarryShape
  VERSION 1.0.0
  SOURCES
    src/Plugin.cpp
    src/Host.cpp
    src/Inspector.cpp
    src/Overlay.cpp
    src/ShapeData.cpp
    src/FrameParams.cpp
    src/ParamValues.cpp
    src/ParamDefs.cpp
    src/Render.cpp
)

# The OpenGL backend is loaded dynamically; Unix hosts still need libdl for
# dlopen/dlsym on older toolchains. Windows uses opengl32.dll directly.
if(NOT WIN32)
  target_link_libraries(BarryShape PRIVATE ${CMAKE_DL_LIBS})
endif()
