# BarryPlugin.cmake
# One shared definition for every DaVinciPlugins plugin, so a new plugin
# does not copy-paste (and then have to maintain copies of) the same
# target/bundle logic. Used by Plugins/BarryShape/CMakeLists.txt; future
# plugins (BarryStroke, ...) call it the same way.
#
# Usage (in a plugin's CMakeLists.txt, after the SDK lookup via
# BarryOpenFXSDK.cmake has set OFX_SDK_DIR):
#
#   barry_add_plugin(BarryShape
#     VERSION 1.0.0                      # optional, default 1.0.0
#     SOURCES src/Plugin.cpp src/Host.cpp ...)
#
# The plugin folder must provide resources/Info.plist.in (copy
# BarryShape's and adjust nothing unless the bundle identifier/version
# convention below does not fit). The bundle identifier defaults to
# com.BarryOFXPlugin.<PluginName>; override by setting BUNDLE_IDENTIFIER
# before the call if ever needed.
#
# The function creates:
#   - a MODULE target <PluginName> producing <PluginName>.ofx
#     (64-bit only, static MSVC runtime, links BarryShared if present)
#   - <build>/bundle/<PluginName>.ofx.bundle/Contents/Info.plist
#   - <build>/bundle/<PluginName>.ofx.bundle/Contents/<Win64|MacOS|Linux>/<PluginName>.ofx
include_guard(GLOBAL)

function(barry_add_plugin plugin_name)
  cmake_parse_arguments(BARRY_PLUGIN "" "VERSION" "SOURCES" ${ARGN})

  if(NOT BARRY_PLUGIN_SOURCES)
    message(FATAL_ERROR "barry_add_plugin(${plugin_name}): no SOURCES given.")
  endif()
  if(NOT DEFINED OFX_SDK_DIR OR NOT EXISTS "${OFX_SDK_DIR}/include/ofxImageEffect.h")
    message(FATAL_ERROR
      "barry_add_plugin(${plugin_name}): OpenFX SDK not resolved (OFX_SDK_DIR='${OFX_SDK_DIR}').\n"
      "Call barry_find_openfx_sdk(...) from BarryOpenFXSDK.cmake first.")
  endif()

  # DaVinci Resolve (and every other current OFX host) is 64-bit: a 32-bit
  # .ofx is silently ignored there.
  if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR
      "${plugin_name} must be built as 64-bit. On Windows use e.g.:\n"
      "  cmake -S . -B build -A x64")
  endif()

  add_library(${plugin_name} MODULE ${BARRY_PLUGIN_SOURCES})
  target_include_directories(${plugin_name} PRIVATE "${OFX_SDK_DIR}/include")
  if(TARGET BarryShared)
    target_link_libraries(${plugin_name} PRIVATE BarryShared)
  endif()
  set_target_properties(${plugin_name} PROPERTIES PREFIX "" SUFFIX ".ofx")

  # Static C++ runtime so the .ofx does not depend on VCRUNTIME140*.dll.
  if(MSVC)
    set_property(TARGET ${plugin_name} PROPERTY
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()

  # --- Stage <PluginName>.ofx.bundle -------------------------------------
  if(WIN32)
    set(_barry_platform "Win64")
  elseif(APPLE)
    set(_barry_platform "MacOS")
  else()
    set(_barry_platform "Linux")
  endif()
  set(_barry_bundle_dir "${CMAKE_BINARY_DIR}/bundle/${plugin_name}.ofx.bundle")

  if(BARRY_PLUGIN_VERSION)
    set(PLUGIN_VERSION "${BARRY_PLUGIN_VERSION}")
  elseif(NOT DEFINED PLUGIN_VERSION)
    set(PLUGIN_VERSION "1.0.0")
  endif()
  set(PLUGIN_NAME "${plugin_name}")
  set(PLUGIN_EXE "${plugin_name}.ofx")
  if(NOT DEFINED BUNDLE_IDENTIFIER)
    set(BUNDLE_IDENTIFIER "com.BarryOFXPlugin.${plugin_name}")
  endif()
  if(NOT DEFINED BUNDLE_SIGNATURE)
    set(BUNDLE_SIGNATURE "????")
  endif()

  set(_barry_plist_template "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in")
  if(NOT EXISTS "${_barry_plist_template}")
    message(FATAL_ERROR
      "barry_add_plugin(${plugin_name}): ${_barry_plist_template} not found.\n"
      "Each plugin provides resources/Info.plist.in (copy BarryShape's).")
  endif()
  # Generate Info.plist into a stable generated/ folder, then copy it into
  # the bundle on EVERY build (POST_BUILD below). Generating straight into
  # the bundle only happens at configure time: if anything later deletes
  # or restages the bundle folder, the .ofx is recopied by the build but
  # the plist would be gone for good ("did not stage Info.plist").
  set(_barry_generated_plist "${CMAKE_BINARY_DIR}/generated/${plugin_name}/Info.plist")
  configure_file("${_barry_plist_template}" "${_barry_generated_plist}" @ONLY)

  add_custom_command(TARGET ${plugin_name} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_barry_bundle_dir}/Contents/${_barry_platform}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:${plugin_name}>"
            "${_barry_bundle_dir}/Contents/${_barry_platform}/${plugin_name}.ofx"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${_barry_generated_plist}"
            "${_barry_bundle_dir}/Contents/Info.plist"
    COMMENT "Staging ${plugin_name}.ofx.bundle in ${_barry_bundle_dir}")
endfunction()
