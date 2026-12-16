include_guard(GLOBAL)
include(${CMAKE_CURRENT_LIST_DIR}/HalconPlaceholder.cmake)

# halcon_target(<name> <SHARED|STATIC|MODULE|EXECUTABLE>
#               [SOURCES ...] [LIBS ...] [DEFS ...] [INCLUDES ...]
#               [EXPORT <HLib|LInt>] [NO_PLACEHOLDER] [INTERNAL])
#
# Creates one target, drops its artefacts into <build>/out, and wires the
# export macros declared in include/HDeclSpec.h (see halcon_set_export_macros).
# INTERNAL marks build tree helpers that must not be installed.
function(halcon_target NAME TYPE)
  cmake_parse_arguments(A "NO_PLACEHOLDER;INTERNAL" "EXPORT" "SOURCES;LIBS;DEFS;INCLUDES" ${ARGN})

  set(sources ${A_SOURCES})
  if(NOT sources AND NOT A_NO_PLACEHOLDER)
    if(TYPE STREQUAL "EXECUTABLE")
      halcon_placeholder_source(${NAME} TRUE placeholder_file)
    else()
      halcon_placeholder_source(${NAME} FALSE placeholder_file)
    endif()
    set(sources ${placeholder_file})
    message(STATUS "halcon: ${NAME} has no sources yet, using a placeholder")
  endif()

  if(TYPE STREQUAL "EXECUTABLE")
    add_executable(${NAME} ${sources})
  else()
    add_library(${NAME} ${TYPE} ${sources})
  endif()

  if(NOT "${A_DEFS}" STREQUAL "")
    target_compile_definitions(${NAME} PRIVATE ${A_DEFS})
  endif()
  target_include_directories(${NAME} PRIVATE ${HALCON_INCLUDE_DIR} ${A_INCLUDES})
  if(NOT "${A_LIBS}" STREQUAL "")
    target_link_libraries(${NAME} PRIVATE ${A_LIBS})
  endif()

  set_target_properties(${NAME} PROPERTIES
    OUTPUT_NAME                   "${NAME}"
    RUNTIME_OUTPUT_DIRECTORY      "${HALCON_RUNTIME_OUTPUT_DIRECTORY}"
    LIBRARY_OUTPUT_DIRECTORY      "${HALCON_LIBRARY_OUTPUT_DIRECTORY}"
    ARCHIVE_OUTPUT_DIRECTORY      "${HALCON_ARCHIVE_OUTPUT_DIRECTORY}"
    PDB_OUTPUT_DIRECTORY          "${CMAKE_BINARY_DIR}/pdb/$<CONFIG>"
    COMPILE_PDB_OUTPUT_DIRECTORY  "${CMAKE_BINARY_DIR}/pdb/$<CONFIG>")

  if(A_EXPORT)
    halcon_set_export_macros(${NAME} ${A_EXPORT})
  endif()

  if(A_INTERNAL)
    set_target_properties(${NAME} PROPERTIES HALCON_INTERNAL TRUE)
  endif()

  set_property(GLOBAL APPEND PROPERTY HALCON_TARGETS ${NAME})
endfunction()

# halcon_bridge_target(<primary-target> <original-dll-name> <renamed-module>
#                      [DATA_EXPORT <name> ...])
#
# Builds a legacy-name DLL beside the renamed runtime. Ordinary exports become
# PE export forwarders to the same symbol in <renamed-module>. Data exports are
# local compatibility slots initialized from the renamed module at
# DLL_PROCESS_ATTACH; this is the
# part a linker forwarder cannot express reliably for data. Extra positional
# names after the module name are the data exports.
function(halcon_bridge_target PRIMARY ORIGINAL_DLL RENAMED_MODULE)
  if(NOT WIN32)
    return()
  endif()

  set(data_exports ${ARGN})
  get_filename_component(original_base "${ORIGINAL_DLL}" NAME_WE)
  set(def "${CMAKE_BINARY_DIR}/def_bridge/${ORIGINAL_DLL}.def")
  set(data_source "${CMAKE_BINARY_DIR}/def_bridge/${ORIGINAL_DLL}.data.c")
  set(generate_args
      --input "$<TARGET_FILE:${PRIMARY}>"
      --library "${ORIGINAL_DLL}"
      --target-module "${RENAMED_MODULE}"
      --output "${def}"
      --data-source "${data_source}")
  if(data_exports)
    list(APPEND generate_args --anchor IsInitHlib)
    foreach(data_export IN LISTS data_exports)
      list(APPEND generate_args --data-export "${data_export}")
    endforeach()
  endif()

  add_custom_command(
    OUTPUT "${def}" "${data_source}"
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/tools/gen_bridge_def.py"
            ${generate_args}
    DEPENDS "${PRIMARY}"
            "${CMAKE_SOURCE_DIR}/tools/gen_bridge_def.py"
    COMMENT "Generating export-forwarder bridge for ${ORIGINAL_DLL}"
    VERBATIM)

  set(bridge "${PRIMARY}_bridge")
  add_library(${bridge} SHARED "${data_source}" "${def}")
  target_link_libraries(${bridge} PRIVATE
    "${HALCON_ARCHIVE_OUTPUT_DIRECTORY}/$<CONFIG>/${RENAMED_MODULE}.lib")
  add_dependencies(${bridge} ${PRIMARY})
  set_target_properties(${bridge} PROPERTIES
    OUTPUT_NAME                   "${original_base}"
    RUNTIME_OUTPUT_DIRECTORY      "${HALCON_RUNTIME_OUTPUT_DIRECTORY}"
    LIBRARY_OUTPUT_DIRECTORY      "${HALCON_LIBRARY_OUTPUT_DIRECTORY}"
    ARCHIVE_OUTPUT_DIRECTORY      "${HALCON_ARCHIVE_OUTPUT_DIRECTORY}"
    LINKER_LANGUAGE               C)

  set_property(GLOBAL APPEND PROPERTY HALCON_TARGETS ${bridge})
endfunction()

# Collects sources of every leaf directory below <root> into <out_var>.
function(halcon_collect_sources root out_var)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS
    "${root}/*.c" "${root}/*.cc" "${root}/*.cpp" "${root}/*.cxx")
  set(${out_var} ${sources} PARENT_SCOPE)
endfunction()
