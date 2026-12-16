include_guard(GLOBAL)

# --- build scope ------------------------------------------------------------
option(HALCON_BUILD_DEVTOOLS  "Build HDevEngine (devtools/hengine)"                   ON)
option(HALCON_BUILD_TOOLS     "Build the command line tools (source/TOOLS)"           ON)
option(HALCON_BUILD_TESTS     "Build smoke tests"                                     OFF)

option(HALCON_USE_SYSTEM_THIRDPARTY       "Resolve third party libraries via find_package instead of third_party/"        OFF)

# --- identity ---------------------------------------------------------------
# Keep in sync with include/HVersNum.h.
set(HALCON_PRODUCT_VERSION "${PROJECT_VERSION}")
set(HALCON_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/include" CACHE PATH "Published headers")

# --- output layout ----------------------------------------------------------
# Everything lands in <build>/out/{bin,lib} so a build can be smoke-tested in
# place and compared against the shipped bin/ and lib/ trees.
set(HALCON_OUTPUT_ROOT              "${CMAKE_BINARY_DIR}/out")
set(HALCON_RUNTIME_OUTPUT_DIRECTORY "${HALCON_OUTPUT_ROOT}/bin")
set(HALCON_LIBRARY_OUTPUT_DIRECTORY "${HALCON_OUTPUT_ROOT}/bin")
set(HALCON_ARCHIVE_OUTPUT_DIRECTORY "${HALCON_OUTPUT_ROOT}/lib")


