# =============================================================================
#  MLDefectDetection -- drop-in replacement for IQMetrics/src/MLDefectDetection
#
#  Same public interface (IQMetrics/include/MLDefectDetection/MLDefectDetection.h),
#  implemented on the self-built runtime through C++ HDevEngine:
#     litecore.dll  litecpp.dll  litecapi.dll  litedevengine.dll  VisionExt
#  No HALCON product DLL is linked or loaded.
#
#  Configure (standalone, from the halconLite root):
#     cmake -S "integrations/MLDefectDetection." -B build/mldefect \
#           -G "Visual Studio 16 2019" -A x64
#     cmake --build build/mldefect --config Release
#
#  The build deploys a runnable folder (see DEPLOY_DIR below) with the two
#  artifacts, the runtime DLLs, the extension package, the adapted script and
#  the default model directory.
# =============================================================================
cmake_minimum_required(VERSION 3.20)
project(MLDefectDetection CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(IMPL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" ABSOLUTE)
set(HALCONLITE_ROOT "${IMPL_ROOT}/../.." CACHE PATH "halconLite checkout root")
set(EXT_VCPKG "${HALCONLITE_ROOT}/../Halcon_Extension/Halcon_SoftwarePackage/build/vcpkg_installed/x64-windows"
    CACHE PATH "OpenCV dependency root (same tree the extension package uses)")

set(LITE_LIB_DIR "${HALCONLITE_ROOT}/build/vs2019-x64/out/lib/Release")
set(LITE_BIN_DIR "${HALCONLITE_ROOT}/build/vs2019-x64/out/bin/Release")
set(VENUE_BIN    "${HALCONLITE_ROOT}/build/acceptance/bin")

# where the runnable folder goes (the acceptance venue, like every other test)
set(DEPLOY_DIR "${VENUE_BIN}/MLDefect" CACHE PATH "deployment folder for the DLL + test exe")

if(NOT EXISTS "${LITE_LIB_DIR}/litecpp.lib")
  message(FATAL_ERROR "self-built runtime not found under ${LITE_LIB_DIR}; run 'cmake --build --preset release' first")
endif()

# --------------------------------------------------------------------- the DLL
add_library(MLDefectDetection SHARED
  src/MlDefectDetection.cpp
  # hdict_core is the caller-facing resource container (ResourceDictPtr); it is
  # the same plain C++ dict the original project used, so the interface type is
  # unchanged.
  "${HALCONLITE_ROOT}/extension_package/source/hdict_core.cpp")

target_include_directories(MLDefectDetection PRIVATE
  "${IMPL_ROOT}/include"
  "${HALCONLITE_ROOT}/include"
  "${HALCONLITE_ROOT}/include/halconcpp"
  "${HALCONLITE_ROOT}/include/hdevengine"
  "${HALCONLITE_ROOT}/extension_package/source"
  "${EXT_VCPKG}/include")

target_compile_definitions(MLDefectDetection PRIVATE
  IQMETRICS_EXPORTS
  NOMINMAX WIN32_LEAN_AND_MEAN
  # The consumer decides the CRT/iterator flavour, and every exported type
  # (std::string / nlohmann::json / DDRe) carries it in its layout:
  #   Release -> /MD  + _ITERATOR_DEBUG_LEVEL=0  (shipped IQMetrics props)
  #   Debug   -> /MDd + _ITERATOR_DEBUG_LEVEL=2  (RealityQ+.exe / ScratchDetect)
  # OpenCV follows the same split and therefore has to be the matching flavour
  # too: an IDL=2 translation unit cannot call release OpenCV (everything that
  # takes a std::vector/cv::String crosses the iterator layout), which is also
  # why the shipped debug build ships opencv_cored.dll / opencv_*4d.dll.
  "$<$<CONFIG:Debug>:_ITERATOR_DEBUG_LEVEL=2>"
  "$<$<NOT:$<CONFIG:Debug>>:_ITERATOR_DEBUG_LEVEL=0>")

# release OpenCV for Release, debug OpenCV (the vendor's own debug runtime set)
# for Debug -- both trees come from the same vcpkg instance.
set(MLDD_OPENCV_CORE
  "$<$<CONFIG:Debug>:${EXT_VCPKG}/debug/lib/opencv_cored.lib>$<$<NOT:$<CONFIG:Debug>>:${EXT_VCPKG}/lib/opencv_core.lib>")
set(MLDD_OPENCV_IMGPROC
  "$<$<CONFIG:Debug>:${EXT_VCPKG}/debug/lib/opencv_imgprocd.lib>$<$<NOT:$<CONFIG:Debug>>:${EXT_VCPKG}/lib/opencv_imgproc.lib>")
set(MLDD_OPENCV_IMGCODECS
  "$<$<CONFIG:Debug>:${EXT_VCPKG}/debug/lib/opencv_imgcodecsd.lib>$<$<NOT:$<CONFIG:Debug>>:${EXT_VCPKG}/lib/opencv_imgcodecs.lib>")

target_link_directories(MLDefectDetection PRIVATE "${LITE_LIB_DIR}")
target_link_libraries(MLDefectDetection PRIVATE
  litecpp.lib litedevengine.lib litecore.lib
  ${MLDD_OPENCV_CORE}
  ${MLDD_OPENCV_IMGPROC})

set_target_properties(MLDefectDetection PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  # the import library goes next to the DLL: a consuming project (e.g. the
  # shipped MLDefectDetectionTest.vcxproj) links MLDefectDetection.lib from here
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  # Match the CRT of whoever loads this DLL: the shipped Release props use /MD,
  # RealityQ+'s Debug build (and its Qt plugins) use /MDd.
  MSVC_RUNTIME_LIBRARY "$<$<CONFIG:Debug>:MultiThreadedDebugDLL>$<$<CONFIG:Release>:MultiThreadedDLL>")

if(MSVC)
  target_compile_options(MLDefectDetection PRIVATE /utf-8 /W3)
endif()

# --------------------------------------------------------------------- the test host
add_executable(MLDefectDetectionTest test/main.cpp)
target_include_directories(MLDefectDetectionTest PRIVATE
  "${IMPL_ROOT}/include"
  "${EXT_VCPKG}/include")
target_link_directories(MLDefectDetectionTest PRIVATE "${CMAKE_BINARY_DIR}/bin")
target_link_libraries(MLDefectDetectionTest PRIVATE
  MLDefectDetection
  ${MLDD_OPENCV_CORE}
  ${MLDD_OPENCV_IMGPROC}
  ${MLDD_OPENCV_IMGCODECS})
set_target_properties(MLDefectDetectionTest PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  # The host mirrors the consumer's CRT/iterator flavour so the Debug pair
  # exercises the same ABI RealityQ+.exe Debug uses.
  MSVC_RUNTIME_LIBRARY "$<$<CONFIG:Debug>:MultiThreadedDebugDLL>$<$<CONFIG:Release>:MultiThreadedDLL>")

if(MSVC)
  target_compile_options(MLDefectDetectionTest PRIVATE /utf-8 /W3)
  target_compile_definitions(MLDefectDetectionTest PRIVATE
    NOMINMAX WIN32_LEAN_AND_MEAN
    "$<$<CONFIG:Debug>:_ITERATOR_DEBUG_LEVEL=2>"
    "$<$<NOT:$<CONFIG:Debug>>:_ITERATOR_DEBUG_LEVEL=0>")
endif()

# --------------------------------------------------------------------- deploy
# A complete, self-contained folder: our DLLs only, no HALCON product interface.
# the Visual Studio generator puts each configuration into its own subfolder
set(DEPLOY_DLLS
  "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/MLDefectDetection.dll"
  "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/MLDefectDetection.lib"
  "${LITE_BIN_DIR}/litecore.dll"
  "${LITE_BIN_DIR}/litecpp.dll"
  "${LITE_BIN_DIR}/litecapi.dll"
  "${LITE_BIN_DIR}/litedevengine.dll")

add_custom_target(deploy ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}/hdev"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}/config/AlgConfig"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DEPLOY_DLLS} "${DEPLOY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/MLDefectDetectionTest.exe" "${DEPLOY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${IMPL_ROOT}/hdev/EL.hdev" "${DEPLOY_DIR}/hdev"
  # extension package (VisionExt) -- ships in its own subfolder, discovered by
  # the runtime exactly like on the acceptance venue
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${VENUE_BIN}/VisionExt" "${DEPLOY_DIR}/VisionExt"
  DEPENDS MLDefectDetection MLDefectDetectionTest
  COMMENT "deploying MLDefectDetection to ${DEPLOY_DIR}")

# OpenCV runtimes: this DLL loads core/imgproc directly and the test host adds
# imgcodecs, so they must sit next to the DLL. The venue copy under VisionExt is
# the exact set the extension package was built against -- use those files
# instead of guessing the vcpkg names. The Debug build of the DLL imports the
# *debug* OpenCV flavour instead, so the vcpkg debug runtimes are deployed too;
# the file names differ (opencv_cored.dll / opencv_*4d.dll), so the two sets
# coexist in the venue.
file(GLOB DEPLOY_OPENCV "${VENUE_BIN}/VisionExt/opencv_*.dll")
file(GLOB DEPLOY_OPENCV_DEBUG "${EXT_VCPKG}/debug/bin/opencv_*d.dll")
add_custom_command(TARGET deploy POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DEPLOY_OPENCV} "${DEPLOY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DEPLOY_OPENCV_DEBUG} "${DEPLOY_DIR}"
  COMMENT "copying OpenCV runtimes (release + debug) next to MLDefectDetection.dll")

message(STATUS "MLDefectDetection: deploy folder ${DEPLOY_DIR}")
