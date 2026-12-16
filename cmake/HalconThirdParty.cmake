include_guard(GLOBAL)

# ===========================================================================
#  Third party dependency resolution (vcpkg manifest mode)
#
#  Versions below are the ones HALCON 24.11.3.0 actually ships, recovered from
#  third_party_copyrights.html, third_party_licenses.txt and the per binary
#  SPDX documents shipped next to each binary.
#
#  vcpkg's baseline generally provides newer revisions. The ABI sensitive
#  entries (marked *) must match the shipped version when binary compatibility
#  with existing models or programs matters:
#
#     library        shipped      used by                     note
#     zlib           1.3.2        runtime, devtools, hcomp
#     libpng         1.6.57       runtime
#     tiff           4.7.2        runtime
#     libjpeg-turbo  3.1.0        runtime
#     jpegxr         1.32         runtime                     no vcpkg port, vendored
#     jasper         4.6.4        runtime
#     pcre2          10.44        runtime
#     qhull          2020.2       runtime                     = 8.0.2
#     lapack         3.1.1        runtime
#     fftw3          3.3.10       runtime
#     opencascade    7.7.0        runtime
#     curl           8.19.0       runtime
#     openssl        3.5.7        runtime
#     mimalloc       2.2.7        runtime
#     cjson          1.7.19       runtime
#     protobuf *     3.21.12      runtime                     ONNX model wire format
#     onednn         2.6          runtime (deep learning)
#     onnx *         1.16.2       runtime (deep learning)     protobuf bound
#     llvm *         10.0.0       devtools                    JIT codegen API
#     thrift         0.20.0       devtools
#     libxml2        2.15.3       devtools, hcomp
#     libxslt        1.1.45       devtools, hcomp
#     boost          1.85.0       devtools
#
#  Libraries without a vcpkg port are handled in third_party/vendored/:
#  BigDigits 2.0, SHA2, MiniZip 1.1, JPEG XR 1.32, Intel OpenMP (libiomp5md
#  ships with the product), GS1 AI syntax dictionary and the Scientific
#  Colour Maps data files.
# ===========================================================================
set(HALCON_TP_SHIPPED_VERSIONS
  "zlib=1.3.2" "libpng=1.6.57" "tiff=4.7.2" "libjpeg-turbo=3.1.0"
  "jpegxr=1.32" "jasper=4.6.4" "pcre2=10.44" "qhull=2020.2"
  "lapack=3.1.1" "fftw3=3.3.10" "opencascade=7.7.0" "curl=8.19.0"
  "openssl=3.5.7" "mimalloc=2.2.7" "cjson=1.7.19" "protobuf=3.21.12"
  "onednn=2.6" "onnx=1.16.2" "llvm=10.0.0" "thrift=0.20.0"
  "libxml2=2.15.3" "libxslt=1.1.45" "boost=1.85.0")

set(HALCON_TP_HITS "")
set(HALCON_TP_MISSES "")

function(halcon_tp_note label found)
  if(found)
    set_property(GLOBAL APPEND PROPERTY HALCON_TP_HITS "${label}")
  else()
    set_property(GLOBAL APPEND PROPERTY HALCON_TP_MISSES "${label}")
  endif()
endfunction()

# --- image codecs ----------------------------------------------------------
# read_image / read_sequence need libpng, libjpeg, libtiff and zlib. The shipped
# halcon.dll links them statically and imports nothing but system DLLs, so the
# same static triplet is the right source here.
#
# Point HALCON_CODECS_ROOT at a vcpkg installed tree built with the
# x64-windows-static triplet (the CRT matches: HalconCompiler.cmake selects
# MultiThreaded, i.e. /MT, for every shipped binary). Without it the codecs are
# simply not found: the build still succeeds and the image I/O operators answer
# #5200 instead of reading a file.
#
#   $env:HALCONLITE_CODECS_ROOT = ".../vcpkg_installed/x64-windows-static"
#   cmake --preset vs2019-x64
#
# The explicit include/lib variables are set here because CMake's FindPNG and
# FindZLIB do not follow a bare *_ROOT on every generator, and vcpkg names the
# static zlib library zs.lib rather than zlib.lib.
if(HALCON_CODECS_ROOT)
  set(_codecs "${HALCON_CODECS_ROOT}")
  if(NOT ZLIB_INCLUDE_DIR)
    set(ZLIB_INCLUDE_DIR "${_codecs}/include")
  endif()
  if(NOT ZLIB_LIBRARY)
    find_library(ZLIB_LIBRARY NAMES zs zlib z PATHS "${_codecs}/lib" NO_DEFAULT_PATH)
  endif()
  if(NOT PNG_PNG_INCLUDE_DIR)
    set(PNG_PNG_INCLUDE_DIR "${_codecs}/include")
  endif()
  if(NOT PNG_LIBRARY)
    find_library(PNG_LIBRARY NAMES libpng16 png16 png PATHS "${_codecs}/lib" NO_DEFAULT_PATH)
  endif()
  if(NOT TIFF_INCLUDE_DIR)
    set(TIFF_INCLUDE_DIR "${_codecs}/include")
  endif()
  if(NOT TIFF_LIBRARY_RELEASE)
    find_library(TIFF_LIBRARY_RELEASE NAMES tiff libtiff PATHS "${_codecs}/lib" NO_DEFAULT_PATH)
  endif()
  if(NOT JPEG_INCLUDE_DIR)
    set(JPEG_INCLUDE_DIR "${_codecs}/include")
  endif()
  if(NOT JPEG_LIBRARY_RELEASE)
    find_library(JPEG_LIBRARY_RELEASE NAMES jpeg turbojpeg PATHS "${_codecs}/lib" NO_DEFAULT_PATH)
  endif()
endif()

# --- core runtime (halcon.dll) ---------------------------------------------
find_package(ZLIB        QUIET)
find_package(PNG         QUIET)
find_package(TIFF        QUIET)
find_package(JPEG        QUIET)
find_package(Jasper      QUIET)
find_package(pcre2       CONFIG QUIET)
find_package(Qhull       CONFIG QUIET)
find_package(FFTW3       CONFIG QUIET)
find_package(OpenCASCADE CONFIG QUIET)
find_package(CURL        CONFIG QUIET)
find_package(OpenSSL     QUIET)
find_package(mimalloc    CONFIG QUIET)
find_package(cJSON       CONFIG QUIET)
find_package(protobuf    CONFIG QUIET)
find_package(dnnl        CONFIG QUIET)
find_package(onnx        CONFIG QUIET)

add_library(halcon_thirdparty_core INTERFACE)
halcon_tp_note(zlib ${ZLIB_FOUND})
halcon_tp_note(libpng ${PNG_FOUND})
halcon_tp_note(tiff ${TIFF_FOUND})
halcon_tp_note(libjpeg-turbo ${JPEG_FOUND})
halcon_tp_note(jasper ${Jasper_FOUND})
halcon_tp_note(pcre2 ${pcre2_FOUND})
halcon_tp_note(qhull ${Qhull_FOUND})
halcon_tp_note(fftw3 ${FFTW3_FOUND})
halcon_tp_note(opencascade ${OpenCASCADE_FOUND})
halcon_tp_note(curl ${CURL_FOUND})
halcon_tp_note(openssl ${OpenSSL_FOUND})
halcon_tp_note(mimalloc ${mimalloc_FOUND})
halcon_tp_note(cjson ${cJSON_FOUND})
halcon_tp_note(protobuf ${protobuf_FOUND})
halcon_tp_note(onednn ${dnnl_FOUND})
halcon_tp_note(onnx ${onnx_FOUND})

foreach(tp
    ZLIB::ZLIB PNG::PNG TIFF::TIFF JPEG::JPEG Jasper::Jasper
    PCRE2::8BIT Qhull::qhull_r FFTW3::fftw3 CURL::libcurl
    OpenSSL::Crypto OpenSSL::SSL
    mimalloc-static cjson protobuf::libprotobuf DNNL onnx)
  if(TARGET ${tp})
    target_link_libraries(halcon_thirdparty_core INTERFACE ${tp})
  endif()
endforeach()
if(TARGET mimalloc AND NOT TARGET mimalloc-static)
  target_link_libraries(halcon_thirdparty_core INTERFACE mimalloc)
endif()
if(OpenCASCADE_FOUND AND OpenCASCADE_LIBRARIES)
  target_link_libraries(halcon_thirdparty_core INTERFACE ${OpenCASCADE_LIBRARIES})
endif()

# --- devtools: HDevEngine parser + LLVM JIT ---------------------------------
add_library(halcon_thirdparty_devtools INTERFACE)
if(HALCON_BUILD_DEVTOOLS)
  find_package(LibXml2  QUIET)
  find_package(LibXslt  QUIET)
  find_package(Thrift   CONFIG QUIET)
  find_package(LLVM     CONFIG QUIET)
  find_package(Boost 1.74 CONFIG QUIET COMPONENTS
               filesystem program_options thread regex property_tree uuid iostreams)
  halcon_tp_note(llvm ${LLVM_FOUND})
  halcon_tp_note(thrift ${Thrift_FOUND})
  halcon_tp_note(libxml2 ${LibXml2_FOUND})
  halcon_tp_note(libxslt ${LibXslt_FOUND})
  halcon_tp_note(boost ${Boost_FOUND})

  target_link_libraries(halcon_thirdparty_devtools INTERFACE halcon_thirdparty_core)
  foreach(tp LibXml2::LibXml2 LibXslt::LibXslt)
    if(TARGET ${tp})
      target_link_libraries(halcon_thirdparty_devtools INTERFACE ${tp})
    endif()
  endforeach()
  if(TARGET thriftmd)
    target_link_libraries(halcon_thirdparty_devtools INTERFACE thriftmd)
  elseif(TARGET thrift)
    target_link_libraries(halcon_thirdparty_devtools INTERFACE thrift)
  endif()
  foreach(c filesystem program_options thread regex property_tree uuid iostreams)
    if(TARGET Boost::${c})
      target_link_libraries(halcon_thirdparty_devtools INTERFACE Boost::${c})
    endif()
  endforeach()
  # LLVM ships component libraries rather than one target.
  if(LLVM_FOUND AND COMMAND llvm_map_components_to_libnames)
    llvm_map_components_to_libnames(HALCON_LLVM_LIBS
      core support irreader mcjit executionengine native)
    target_link_libraries(halcon_thirdparty_devtools INTERFACE ${HALCON_LLVM_LIBS})
  endif()
endif()

# --- tools: hcomp links only the XML stack ----------------------------------
add_library(halcon_thirdparty_tools INTERFACE)
if(HALCON_BUILD_TOOLS)
  if(NOT LibXml2_FOUND)
    find_package(LibXml2 QUIET)
    halcon_tp_note(libxml2 ${LibXml2_FOUND})
  endif()
  if(NOT LibXslt_FOUND)
    find_package(LibXslt QUIET)
    halcon_tp_note(libxslt ${LibXslt_FOUND})
  endif()
  if(TARGET ZLIB::ZLIB)
    target_link_libraries(halcon_thirdparty_tools INTERFACE ZLIB::ZLIB)
  endif()
  foreach(tp LibXml2::LibXml2 LibXslt::LibXslt)
    if(TARGET ${tp})
      target_link_libraries(halcon_thirdparty_tools INTERFACE ${tp})
    endif()
  endforeach()
endif()

function(halcon_thirdparty_report)
  get_property(hits  GLOBAL PROPERTY HALCON_TP_HITS)
  get_property(misses GLOBAL PROPERTY HALCON_TP_MISSES)
  list(REMOVE_DUPLICATES hits)
  list(REMOVE_DUPLICATES misses)
  list(LENGTH hits nh)
  list(LENGTH misses nm)
  message(STATUS "  third party      : ${nh} resolved, ${nm} not found")
  if(misses)
    message(STATUS "  missing          : ${misses}")
  endif()
endfunction()

