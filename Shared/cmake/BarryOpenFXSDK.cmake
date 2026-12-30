# BarryOpenFXSDK.cmake
# Shared OpenFX SDK lookup for all DaVinciPlugins plugins.
#
# Usage (from the workspace root CMakeLists or a standalone plugin):
#   include("<workspace>/Shared/cmake/BarryOpenFXSDK.cmake")
#   barry_find_openfx_sdk()
#
# Sets OFX_SDK_DIR to one external SDK checkout containing
# include/ofxImageEffect.h. Resolution order:
#   1. a valid OFX_SDK_DIR cache value (-DOFX_SDK_DIR=...)
#   2. a valid OFX_SDK_DIR environment variable
#   3. D:/DavinciWorkspace/openfx on Windows
#
# There is deliberately no repository-local SDK copy and no legacy fallback.
# The SDK is third-party and is never committed to this repo.
function(barry_find_openfx_sdk)
  if(DEFINED OFX_SDK_DIR AND NOT OFX_SDK_DIR STREQUAL "")
    if(EXISTS "${OFX_SDK_DIR}/include/ofxImageEffect.h")
      return()
    endif()
    message(FATAL_ERROR
      "OpenFX SDK headers not found in OFX_SDK_DIR='${OFX_SDK_DIR}'.\n"
      "Use D:/DavinciWorkspace/openfx on Windows or override it with "
      "-DOFX_SDK_DIR=<path-to-openfx>.")
  endif()

  if(DEFINED ENV{OFX_SDK_DIR} AND NOT "$ENV{OFX_SDK_DIR}" STREQUAL "")
    if(EXISTS "$ENV{OFX_SDK_DIR}/include/ofxImageEffect.h")
      set(OFX_SDK_DIR "$ENV{OFX_SDK_DIR}" CACHE PATH "Path to the OpenFX SDK" FORCE)
      return()
    endif()
    message(FATAL_ERROR
      "The OFX_SDK_DIR environment variable points to an invalid SDK: "
      "'$ENV{OFX_SDK_DIR}'. Expected include/ofxImageEffect.h.")
  endif()

  if(WIN32)
    set(_barry_default_sdk "D:/DavinciWorkspace/openfx")
    if(EXISTS "${_barry_default_sdk}/include/ofxImageEffect.h")
      set(OFX_SDK_DIR "${_barry_default_sdk}" CACHE PATH "Path to the OpenFX SDK" FORCE)
      return()
    endif()
  endif()

  message(FATAL_ERROR
    "OpenFX SDK not found. Expected include/ofxImageEffect.h in "
    "D:/DavinciWorkspace/openfx on Windows, or set OFX_SDK_DIR / -DOFX_SDK_DIR=<path>.\n"
    "The SDK is external and is not copied into this repository.")
endfunction()
