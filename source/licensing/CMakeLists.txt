# MVTec licensing stack: liblicense, libhcrypto, libhostid.
# Linked statically into halcon.dll and into the standalone hinfo / hlwd tools.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/HalconTarget.cmake)

halcon_collect_sources("${CMAKE_CURRENT_SOURCE_DIR}" HALCON_LICENSING_SOURCES)

halcon_target(halcon_licensing STATIC
  SOURCES ${HALCON_LICENSING_SOURCES}
  INTERNAL)

target_compile_definitions(halcon_licensing PRIVATE _HLibStatic)


