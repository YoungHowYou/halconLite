# ============================================================================
#  HalconLite - build tree skeleton
#
#  Mirrors the shipped HALCON 24.11.3.0 product layout:
#     bin/      runtime (dll + exe + Qt plugins + resources)
#     include/  published headers (halconc, halconcpp, hclib, hdevengine, hlib)
#     lib/      import libraries
#
#  source/ holds the module tree; module bodies are added incrementally.
# ============================================================================
cmake_minimum_required(VERSION 3.25)

project(HalconLite
  VERSION 24.11.3.0
  DESCRIPTION "HALCON-compatible machine vision runtime"
  LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# The two interface DLLs export through .def files generated from baseline/ so
# each one carries exactly the symbol list of the shipped DLL (see
# tools/gen_def.py). Only the standard library is needed, so any python3 works.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  execute_process(
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_def.py"
            "${CMAKE_BINARY_DIR}/def"
    RESULT_VARIABLE gen_def_rc
    OUTPUT_VARIABLE gen_def_out)
  message(STATUS "${gen_def_out}")
  if(NOT gen_def_rc EQUAL 0)
    message(FATAL_ERROR "tools/gen_def.py failed (${gen_def_rc})")
  endif()
else()
  message(FATAL_ERROR
    "python3 is required to generate the .def export lists")
endif()

include(HalconOptions)
include(HalconCompiler)
include(HalconThirdParty)
include(HalconTarget)
include(HalconInstall)

add_subdirectory(third_party)
add_subdirectory(source)

halcon_install_layout()
halcon_print_configuration()


