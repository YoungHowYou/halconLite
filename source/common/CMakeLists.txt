# Shared internal helpers: IO helpers, containers, colour conversion.
# Linked statically into halcon.dll, so no export macros and no import library.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/HalconTarget.cmake)

halcon_collect_sources("${CMAKE_CURRENT_SOURCE_DIR}" HALCON_COMMON_SOURCES)

halcon_target(halcon_common STATIC
  SOURCES ${HALCON_COMMON_SOURCES}
  INTERNAL)

target_compile_definitions(halcon_common PRIVATE _HLibStatic)



