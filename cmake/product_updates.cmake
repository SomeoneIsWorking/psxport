# A release package's updater (plan 0273), over the shared self-update module. tools/port/consumer_build.py
# --release-version gives the PSXPORT_UPDATE_* values for a title that declares updates and removes them from the cache
# for any other build, which then holds no updater at all.
if(PSXPORT_UPDATE_VERSION)
  # The pinned commit, never a sibling checkout: this code decides what an installed release accepts.
  if(NOT EXISTS "${PSXPORT_ROOT}/vendor/self-update/CMakeLists.txt")
    message(FATAL_ERROR "psxport: vendor/self-update is missing; run\n"
                        "  git -C ${PSXPORT_ROOT} submodule update --init vendor/self-update")
  endif()
  add_subdirectory("${PSXPORT_ROOT}/vendor/self-update" "${CMAKE_BINARY_DIR}/self_update_build" EXCLUDE_FROM_ALL)
endif()

function(psxport_add_updates target)
  if(NOT PSXPORT_UPDATE_VERSION)
    return()
  endif()
  foreach(value IN ITEMS PRODUCT REPOSITORY ASSET KEYS)
    if(NOT PSXPORT_UPDATE_${value})
      message(FATAL_ERROR "psxport: PSXPORT_UPDATE_VERSION without PSXPORT_UPDATE_${value}; "
                          "configure through tools/port/consumer_build.py --release-version")
    endif()
  endforeach()
  set(host "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime/psx/host")
  set(identity "${CMAKE_CURRENT_BINARY_DIR}/${target}_update_identity.cpp")
  configure_file("${host}/update_identity.cpp.in" "${identity}" @ONLY)
  target_sources(${target} PRIVATE "${host}/self_updater.cpp" "${identity}")
  set_source_files_properties("${host}/self_updater.cpp" "${identity}" TARGET_DIRECTORY ${target} PROPERTIES
    INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:psxport_internal,INTERFACE_INCLUDE_DIRECTORIES>")
  target_compile_definitions(${target} PRIVATE PSXPORT_UPDATES=1)
  target_compile_features(${target} PRIVATE cxx_std_20)
  target_link_libraries(${target} PRIVATE self_update::self_update)
endfunction()
