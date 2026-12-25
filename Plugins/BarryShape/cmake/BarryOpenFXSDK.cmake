# Vendored copy for standalone single-folder builds of BarryShape.
# In a DaVinciPlugins workspace build, Shared/cmake/ is used instead;
# keep the two in sync when editing barry_find_openfx_sdk() (copy from Shared/cmake/).
# BarryOpenFXSDK.cmake
# Shared OpenFX SDK lookup for all DaVinciPlugins plugins.
#
# Usage (from the workspace root CMakeLists or a standalone plugin):
#   include("<workspace>/Shared/cmake/BarryOpenFXSDK.cmake")
#   barry_find_openfx_sdk(<candidate-dir> [<candidate-dir> ...])
#
# Sets the OFX_SDK_DIR cache variable to a folder containing
# include/ofxImageEffect.h. Search order:
#   1. an already-valid OFX_SDK_DIR (-DOFX_SDK_DIR=... on the command line)
#   2. the OFX_SDK_DIR environment variable
#   3. each candidate directory passed to the function, in order
# Fails with instructions when no SDK is found. The SDK itself is third-party
# and is never committed to this repo (see OpenFX/README.md).
function(barry_find_openfx_sdk)
  if(DEFINED OFX_SDK_DIR AND NOT OFX_SDK_DIR STREQUAL "")
    if(EXISTS "${OFX_SDK_DIR}/include/ofxImageEffect.h")
      return()
    endif()
    message(FATAL_ERROR
      "OpenFX SDK headers not found in OFX_SDK_DIR='${OFX_SDK_DIR}'.\n"
      "Point it at an SDK checkout:  cmake -DOFX_SDK_DIR=<path-to-openfx> ...\n"
      "or place the SDK in OpenFX/SDK (see OpenFX/README.md).")
  endif()

  if(DEFINED ENV{OFX_SDK_DIR} AND NOT "$ENV{OFX_SDK_DIR}" STREQUAL "")
    if(EXISTS "$ENV{OFX_SDK_DIR}/include/ofxImageEffect.h")
      set(OFX_SDK_DIR "$ENV{OFX_SDK_DIR}" CACHE PATH "Path to the OpenFX SDK" FORCE)
      return()
    endif()
  endif()

  foreach(candidate IN LISTS ARGV)
    if(EXISTS "${candidate}/include/ofxImageEffect.h")
      get_filename_component(candidate_abs "${candidate}" ABSOLUTE)
      set(OFX_SDK_DIR "${candidate_abs}" CACHE PATH "Path to the OpenFX SDK" FORCE)
      return()
    endif()
  endforeach()

  message(FATAL_ERROR
    "OpenFX SDK not found. Looked in:\n"
    "  -DOFX_SDK_DIR / \$OFX_SDK_DIR and the candidate folders passed by the caller.\n"
    "Fix one of:\n"
    "  git clone https://github.com/AcademySoftwareFoundation/openfx.git OpenFX/SDK\n"
    "  cmake -DOFX_SDK_DIR=<path-to-your-openfx-download> ...\n"
    "See OpenFX/README.md and the root README.md.")
endfunction()
