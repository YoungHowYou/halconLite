# VisionExt -- the neutral-named extension package for the rebuilt runtime.
#
# Builds VisionExt.dll (no "halcon" in the deployment name) from the ported Halcon_SoftwarePackage supply
# (Math/OpenCV/OpenVino/TensorRT modules). The DLL talks to the rebuilt
# runtime exclusively through the official HLI exported by litecore, so the
# package runs unchanged on HalconLite and (by ABI) on the shipped runtime.
#
#   cmake --preset vs2019-x64 -DHALCON_EXTPKG_ROOT=%CD%/extension_package
#
# or configure this directory standalone against an installed HalconLite build.

cmake_minimum_required(VERSION 3.20)
project(VisionExt C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

get_filename_component(EXT_PKG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" ABSOLUTE)
set(HALCONLITE_ROOT "${EXT_PKG_ROOT}/.." CACHE PATH "halconLite checkout root")
set(EXT_VCPKG "${HALCONLITE_ROOT}/../Halcon_Extension/Halcon_SoftwarePackage/build/vcpkg_installed/x64-windows"
    CACHE PATH "OpenCV/muparser dependency root of the original extension package")

# Supply sources live in source/ following the official package layout:
# one Halcon_<Module>.cpp per module plus cvflow/seg/yolo subprojects and
# the generated VisionExt.c forwarders (official Halcon_<Package>.c role).
file(GLOB SUPPLY_SOURCES CONFIGURE_DEPENDS
     "${EXT_PKG_ROOT}/source/*.cpp"
     "${EXT_PKG_ROOT}/source/cvflow/*.cpp"
     "${EXT_PKG_ROOT}/source/seg/*.cpp"
     "${EXT_PKG_ROOT}/source/yolo/*.cpp")

add_library(VisionExt SHARED
  ${SUPPLY_SOURCES}
  "${EXT_PKG_ROOT}/source/VisionExt.c"
  "${EXT_PKG_ROOT}/build/HVisionExt.c")

set_target_properties(VisionExt PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})

# Public SDK headers (Halcon.h, HCtype.h, HMacro.h, CORE1.h ...) plus the
# internal hlib headers the supply was ported against.
target_include_directories(VisionExt PRIVATE
  "${HALCONLITE_ROOT}/include"
  "${HALCONLITE_ROOT}/include/hlib"
  "${HALCONLITE_ROOT}/source/hlib/base"
  "${HALCONLITE_ROOT}/source/hlib/image"
  "${HALCONLITE_ROOT}/source/hlib/tuple"
  "${HALCONLITE_ROOT}/source/hlib/container"
  "${HALCONLITE_ROOT}/source/hlib/handle"
  "${EXT_PKG_ROOT}/source"
  "${EXT_PKG_ROOT}/include"
  "${EXT_VCPKG}/include"
  "${EXT_VCPKG}/include/eigen3")

target_compile_features(VisionExt PRIVATE cxx_std_17)

# The supply carries UTF-8 Chinese comments; without /utf-8 MSVC interprets
# the bytes as codepage 936, where a trailing 0x5C inside a multibyte
# character continues a // comment onto the next line and eats real code.
if(MSVC)
  target_compile_options(VisionExt PRIVATE /utf-8)
endif()

# The rebuilt runtime (litecore.lib = the import library of litecore.dll).
target_link_directories(VisionExt PRIVATE
  "${HALCONLITE_ROOT}/build/vs2019-x64/out/lib/Release")
target_link_libraries(VisionExt PRIVATE
  litecore.lib
  "${EXT_VCPKG}/lib/opencv_core.lib"
  "${EXT_VCPKG}/lib/opencv_imgproc.lib"
  "${EXT_VCPKG}/lib/opencv_imgcodecs.lib"
  "${EXT_VCPKG}/lib/opencv_features2d.lib"
  "${EXT_VCPKG}/lib/opencv_calib3d.lib"
  "${EXT_VCPKG}/lib/opencv_flann.lib"
  "${EXT_VCPKG}/lib/muparser.lib"
  "${EXT_VCPKG}/lib/openvino.lib"
  delayimp)

# openvino.dll is delay-loaded exactly like the original package: the model
# loaders probe for it at run time, so the package DLL must not hard-depend
# on the OpenVINO runtime being present.
target_link_options(VisionExt PRIVATE "/DELAYLOAD:openvino.dll")

# Same CRT flavour as the dependency DLLs (/MD).
set_property(TARGET VisionExt PROPERTY
  MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
