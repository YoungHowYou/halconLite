# =============================================================================
#  ELTiming -- 用 C++ HDevEngine 测 EL.hdev 的 Detection_process 耗时
#
#  配置并构建（在 halconLite 根目录）：
#     cmake --preset vs2019-x64            # 运行时先有一份 Release 构建
#     cmake -S integrations/ELTiming -B build/eltiming -G "Visual Studio 16 2019" -A x64
#     cmake --build build/eltiming --config Release
#
#  产物：build/eltiming/bin/Release/ELTiming.exe
#        build/eltiming/deploy/           <- 拷到新电脑就能跑的自包含目录
#
#  只链接自建运行时（litecpp / litedevengine / litecore），不链接任何 HALCON
#  产品 DLL；不需要 OpenCV（读图走运行时自己的 read_image）。
# =============================================================================
cmake_minimum_required(VERSION 3.20)
project(ELTiming CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(IMPL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" ABSOLUTE)
set(HALCONLITE_ROOT "${IMPL_ROOT}/../.." CACHE PATH "halconLite checkout root")
set(LITE_LIB_DIR "${HALCONLITE_ROOT}/build/vs2019-x64/out/lib/Release")
set(LITE_BIN_DIR "${HALCONLITE_ROOT}/build/vs2019-x64/out/bin/Release")
set(VENUE_BIN    "${HALCONLITE_ROOT}/build/acceptance/bin")

# 部署目录：默认放到 build/eltiming/deploy，拷走即可
set(DEPLOY_DIR "${CMAKE_BINARY_DIR}/deploy" CACHE PATH "self-contained folder for a new PC")

# 脚本 / 模型来源目录，通过 -DEL_TIMING_SOURCE_DIR=... 指定
set(EL_TIMING_SOURCE_DIR "${IMPL_ROOT}/../MLDefectDetection" CACHE PATH
    "folder that provides EL.hdev + config/AlgConfig/semseg_576_int8.xml")

# 测试用图：每个目录取文件名排序后的前两张（第 1、2 张 = 一组 Bottom/Top），
# 拷到 deploy/images/{1,2,3}/，程序默认就从这里读（相对 exe 目录）
set(EL_TIMING_IMAGES_DIR "" CACHE PATH
    "folder with the 1/2/3 image sets shipped next to ELTiming.exe")

# 要跑哪份脚本：默认用 EL_TIMING_SOURCE_DIR/EL.hdev，改了脚本想固定用某一份就指这里
# （构建会把它 copy_if_different 到 deploy/hdev/EL.hdev，直接改 deploy 里那份会被覆盖）
set(EL_TIMING_SCRIPT "${EL_TIMING_SOURCE_DIR}/EL.hdev" CACHE FILEPATH
    "EL.hdev shipped as deploy/hdev/EL.hdev")
option(EL_TIMING_SHIP_IMAGES "copy the first image pair into deploy/images" ON)

if(NOT EXISTS "${LITE_LIB_DIR}/litedevengine.lib")
  message(FATAL_ERROR "self-built runtime not found under ${LITE_LIB_DIR}; run 'cmake --build --preset release' first")
endif()

# 一组测试图（每个目录前两张），configure 时定下来，deploy 时拷进 images/
set(EL_TIMING_IMAGE_FILES "")
if(EL_TIMING_SHIP_IMAGES)
  foreach(_sub 1 2 3)
    file(GLOB _pair "${EL_TIMING_IMAGES_DIR}/${_sub}/*.png")
    list(SORT _pair)
    list(LENGTH _pair _n)
    if(_n LESS 2)
      message(WARNING "ELTiming: ${EL_TIMING_IMAGES_DIR}/${_sub} has fewer than 2 png files, no images shipped")
    else()
      list(GET _pair 0 _b)
      list(GET _pair 1 _t)
      list(APPEND EL_TIMING_IMAGE_FILES "${_sub}:${_b}" "${_sub}:${_t}")
    endif()
  endforeach()
endif()

add_executable(ELTiming src/main.cpp)

target_include_directories(ELTiming PRIVATE
  "${HALCONLITE_ROOT}/include"
  "${HALCONLITE_ROOT}/include/halconcpp"
  "${HALCONLITE_ROOT}/include/hdevengine")

target_compile_definitions(ELTiming PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_directories(ELTiming PRIVATE "${LITE_LIB_DIR}")
target_link_libraries(ELTiming PRIVATE litedevengine.lib litecpp.lib litecore.lib)

set_target_properties(ELTiming PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")

if(MSVC)
  target_compile_options(ELTiming PRIVATE /utf-8 /W3)
endif()

# ---------------------------------------------------------------- deploy
# 自包含目录：exe + 四个运行时 DLL + hdev/EL.hdev + 模型 + VisionExt 包
# （VisionExt 子目录里带着 OpenVINO/OpenCV/TBB 那一整套，直接抄场地那份）
add_custom_target(deploy ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}/hdev"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}/config/AlgConfig"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "$<TARGET_FILE:ELTiming>" "${DEPLOY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${LITE_BIN_DIR}/litecore.dll" "${LITE_BIN_DIR}/litecpp.dll"
          "${LITE_BIN_DIR}/litecapi.dll" "${LITE_BIN_DIR}/litedevengine.dll"
          "${DEPLOY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${EL_TIMING_SCRIPT}" "${DEPLOY_DIR}/hdev/EL.hdev"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${EL_TIMING_SOURCE_DIR}/config/AlgConfig/semseg_576_int8.xml"
          "${EL_TIMING_SOURCE_DIR}/config/AlgConfig/semseg_576_int8.bin"
          "${DEPLOY_DIR}/config/AlgConfig"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${DEPLOY_DIR}/images/1" "${DEPLOY_DIR}/images/2" "${DEPLOY_DIR}/images/3"
  DEPENDS ELTiming
  COMMENT "deploying ELTiming to ${DEPLOY_DIR}")

if(EL_TIMING_IMAGE_FILES)
  foreach(_item ${EL_TIMING_IMAGE_FILES})
    string(FIND "${_item}" ":" _colon)
    string(SUBSTRING "${_item}" 0 ${_colon} _sub)
    math(EXPR _from "${_colon} + 1")
    string(SUBSTRING "${_item}" ${_from} -1 _file)
    add_custom_command(TARGET deploy POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              "${_file}" "${DEPLOY_DIR}/images/${_sub}"
      COMMENT "copying a test image into images/${_sub}")
  endforeach()
endif()

# VisionExt（含 OpenVINO/OpenCV 运行库）：目录较大，只在缺失时整目录复制
add_custom_command(TARGET deploy POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${VENUE_BIN}/VisionExt" "${DEPLOY_DIR}/VisionExt"
  COMMENT "copying the VisionExt package next to ELTiming.exe")

# 测试图：可选，1/2/3 各前两张 = Bottom×3 + Top×3。
# 程序默认就找 <exe目录>/images/{1,2,3} 的 pair 0，所以 deploy 目录不传参数也能直接跑。
set(EL_TIMING_IMAGES_DIR "" CACHE PATH
    "folder with the 1/2/3 image sub folders; empty = ship without sample images")
if(EL_TIMING_IMAGES_DIR AND EXISTS "${EL_TIMING_IMAGES_DIR}")
  foreach(_sub 1 2 3)
    file(GLOB _pair "${EL_TIMING_IMAGES_DIR}/${_sub}/*.png")
    list(SORT _pair)
    list(LENGTH _pair _n)
    if(_n GREATER 1)
      list(GET _pair 0 _img0)
      list(GET _pair 1 _img1)
      add_custom_command(TARGET deploy POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}/images/${_sub}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_img0}" "${_img1}" "${DEPLOY_DIR}/images/${_sub}"
        COMMENT "copying sample images (${_sub})")
    else()
      message(STATUS "ELTiming: no sample images in ${EL_TIMING_IMAGES_DIR}/${_sub}, skipped")
    endif()
  endforeach()
else()
  message(STATUS "ELTiming: EL_TIMING_IMAGES_DIR not found, shipping without sample images")
endif()

# VC 运行库 app-local：新电脑上没有 VC++ 2015-2022 x64 运行库时，把 msvcp140 /
# vcruntime140 一起带上就不用装 redist（微软允许 app-local 部署这几个 DLL）。
set(VC_REDIST_DIR "C:/Program Files (x86)/Microsoft Visual Studio/2019/Community/VC/Redist/MSVC/14.29.30133/x64/Microsoft.VC142.CRT"
    CACHE PATH "VC142 CRT redist folder; set to '' to skip the app-local copy")
if(EXISTS "${VC_REDIST_DIR}")
  file(GLOB VC_CRT_DLLS "${VC_REDIST_DIR}/*.dll")
  add_custom_command(TARGET deploy POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${VC_CRT_DLLS} "${DEPLOY_DIR}"
    COMMENT "copying the VC142 CRT next to ELTiming.exe (app-local)")
else()
  message(STATUS "ELTiming: VC142 redist not found, the target PC needs the VC++ runtime installed")
endif()

message(STATUS "ELTiming: deploy folder ${DEPLOY_DIR}")
