# Vendored third party code that has no vcpkg port.
#
#   bigdigits          BigDigits 2.0                    bignum for the crypto stack
#   sha2               SHA2 (Olivier Gay, 2007-02-02)   licence signing
#   minizip            MiniZip 1.1                      zlib contrib
#   jpegxr             JPEG XR 1.32                     image I/O inside halcon.dll
#   gs1-ai-dictionary  GS1 AI syntax dictionary data    barcode operators
#
# Drop the upstream sources into the matching directory. Each such directory is
# expected to provide a CMakeLists.txt exporting an INTERFACE or STATIC target
# named after the directory, e.g. `bigdigits`.
#
# Intel OpenMP is intentionally absent: libiomp5md.lib / libiomp5md.dll already
# ship in lib/ and bin/ and are simply consumed from there.

foreach(vendored IN ITEMS bigdigits sha2 minizip jpegxr)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendored/${vendored}/CMakeLists.txt")
    add_subdirectory("vendored/${vendored}")
    message(STATUS "halcon: vendored library ${vendored}")
  endif()
endforeach()
