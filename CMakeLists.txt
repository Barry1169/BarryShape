cmake_minimum_required(VERSION 3.15)
project(BarryShape LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Where the OpenFX SDK lives. Change this one line if the SDK moves.
set(OFX_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../openfx" CACHE PATH "Path to the OpenFX SDK")

# An OFX plugin is a DLL that the host loads at runtime: a MODULE library.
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

# Name the file BarryShape.ofx instead of libBarryShape.dll.
set_target_properties(BarryShape PROPERTIES PREFIX "" SUFFIX ".ofx")

# Link the C++ runtime statically so the .ofx doesn't depend on VCRUNTIME140*.dll.
if(MSVC)
  set_property(TARGET BarryShape PROPERTY
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
