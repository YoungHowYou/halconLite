add_subdirectory(common)
add_subdirectory(licensing)
add_subdirectory(hlib)
add_subdirectory(interfaces)

if(HALCON_BUILD_DEVTOOLS)
  add_subdirectory(devtools)
endif()

if(HALCON_BUILD_TOOLS)
  add_subdirectory(TOOLS)
endif()
