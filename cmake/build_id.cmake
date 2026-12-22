# cmake/build_id.cmake — write a product's product_entry.cpp: its catalog and the build's identity. Run with
# `cmake -P` by a target that is part of ALL, so the identity is that of every build, not of the last configure.
#
# Both repositories are described, since game code decides as much as framework code. An identity that cannot be
# read is UNKNOWN(<reason>), never something that looks like one.
#
# Inputs (all required, all -D on the `cmake -P` command line):
#   PSXPORT_ROOT  the framework repo root
#   APP_ROOT      the consuming project's root (CMAKE_SOURCE_DIR)
#   TEMPLATE      runtime/psx/host/product_entry.cpp.in
#   CATALOG, CATALOG_HEADER   the title's catalog factory and the header that declares it
#   OUT           the source to write

foreach(_req PSXPORT_ROOT APP_ROOT TEMPLATE CATALOG CATALOG_HEADER OUT)
  if(NOT DEFINED ${_req})
    message(FATAL_ERROR "build_id.cmake: -D${_req} is required. Refusing to guess it.")
  endif()
endforeach()

find_package(Git QUIET)

# Describe one repo, or say WHY it could not be described. Never returns something id-shaped on failure.
function(psxport_describe dir out_var)
  if(NOT Git_FOUND)
    set(${out_var} "UNKNOWN(no-git-executable)" PARENT_SCOPE)
    return()
  endif()
  if(NOT IS_DIRECTORY "${dir}")
    set(${out_var} "UNKNOWN(no-such-dir)" PARENT_SCOPE)
    return()
  endif()
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" describe --always --dirty
    WORKING_DIRECTORY "${dir}"
    OUTPUT_VARIABLE _desc
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_VARIABLE _err
    RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0 OR _desc STREQUAL "")
    # Most common real cause: the path is not inside a git work tree (a tarball export, a vendored copy
    # with no .git). Named rather than collapsed into a generic failure.
    set(${out_var} "UNKNOWN(git-describe-rc=${_rc})" PARENT_SCOPE)
    return()
  endif()
  set(${out_var} "${_desc}" PARENT_SCOPE)
endfunction()

psxport_describe("${PSXPORT_ROOT}" BUILD_FRAMEWORK)
psxport_describe("${APP_ROOT}" BUILD_APP)
# Written only when it changes, so an unchanged identity recompiles nothing.
configure_file("${TEMPLATE}" "${OUT}" @ONLY)
