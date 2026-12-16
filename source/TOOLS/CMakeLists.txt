# Command line tools.
#
# Only the tools a user actually launches are reproduced. hbench.exe and
# hcheck_parallel.exe are MVTec's own test and tuning utilities: they are kept
# as shipped originals and used as acceptance drivers (see ?3 L4 of
# docs/HANDOVER.md), never rebuilt here. hlwd.exe is excluded
# as well because it talks to MVTec's licence service over HTTPS.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/HalconTarget.cmake)

# --- hrun: runs HDevelop programs -------------------------------------------
# A HOST, like the shipped hrun.exe: it imports hdevenginecpp + halconcpp +
# halcon and does all HDevelop work through HDevEngineCpp.  It does NOT compile
# the interpreter in, which is what an earlier version did -- that made the
# HDevEngineCpp boundary untested and hid real defects there.
file(GLOB HRUN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/hrun/*.cpp")
# hrun prints the detail line the shipped runtime prints, which is the message
# of the error code; that table is self contained (only <stddef.h>) so it is
# compiled straight in instead of widening halcon.dll's export table.
halcon_target(hrun EXECUTABLE
  SOURCES  ${HRUN_SOURCES}
           "${CMAKE_CURRENT_SOURCE_DIR}/../hlib/system/error_text.c"
  LIBS     hdevenginecpp halconcpp halconc halcon
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/../hlib/system")

set_target_properties(hrun PROPERTIES OUTPUT_NAME literun)

# --- hcomp: standalone extension package compiler ---------------------------
# Compiles extension package .def files; fully independent of the runtime
# (no import of halcon.dll). Static deps: libxml2, libxslt, zlib.
file(GLOB HCOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/hcomp/*.c" "${CMAKE_CURRENT_SOURCE_DIR}/hcomp/*.cpp")
halcon_target(hcomp EXECUTABLE
  SOURCES  ${HCOMP_SOURCES}
  LIBS     halcon_common halcon_thirdparty_tools)

# --- hinfo: licence and environment diagnosis ------------------------------
file(GLOB HINFO_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/hinfo/*.c" "${CMAKE_CURRENT_SOURCE_DIR}/hinfo/*.cpp")
halcon_target(hinfo EXECUTABLE
  SOURCES  ${HINFO_SOURCES}
  LIBS     halcon_licensing)
