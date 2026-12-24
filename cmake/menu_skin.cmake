# psxport_add_menu_skin(<target> NAME <name> DIR <folder>)
# Builds a title's overlay menu (runtime/ui/menu_skin.h) into <target>: every file under <folder>, which holds menu.rml
# with its styles, fonts and pictures. The title includes "<name>_menu_skin.h" and returns its `skin` from
# GameRuntime::menuSkin().
include_guard(GLOBAL)

function(psxport_add_menu_skin target)
  cmake_parse_arguments(PARSE_ARGV 1 SKIN "" "NAME;DIR" "")
  if(NOT SKIN_NAME OR NOT SKIN_DIR OR SKIN_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "psxport_add_menu_skin(<target> NAME <name> DIR <folder>)")
  endif()
  cmake_path(ABSOLUTE_PATH SKIN_DIR NORMALIZE)
  set(_embed "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/embed_menu_skin.py")
  file(GLOB_RECURSE _files CONFIGURE_DEPENDS "${SKIN_DIR}/*")
  if(NOT "${SKIN_DIR}/menu.rml" IN_LIST _files)
    message(FATAL_ERROR "menu skin ${SKIN_NAME}: ${SKIN_DIR} has no menu.rml")
  endif()
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/menu_skin")
  add_custom_command(
    OUTPUT "${_out}/${SKIN_NAME}_menu_skin.cpp" "${_out}/${SKIN_NAME}_menu_skin.h"
    COMMAND "${Python3_EXECUTABLE}" "${_embed}" --name "${SKIN_NAME}" --dir "${SKIN_DIR}" --out "${_out}"
    DEPENDS ${_files} "${_embed}"
    COMMENT "Embedding the ${SKIN_NAME} menu"
    VERBATIM)
  target_sources(${target} PRIVATE "${_out}/${SKIN_NAME}_menu_skin.cpp" "${_out}/${SKIN_NAME}_menu_skin.h")
  target_include_directories(${target} PRIVATE "${_out}")
endfunction()
