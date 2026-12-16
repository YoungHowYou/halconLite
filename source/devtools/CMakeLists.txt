# HDevEngine: HDevelop language front end + LLVM JIT back end.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/HalconTarget.cmake)

file(GLOB_RECURSE HENGINE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/hengine/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/hengine/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/hdevengine/*.cpp")

# LLVM 10, boost 1.85, thrift 0.23, libxml2, libxslt and zlib resolve through
# cmake/HalconThirdParty.cmake. They are linked into the DLL, which is why
# hdevenginecpp.dll needs no third party DLL at runtime.
# The shipped hdevenginecpp.dll exports 735 symbols it shares with halconcpp.dll
# (HTuple, HRegion, HObjectBase, ...). It reaches them by statically containing
# the HALCON/C++ classes; this build links halconcpp.lib and re-exports those
# 735 as .def forwarders instead, so a client still only links
# hdevenginecpp.lib but the module does not drag 13k extra symbols into its
# export table (which is what linking halconcpp_objects would do).
#
# Every class of the C++ API is declared LIntExport, hence EXPORT LInt.
halcon_target(hdevenginecpp SHARED
  SOURCES  ${HENGINE_SOURCES}
  LIBS     halconcpp halconc halcon halcon_thirdparty_devtools
  EXPORT   LInt
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/hengine"
           "${CMAKE_CURRENT_SOURCE_DIR}/hengine/parser"
           "${CMAKE_CURRENT_SOURCE_DIR}/hengine/utilities"
           "${CMAKE_CURRENT_SOURCE_DIR}/hengine/execution"
           "${CMAKE_CURRENT_SOURCE_DIR}/hengine/operatordb"
           "${CMAKE_CURRENT_SOURCE_DIR}/hengine/codemodel"
           "${CMAKE_CURRENT_SOURCE_DIR}/../hlib/system")

set_target_properties(hdevenginecpp PROPERTIES OUTPUT_NAME litedevengine)
halcon_bridge_target(hdevenginecpp hdevenginecpp.dll litedevengine)

# Exactly the 1065 symbols of the shipped DLL, in linker syntax.
target_sources(hdevenginecpp PRIVATE
  "${CMAKE_BINARY_DIR}/def/hdevenginecpp.def"
  # The engine keeps no error text table of its own; this is the runtime's, and
  # without it every failure detail came out as the generic
  # "HALCON operator error" instead of e.g.
  # "Image data management: object has been deleted already".
  "${CMAKE_CURRENT_SOURCE_DIR}/../hlib/system/error_text.c")
