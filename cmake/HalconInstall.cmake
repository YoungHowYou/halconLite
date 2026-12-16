include_guard(GLOBAL)

# The shipped bin/ tree is the ground truth every baseline in baseline/ was
# derived from. The install rules must never write into it. The check runs as
# an install-time script because `cmake --install --prefix` can override the
# prefix after configuration.
function(halcon_install_code_guard)
  set(HALCON_GUARD_SOURCE_DIR "${CMAKE_SOURCE_DIR}")
  configure_file(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/HalconInstallGuard.cmake.in"
    "${CMAKE_BINARY_DIR}/HalconInstallGuard.cmake"
    @ONLY)
  install(SCRIPT "${CMAKE_BINARY_DIR}/HalconInstallGuard.cmake")
endfunction()

# Installs into the shipped product layout:
#   <prefix>/bin      binaries, Qt plugins and resources
#   <prefix>/include  published headers
#   <prefix>/lib      import libraries
function(halcon_install_layout)
  halcon_install_code_guard()

  get_property(all_targets GLOBAL PROPERTY HALCON_TARGETS)

  # Internal static helpers stay in the build tree, exactly like the shipped
  # lib/ directory which only contains import libraries of public modules.
  set(targets)
  foreach(tgt IN LISTS all_targets)
    get_target_property(is_internal ${tgt} HALCON_INTERNAL)
    if(NOT is_internal)
      list(APPEND targets ${tgt})
    endif()
  endforeach()

  if(targets)
    install(TARGETS ${targets}
      RUNTIME       DESTINATION bin
      LIBRARY       DESTINATION bin
      ARCHIVE       DESTINATION lib)
  endif()

  install(DIRECTORY "${HALCON_INCLUDE_DIR}/" DESTINATION include)

  # HDevelop is not built here. When a local official product bin/ exists,
  # mirror its Qt payload for manual IDE test deployments.
  foreach(extra bin/resources bin/platforms bin/imageformats bin/iconengines
                bin/styles bin/printsupport)
    if(EXISTS "${CMAKE_SOURCE_DIR}/${extra}")
      install(DIRECTORY "${CMAKE_SOURCE_DIR}/${extra}"
              DESTINATION "bin" COMPONENT runtime)
    endif()
  endforeach()
endfunction()

function(halcon_print_configuration)
  get_property(targets GLOBAL PROPERTY HALCON_TARGETS)
  list(LENGTH targets target_count)
  message(STATUS "")
  message(STATUS "HalconLite ${HALCON_PRODUCT_VERSION}")
  message(STATUS "  devtools         : ${HALCON_BUILD_DEVTOOLS}")
  message(STATUS "  tools            : ${HALCON_BUILD_TOOLS}")
  message(STATUS "  targets          : ${target_count} (${targets})")
  message(STATUS "  output           : ${HALCON_OUTPUT_ROOT}")
  message(STATUS "  shipped bin/     : ${CMAKE_SOURCE_DIR}/bin  (read only, kept pristine)")
  halcon_thirdparty_report()
  message(STATUS "")
endfunction()

