include_guard(GLOBAL)

# Keeps the tree buildable while a module directory is still empty.
# Library placeholders export one symbol so the linker still emits an import
# library - dependent targets link against it from the very first build.
function(halcon_placeholder_source target is_executable out_var)
  string(MAKE_C_IDENTIFIER "${target}" ident)
  set(dir "${CMAKE_BINARY_DIR}/placeholder")
  file(MAKE_DIRECTORY "${dir}")
  if(is_executable)
    set(file "${dir}/${ident}_main.c")
    set(content "/* auto-generated placeholder for ${target}: no sources yet */\nint main(void) { return 0; }\n")
  else()
    set(file "${dir}/${ident}_placeholder.c")
    string(CONCAT content
      "/* auto-generated placeholder for ${target}: no sources yet */\n"
      "#if defined(_WIN32)\n"
      "__declspec(dllexport)\n"
      "#endif\n"
      "void halcon_placeholder_${ident}(void) {}\n")
  endif()
  file(WRITE "${file}" "${content}")
  set(${out_var} "${file}" PARENT_SCOPE)
endfunction()
