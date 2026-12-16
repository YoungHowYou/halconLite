# Core runtime: halcon.dll
#
# The 30 algorithm domains below are the real MVTec split (recovered from the
# source paths embedded in the shipped binaries). They compile into one DLL;
# domain internal static libraries can be introduced later without moving files.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/HalconTarget.cmake)

set(HALCON_HLIB_DOMAINS
    base basepp tuple handle memory tools system
    image filter region morphology segmentation
    graphics file container transformation xld
    matching 3d_matching 3d_object_model 3d_reconstruction
    calibration 1d_measuring 2d_metrology inspection
    identification ocr classification mathematics ml cnn
    ext
    # host: the HDevelop host layer (HLI* / Hct* / env / error), which the IDE
    # needs but no operator body ever calls. Kept apart from `system` so the
    # dispatch machinery and the IDE bridge stay separable.
    host)

set(HALCON_HLIB_SOURCES "")
set(HALCON_HLIB_RESOURCES "")

# The version resource is part of the contract, not decoration: HDevelop reads
# halcon.dll's file version and compares it with the one recorded in the help
# index, so the dll has to carry it.
if(WIN32)
  list(APPEND HALCON_HLIB_RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/halcon.rc")
endif()
foreach(domain IN LISTS HALCON_HLIB_DOMAINS)
  file(GLOB domain_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/${domain}/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/${domain}/*.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/${domain}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/${domain}/*.cxx")
  list(APPEND HALCON_HLIB_SOURCES ${domain_sources})
endforeach()

# Image codecs are optional: with libpng present read_image decodes PNG,
# without it the operator answers #5200 (see source/hlib/image/readimage.c).
set(HALCON_HLIB_DEFS "")
if(PNG_FOUND AND ZLIB_FOUND)
  list(APPEND HALCON_HLIB_DEFS HALCONLITE_HAVE_PNG)
endif()
if(JPEG_FOUND)
  list(APPEND HALCON_HLIB_DEFS HALCONLITE_HAVE_JPEG)
endif()
if(TIFF_FOUND)
  list(APPEND HALCON_HLIB_DEFS HALCONLITE_HAVE_TIFF)
endif()

# Text rasterization uses GDI; query_font enumerates DirectWrite families.
set(HALCON_HLIB_PLATFORM_LIBS "")
if(WIN32)
  list(APPEND HALCON_HLIB_PLATFORM_LIBS gdi32)
endif()

# libtiff is linked as a bare archive rather than through its imported target,
# so the codecs its tif_lzma.c refers to have to be named explicitly: without
# lzma.lib the link fails on lzma_code/lzma_end even though no TIFF file in the
# corpus uses LZMA compression.
if(TIFF_FOUND AND TIFF_LIBRARY_RELEASE)
  get_filename_component(_halcon_tiff_dir "${TIFF_LIBRARY_RELEASE}" DIRECTORY)
  find_library(HALCON_LZMA_LIBRARY NAMES lzma liblzma
               PATHS "${_halcon_tiff_dir}" NO_DEFAULT_PATH)
  if(HALCON_LZMA_LIBRARY)
    list(APPEND HALCON_HLIB_PLATFORM_LIBS ${HALCON_LZMA_LIBRARY})
  endif()
endif()

halcon_target(halcon SHARED
  SOURCES  ${HALCON_HLIB_SOURCES} ${HALCON_HLIB_RESOURCES}
  LIBS     halcon_licensing halcon_common halcon_thirdparty_core
           ${HALCON_HLIB_PLATFORM_LIBS}
  DEFS     ${HALCON_HLIB_DEFS}
  EXPORT   HLib)

# The renamed runtime is the deployable product; the original-name module is
# generated separately as a pure export forwarder for legacy hosts.
set_target_properties(halcon PROPERTIES OUTPUT_NAME litecore)
# These are exported objects, not functions; the bridge initializes its local
# compatibility slots from litecore's real data during DLL_PROCESS_ATTACH.
halcon_bridge_target(halcon halcon.dll litecore
  HDoLicenseError
  HDoLowError
  HTraceMemory
  HpThreadMutexLock
  HpThreadMutexTrylock
  HpThreadMutexUnlock
  __HA_VS_d
  __Hs_fT_nE
  cpar_default
  h_default
  s_default
  g_dict_type)

# Domain headers are shared across domains (base/hproc_internal.h is used by
# system/opdispatch.c and by the halconc binding layer).
target_include_directories(halcon PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/base"
  "${CMAKE_CURRENT_SOURCE_DIR}/system"
  "${CMAKE_CURRENT_SOURCE_DIR}/image"
  "${CMAKE_CURRENT_SOURCE_DIR}/tuple"
  "${CMAKE_CURRENT_SOURCE_DIR}/handle"
  "${CMAKE_CURRENT_SOURCE_DIR}/container"
  "${CMAKE_CURRENT_SOURCE_DIR}/file")



