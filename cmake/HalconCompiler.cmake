include_guard(GLOBAL)

# All HalconLite binaries link the CRT statically: release artefacts import no
# vcruntime140/msvcp140. HDevelop itself is no longer a build product; the
# official host executable is validated against these DLLs instead.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
  add_compile_options(/utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor /bigobj /W3)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
  add_compile_options(-Wall -Wextra)
endif()

# include/HDeclSpec.h picks dllexport through these switches:
#   _HLibDLL    -> HLibExport becomes __declspec(dllexport)   (core runtime)
#   _LIntDLL    -> LIntExport becomes __declspec(dllexport)   (language bindings)
#   _HLibStatic -> HLibExport becomes empty                   (static link)
function(halcon_set_export_macros target kind)
  if(NOT TARGET ${target})
    return()
  endif()
  if(kind STREQUAL "HLib")
    target_compile_definitions(${target} PRIVATE _HLibDLL)
  elseif(kind STREQUAL "LInt")
    target_compile_definitions(${target} PRIVATE _LIntDLL)
  endif()
endfunction()
