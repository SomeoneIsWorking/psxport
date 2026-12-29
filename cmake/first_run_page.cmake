# psxport_add_first_run_page(<target> DIR <folder>)
# Compiles the look of the product's first-run screen into <target> as psx::host::productFirstRunPage
# (runtime/psx/catalog/first_run_page.h). <folder> holds page.json (`accent`, `align`), and the picture.png and
# emblem.png tools/port/first_run_art.py draws.
include_guard(GLOBAL)

function(psxport_add_first_run_page target)
  cmake_parse_arguments(PARSE_ARGV 1 PAGE "" "DIR" "")
  if(NOT PAGE_DIR OR PAGE_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "psxport_add_first_run_page(<target> DIR <folder>)")
  endif()
  cmake_path(ABSOLUTE_PATH PAGE_DIR NORMALIZE)
  set(_tools "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools")
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/first_run_page/${target}.cpp")
  add_custom_command(
    OUTPUT "${_out}"
    COMMAND "${Python3_EXECUTABLE}" "${_tools}/embed_first_run_page.py" --dir "${PAGE_DIR}" --out "${_out}"
    DEPENDS "${PAGE_DIR}/page.json" "${PAGE_DIR}/picture.png" "${PAGE_DIR}/emblem.png"
            "${_tools}/embed_first_run_page.py" "${_tools}/embed_menu_skin.py"
    COMMENT "Embedding ${target}'s first-run page"
    VERBATIM)
  target_sources(${target} PRIVATE "${_out}")
endfunction()
