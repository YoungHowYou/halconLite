# Language bindings. Both link the core runtime and export through LIntExport.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/HalconTarget.cmake)

# --- C interface: halconc.dll ----------------------------------------------
# generated/ holds the P1 placeholder bodies produced by tools/stubgen.py.
# They define all 4135 exported functions with failure return values so the
# symbol table matches the shipped halconc.dll from day one. Real bodies
# replace them domain by domain in P4; regenerate or prune with:
#     python tools/stubgen.py
file(GLOB_RECURSE HALCON_C_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/C/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/C/*.cpp")

halcon_target(halconc SHARED
  SOURCES  ${HALCON_C_SOURCES}
  LIBS     halcon
  EXPORT   LInt)

set_target_properties(halconc PROPERTIES OUTPUT_NAME litecapi)
halcon_bridge_target(halconc halconc.dll litecapi)

# The binding layer needs the internal instance layout (proc+0x28 / proc+0x48
# status blocks) to mirror HcPreCall / HcPostCall byte for byte.
target_include_directories(halconc PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../hlib/base")

# env-gated CRT allocation tracking (HTS_ALLOC_TRACK): counters live in
# litecore, the macros route this module's static-CRT malloc/free through them
option(HTS_ALLOC_TRACK_BUILD "instrument litecapi/litecpp CRT allocs" OFF)
if(HTS_ALLOC_TRACK_BUILD)
  target_compile_definitions(halconc PRIVATE HTS_ALLOC_TRACK_BUILD=1)
  target_compile_options(halconc PRIVATE
    /FI"${CMAKE_CURRENT_SOURCE_DIR}/../hlib/base/alloc_track.h")
endif()

# --- C++ interface: halconcpp.dll -------------------------------------------
file(GLOB_RECURSE HALCON_CPP_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/CPP/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/CPP/*.cpp")

# runtime/ holds the real data model and the HalconAPI bridge, so this library
# needs halconc for the Hc* helpers (HcStoreICTEnc, HcInitOCT, ...) as well as
# halcon for the call framework.
#
# The sources are built once into an OBJECT library because hdevenginecpp ships
# 735 of the same symbols: the shipped hdevenginecpp.dll statically contains the
# HALCON/C++ classes (its symbol table lists real bodies for HTuple, HRegion,
# HObjectBase and friends, not import thunks). Sharing the objects reproduces
# that without compiling 1.6 MB of generated stubs twice.
#
# _LIntDLL matters beyond exporting: __declspec(dllexport) is what makes MSVC
# instantiate the implicit members (copy constructors, operator=) that the
# baseline export list contains. A .def cannot replace it -- listing a symbol
# the compiler never emitted is a hard LNK2001 -- so halconcpp keeps exporting
# through the macro.
add_library(halconcpp_objects OBJECT ${HALCON_CPP_SOURCES})
target_compile_definitions(halconcpp_objects PRIVATE _LIntDLL)
if(HTS_ALLOC_TRACK_BUILD)
  target_compile_definitions(halconcpp_objects PRIVATE HTS_ALLOC_TRACK_BUILD=1)
  target_compile_options(halconcpp_objects PRIVATE
    /FI"${CMAKE_CURRENT_SOURCE_DIR}/../hlib/base/alloc_track.h")
endif()
target_include_directories(halconcpp_objects PRIVATE ${HALCON_INCLUDE_DIR})
target_link_libraries(halconcpp_objects PRIVATE halconc halcon)

halcon_target(halconcpp SHARED
  SOURCES  $<TARGET_OBJECTS:halconcpp_objects>
  LIBS     halconc halcon)

set_target_properties(halconcpp PROPERTIES OUTPUT_NAME litecpp)
halcon_bridge_target(halconcpp halconcpp.dll litecpp)
