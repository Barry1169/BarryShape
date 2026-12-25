cmake_minimum_required(VERSION 3.15)

# Buildable two ways:
#  - as part of the DaVinciPlugins workspace (root CMakeLists.txt does
#    add_subdirectory(Plugins/BarryShape); the root project() already ran), or
#  - standalone:  cmake -S Plugins/BarryShape -B <build-dir>
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(BarryShape LANGUAGES CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Standalone maths tests (no OpenFX SDK needed). Run with: ctest --test-dir build
# ---------------------------------------------------------------------------
option(BARRYSHAPE_BUILD_TESTS "Build the standalone maths tests" ON)
if(BARRYSHAPE_BUILD_TESTS)
  enable_testing()
  file(GLOB BARRY_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
  foreach(test_src IN LISTS BARRY_TEST_SOURCES)
    get_filename_component(test_name "${test_src}" NAME_WE)
    add_executable(${test_name} "${test_src}")
    target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME ${test_name} COMMAND ${test_name})
  endforeach()
endif()

# ---------------------------------------------------------------------------
# The plugin itself needs the OpenFX SDK headers (shared across the whole
# workspace; see ../../OpenFX/README.md). In a workspace build the root
# CMakeLists has already resolved OFX_SDK_DIR via the shared helper.
# Standalone, this plugin resolves it the same way, trying (in order):
#   -DOFX_SDK_DIR / $OFX_SDK_DIR, <workspace>/OpenFX/SDK, legacy ../openfx
# next to the plugin folder, and ../../../openfx next to the workspace.
# ---------------------------------------------------------------------------
if(NOT COMMAND barry_find_openfx_sdk)
  set(_barry_helper "${CMAKE_CURRENT_SOURCE_DIR}/../../Shared/cmake/BarryOpenFXSDK.cmake")
  if(EXISTS "${_barry_helper}")
    include("${_barry_helper}")
    barry_find_openfx_sdk(
      "${CMAKE_CURRENT_SOURCE_DIR}/../../OpenFX/SDK"
      "${CMAKE_CURRENT_SOURCE_DIR}/../openfx"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../openfx")
  else()
    # Standalone copy without the workspace Shared/ helper: minimal lookup.
    if(NOT DEFINED OFX_SDK_DIR AND DEFINED ENV{OFX_SDK_DIR})
      set(OFX_SDK_DIR "$ENV{OFX_SDK_DIR}" CACHE PATH "Path to the OpenFX SDK")
    endif()
    set(OFX_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../openfx" CACHE PATH "Path to the OpenFX SDK")
    if(NOT EXISTS "${OFX_SDK_DIR}/include/ofxImageEffect.h")
      message(FATAL_ERROR
        "OpenFX SDK headers not found in '${OFX_SDK_DIR}'.\n"
        "Clone https://github.com/AcademySoftwareFoundation/openfx.git there,\n"
        "or point CMake at an SDK:  cmake -DOFX_SDK_DIR=<path-to-openfx> ...")
    endif()
  endif()
  unset(_barry_helper)
endif()

# DaVinci Resolve (and every other current OFX host) is 64-bit: a 32-bit .ofx
# is silently ignored there, which looks exactly like "the plugin did nothing".
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR
    "BarryShape must be built as 64-bit. On Windows use e.g.:\n"
    "  cmake -S . -B build -A x64")
endif()

# An OFX plugin is a DLL/.so that the host loads at runtime: a MODULE library.
# Add new .cpp files to this list.
add_library(BarryShape MODULE
    src/Plugin.cpp
    src/Host.cpp
    src/Inspector.cpp
    src/Overlay.cpp
    src/ShapeData.cpp
    src/FrameParams.cpp
    src/Render.cpp
)

# Where to find ofxImageEffect.h, ofxCore.h and the other OpenFX headers.
target_include_directories(BarryShape PRIVATE "${OFX_SDK_DIR}/include")

# Shared workspace code, when built as part of the workspace (currently just
# an include path; BarryShape has no shared sources yet).
if(TARGET BarryShared)
  target_link_libraries(BarryShape PRIVATE BarryShared)
endif()

# Name the file BarryShape.ofx instead of libBarryShape.dll/.so.
set_target_properties(BarryShape PROPERTIES PREFIX "" SUFFIX ".ofx")
if(APPLE)
  # macOS hosts load Contents/MacOS/<name>.ofx from the bundle (staged below).
  set_target_properties(BarryShape PROPERTIES SUFFIX ".ofx")
endif()

# Link the C++ runtime statically so the .ofx doesn't depend on VCRUNTIME140*.dll.
if(MSVC)
  set_property(TARGET BarryShape PROPERTY
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# Stage BarryShape.ofx.bundle next to the build output:
#   bundle/BarryShape.ofx.bundle/Contents/Info.plist
#   bundle/BarryShape.ofx.bundle/Contents/<Win64|MacOS|Linux>/BarryShape.ofx
# Without the bundle layout (and Info.plist) hosts such as Resolve do not
# recognise the plugin at all. Copy that folder into the host's OFX Plugins
# directory (build-install.bat does it on Windows), then restart the host.
# ---------------------------------------------------------------------------
if(WIN32)
  set(BARRY_OFX_PLATFORM "Win64")
elseif(APPLE)
  set(BARRY_OFX_PLATFORM "MacOS")
else()
  set(BARRY_OFX_PLATFORM "Linux")
endif()
set(BARRY_BUNDLE_DIR "${CMAKE_BINARY_DIR}/bundle/BarryShape.ofx.bundle")
set(PLUGIN_NAME "BarryShape")
set(PLUGIN_EXE "BarryShape.ofx")
set(BUNDLE_IDENTIFIER "com.BarryOFXPlugin.BarryShape")
set(BUNDLE_SIGNATURE "????")
set(PLUGIN_VERSION "1.0.0")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in"
    "${BARRY_BUNDLE_DIR}/Contents/Info.plist" @ONLY)
add_custom_command(TARGET BarryShape POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${BARRY_BUNDLE_DIR}/Contents/${BARRY_OFX_PLATFORM}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:BarryShape>"
            "${BARRY_BUNDLE_DIR}/Contents/${BARRY_OFX_PLATFORM}/BarryShape.ofx"
    COMMENT "Staging BarryShape.ofx.bundle in ${BARRY_BUNDLE_DIR}")
