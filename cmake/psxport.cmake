# cmake/psxport.cmake — the PSX-generic native/dynarec framework as `psxport`.
#
# The library contains the game-agnostic PSX machine, native services, dynarec integration boundary,
# presentation owners, and vendored hardware backends. Title code and restricted game data remain in
# the consumer. Build-generated shader and identity headers belong to the consumer's build tree.

include("${CMAKE_CURRENT_LIST_DIR}/build_policy.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/psxport_presentation_dependencies.cmake")
psxport_configure_presentation_dependencies()

if(TARGET psxport)
  return()  # already built (idempotent include from both the root and the game cmake)
endif()
set(PSXPORT_CMAKE_INCLUDED ON)
get_filename_component(PSXPORT_ROOT ${CMAKE_CURRENT_LIST_DIR} DIRECTORY)  # <psxport> repo root
set(RT runtime/psx)
set(MED ${PSXPORT_ROOT}/vendor/beetle-psx/mednafen)

include("${PSXPORT_ROOT}/cmake/dependency_prefix.cmake")
include("${PSXPORT_ROOT}/cmake/menu_skin.cmake")
include("${PSXPORT_ROOT}/cmake/first_run_page.cmake")

# ---- RmlUi 6.3 (the overlay UI), static, Core + Debugger only --------------------------------
# vendor/rmlui is a submodule of upstream RmlUi pinned at the 6.3 release, the workspace's standard
# RmlUi version; nothing in it is modified.
set(BUILD_SHARED_LIBS OFF)
psxport_dependency_prefix(rmlui SOURCE "${PSXPORT_ROOT}/vendor/rmlui" PACKAGE RmlUi
  OPTIONS -DBUILD_SHARED_LIBS=OFF -DRMLUI_SAMPLES=OFF -DRMLUI_LUA_BINDINGS=OFF -DRMLUI_SVG_PLUGIN=OFF
          -DRMLUI_LOTTIE_PLUGIN=OFF -DRMLUI_FONT_ENGINE=freetype)

# msdfgen 1.13.1 (MIT): outline glyphs as distance fields for psx::present::OutlineText, its core and FreeType font
# import; vendor/msdfgen is the upstream release tag, unmodified.
psxport_dependency_prefix(msdfgen SOURCE "${PSXPORT_ROOT}/vendor/msdfgen" PACKAGE msdfgen
  OPTIONS -DBUILD_SHARED_LIBS=OFF -DMSDFGEN_USE_VCPKG=OFF -DMSDFGEN_USE_SKIA=OFF -DMSDFGEN_DISABLE_SVG=ON
          -DMSDFGEN_DISABLE_PNG=ON -DMSDFGEN_BUILD_STANDALONE=OFF -DMSDFGEN_INSTALL=ON)

# libchdr (CHD access for psx::cd::Disc), from the Beetle PSX submodule with its bundled codecs.
psxport_dependency_prefix(libchdr SOURCE "${PSXPORT_ROOT}/vendor/beetle-psx/deps/libchdr"
  PACKAGE libchdr RECIPE)

# ---- setup-ui (the first-run screen), over that RmlUi ---------------------------------------------
include("${PSXPORT_ROOT}/cmake/shared_dependency.cmake")
psxport_add_shared_dependency(setup-ui include/setup_ui/setup_ui.h)

# ---- generated SDL_GPU SPIR-V header ----------------------------------------------------------
# tools/gen_gpu_shaders.py compiles shaders_gpu/*.{vert,frag} (incl. the RmlUi overlay shaders) and
# embeds the SPIR-V into this consumer's build tree. Shared *.glsl includes are dependencies, not
# entry points. A source-tree output is incorrect: independent consumer builds would all register the
# same ignored file as their BYPRODUCT, so cleaning one build could delete another build's input.
include(${PSXPORT_ROOT}/cmake/gpu_shaders.cmake)

# <out> becomes the absolute paths of the sources <list> names, one a line from <root>, `#` before a note: the list a
# build.toml reads too, so both builds have the same sources.
function(psxport_read_sources out root list)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${root}/${list}")
  file(STRINGS "${root}/${list}" sources REGEX "^[^#]" ENCODING UTF-8)
  list(TRANSFORM sources REPLACE "[ \t]*#.*$" "")
  list(TRANSFORM sources PREPEND "${root}/")
  set(${out} "${sources}" PARENT_SCOPE)
endfunction()

# ---- framework source list (PSX-generic; no consumer title sources) ----------------------------
# All of runtime/psx/** + the vendored Beetle MDEC/SPU C backends + the RmlUi SDL backend.
psxport_read_sources(PSXPORT_FRAMEWORK_SRC "${PSXPORT_ROOT}" runtime/sources.txt)
list(APPEND PSXPORT_FRAMEWORK_SRC
  ${PSXPORT_ROOT}/runtime/psx/platform/$<IF:$<PLATFORM_ID:Windows>,watchdog_win32.cpp,watchdog_posix.cpp>
  ${PSXPORT_ROOT}/runtime/psx/debug/$<IF:$<PLATFORM_ID:Windows>,report_endpoint_win32.cpp,report_endpoint_posix.cpp>
  ${PSXPORT_ROOT}/vendor/beetle-psx/mednafen/psx/mdec.c
  ${PSXPORT_ROOT}/vendor/beetle-psx/mednafen/psx/spu.c
  # Beetle's state chunk codec; beetle_device_state.cpp defines the StateAction it calls.
  ${PSXPORT_ROOT}/vendor/beetle-psx/mednafen/state.c
  # libretro's strlcpy for state.c; glibc has one only from 2.38 and Windows none.
  ${PSXPORT_ROOT}/vendor/beetle-psx/libretro-common/compat/compat_strl.c
  ${PSXPORT_ROOT}/vendor/rmlui/Backends/RmlUi_Platform_SDL.cpp)

add_library(psxport STATIC ${PSXPORT_FRAMEWORK_SRC})
psxport_add_gpu_shaders(${PSXPORT_ROOT} psxport)

# C++17 for the framework (mednafen backends), overriding the project-wide C++20.
set_target_properties(psxport PROPERTIES
  CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

# Framework include dirs. The shader module separately attaches its exact build-owned include
# directory to psxport; it may differ from ${CMAKE_BINARY_DIR} when a consumer uses add_subdirectory.
target_include_directories(psxport PUBLIC
  ${PSXPORT_ROOT}/${RT} ${PSXPORT_ROOT}/runtime/cpu ${PSXPORT_ROOT}/runtime/ui
  # The subsystem directories of runtime/psx are ALL exported here, so every framework header and
  # every consumer's `#include "x.h"` resolves by basename after the step-2 split. One flat
  # directory with 320 files hid the boundaries; these lines make the boundaries the include path's
  # own statement of them.
  ${PSXPORT_ROOT}/${RT}/core
  ${PSXPORT_ROOT}/${RT}/cpu
  ${PSXPORT_ROOT}/${RT}/frame
  ${PSXPORT_ROOT}/${RT}/present
  ${PSXPORT_ROOT}/${RT}/input
  ${PSXPORT_ROOT}/${RT}/cd
  ${PSXPORT_ROOT}/${RT}/audio
  ${PSXPORT_ROOT}/${RT}/movie
  ${PSXPORT_ROOT}/${RT}/debug
  ${PSXPORT_ROOT}/${RT}/config
  ${PSXPORT_ROOT}/${RT}/hle
  ${PSXPORT_ROOT}/${RT}/platform
  ${PSXPORT_ROOT}/${RT}/game
  ${PSXPORT_ROOT}/${RT}/catalog
  ${PSXPORT_ROOT}/${RT}/mods
  # Public: titles call the GPU device, its ports and the ordering-table walk.
  ${PSXPORT_ROOT}/${RT}/gpu
  ${PSXPORT_ROOT}/${RT}/render
  # Public: a title's NativeStatePort includes machine_state.h.
  ${PSXPORT_ROOT}/${RT}/state
  ${MED} ${MED}/psx
  ${PSXPORT_ROOT}/vendor/beetle-psx/libretro-common/include ${PSXPORT_ROOT}/vendor/beetle-psx)
# Third-party headers: their own diagnostics are not ours.
target_include_directories(psxport SYSTEM PUBLIC ${PSXPORT_ROOT}/vendor/rmlui/Backends)
# NO game include dirs: the framework #includes no game/ header.

# Framework internals no title includes; framework tools link psxport_internal for them.
add_library(psxport_internal INTERFACE)
set(PSXPORT_INTERNAL_INCLUDES
  ${PSXPORT_ROOT}/${RT}/boot ${PSXPORT_ROOT}/${RT}/host
  ${PSXPORT_ROOT}/runtime/cpu/recompiler)
target_include_directories(psxport_internal INTERFACE ${PSXPORT_INTERNAL_INCLUDES})
target_include_directories(psxport PRIVATE ${PSXPORT_INTERNAL_INCLUDES})

target_compile_definitions(psxport PUBLIC
  PSXPORT_SDL _XOPEN_SOURCE=700 RMLUI_STATIC_LIB RMLUI_SDL_VERSION_MAJOR=3)
if(APPLE)
  # _XOPEN_SOURCE hides Darwin's BSD extensions (strlcpy), which libretro-common expects there.
  target_compile_definitions(psxport PUBLIC _DARWIN_C_SOURCE)
endif()

target_compile_options(psxport PRIVATE -w)

# WHICH CALL SITES MOVE THE BYTES (runtime/psx/debug/memcensus.cpp). --wrap is a LINK-time rewrite, and
# it must be on the final executable's link rather than this static library's, so it is INTERFACE:
# every consumer (the game exe) inherits it and every first-party memcpy/memmove call
# routes through __wrap_*. Always linked, never always counting — the wrapper is one relaxed load and
# a not-taken branch unless PSXPORT_MEMCENSUS=1, so an ordinary run is unaffected.
#
# ON by default because an instrument nobody can switch on without recompiling is an instrument
# nobody uses; set PSXPORT_WRAP_MEMCPY=OFF to link without it and prove the wrapper itself costs
# nothing (an A/B this option exists to make possible).
# Apple's linker has no --wrap.
if(APPLE)
  set(_psxport_wrap_default OFF)
else()
  set(_psxport_wrap_default ON)
endif()
option(PSXPORT_WRAP_MEMCPY "Route first-party memcpy/memmove through the call-site census" ${_psxport_wrap_default})
if(PSXPORT_WRAP_MEMCPY)
  target_compile_definitions(psxport PRIVATE PSXPORT_WRAP_MEMCPY=1)
  # --undefined pulls memcensus.o from the archive even when only a later library (zstd) calls memcpy.
  target_link_options(psxport INTERFACE -Wl,--wrap=memcpy -Wl,--wrap=memmove
    -Wl,--undefined=__wrap_memcpy -Wl,--undefined=__wrap_memmove)
endif()

# Link deps PUBLIC/INTERFACE so any consumer (the game exe, the smoke) inherits them.
# lucent — logging + configuration (https://github.com/SomeoneIsWorking/lucent), the vendor/lucent
# submodule. It reads the public PSXPORT_DEBUG and PSXPORT_LOG_FILE names, baked in at build time so
# the first log line of the process already honours them.
set(_psxport_lucent_options -DLUCENT_CHANNEL_ENV=PSXPORT_DEBUG -DLUCENT_LOG_FILE_ENV=PSXPORT_LOG_FILE)
if(ANDROID)
  list(APPEND _psxport_lucent_options -DLUCENT_FORMAT_BACKEND=fmt "-Dfmt_DIR=${fmt_DIR}")
endif()
if(PSXPORT_UPDATE_VERSION AND WIN32)
  list(APPEND _psxport_lucent_options -DLUCENT_BUILD_ZIP=ON "-DZLIB_LIBRARY=${ZLIB_LIBRARY}") # it unpacks a Windows package
endif()
psxport_dependency_prefix(lucent SOURCE "${PSXPORT_ROOT}/vendor/lucent" PACKAGE lucent RECIPE
  OPTIONS ${_psxport_lucent_options})
# touch-ui (the on-screen pad) composes Lucent's touch router, so it is added once lucent::lucent exists.
psxport_add_shared_dependency(touch-ui include/touch_ui/touch_ui.h)
# bug-report's form edits a lucent::bug_report::Draft, so it is added once lucent::lucent exists too.
psxport_add_shared_dependency(bug-report include/bug_report/form.h)

include("${PSXPORT_ROOT}/cmake/product_updates.cmake")

target_link_libraries(psxport PUBLIC
  lucent::lucent
  RmlUi::Debugger RmlUi::Core bug_report::bug_report chdr::chdr-static
  psxport_presentation_dependencies
  Threads::Threads m)
# The first-run screen is the host's own; titles never include it.
target_link_libraries(psxport PRIVATE setup_ui::setup_ui touch_ui::touch_ui)
target_link_libraries(psxport PRIVATE msdfgen::msdfgen-core msdfgen::msdfgen-ext)
# The bug report's motion clip is an animated PNG.
find_package(ZLIB REQUIRED)
target_link_libraries(psxport PRIVATE ZLIB::ZLIB)

# MEDNAFEN_VERSION_NUMERIC is written into the save-state stream header by the fork's MDFNSS_SaveSM,
# and Upstream's Makefile generates it into a settings header psxport does not build. It is never
# COMPARED on the way back in — MDFNSS_LoadSM checks the 16-byte magic and nothing else, because the
# per-field size checks inside each chunk are what actually version a state. So this supplies the
# symbol at the value the fork's own reader ignores, rather than forking a header to change it.
set_source_files_properties(
  ${PSXPORT_ROOT}/vendor/beetle-psx/mednafen/state.c
  PROPERTIES COMPILE_DEFINITIONS "MEDNAFEN_VERSION_NUMERIC=0;_DEFAULT_SOURCE")

# ---- the product executable --------------------------------------------------------------------
# psxport_add_product(<target> CATALOG <factory> HEADER <header> [SOURCES <file>...] [LIBRARIES <lib>...])
# One executable whose main is runtime/psx/host/product_main.cpp. <factory> is the title's
# `std::unique_ptr<psx::host::TitleCatalog>()` function, declared in <header>.
function(psxport_add_product target)
  cmake_parse_arguments(PARSE_ARGV 1 PRODUCT "" "CATALOG;HEADER" "SOURCES;LIBRARIES")
  if(NOT PRODUCT_CATALOG OR NOT PRODUCT_HEADER OR PRODUCT_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR
      "psxport_add_product(${target} CATALOG <factory> HEADER <header> [SOURCES ...] [LIBRARIES ...])")
  endif()
  set(product_main "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime/psx/host/product_main.cpp")
  set(product_entry "${CMAKE_CURRENT_BINARY_DIR}/${target}_product_entry.cpp")
  add_custom_target(${target}_product_entry ALL
    COMMAND ${CMAKE_COMMAND} "-DPSXPORT_ROOT=${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." "-DAPP_ROOT=${CMAKE_SOURCE_DIR}"
            "-DTEMPLATE=${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime/psx/host/product_entry.cpp.in"
            "-DCATALOG=${PRODUCT_CATALOG}" "-DCATALOG_HEADER=${PRODUCT_HEADER}" "-DOUT=${product_entry}"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/build_id.cmake"
    BYPRODUCTS "${product_entry}"
    COMMENT "psxport: ${target}'s catalog and build identity"
    VERBATIM)
  if(ANDROID)
    # SDL's Activity loads libmain.so and calls its SDL_main.
    add_library(${target} SHARED "${product_main}" "${product_entry}" ${PRODUCT_SOURCES})
    set_target_properties(${target} PROPERTIES OUTPUT_NAME main LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  else()
    add_executable(${target} "${product_main}" "${product_entry}" ${PRODUCT_SOURCES})
  endif()
  # The framework's own main sees the host internals; the title's sources do not.
  set_source_files_properties("${product_main}" TARGET_DIRECTORY ${target} PROPERTIES
    INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:psxport_internal,INTERFACE_INCLUDE_DIRECTORIES>")
  add_dependencies(${target} ${target}_product_entry)
  target_link_libraries(${target} PRIVATE psxport ${PRODUCT_LIBRARIES})
  psxport_add_updates(${target})
  # <build>/bin/<target> is where the launcher, desktop shortcut and AppImage packager find the product;
  # exported symbols name the watchdog's backtrace frames.
  set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ENABLE_EXPORTS ON)
  # The executable's manifest (UTF-8 file names) and its icon in Explorer and the taskbar
  # (tools/port/consumer_build.py --platform windows).
  if(WIN32)
    set(resources "")
    set(windows_manifest "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/windows.manifest")
    if(MSVC)
      target_sources(${target} PRIVATE "${windows_manifest}")
    else()
      # CREATEPROCESS_MANIFEST_RESOURCE_ID, RT_MANIFEST
      set(resources "1 24 \"${windows_manifest}\"\n")
    endif()
    if(PSXPORT_PRODUCT_ICON)
      file(TO_CMAKE_PATH "${PSXPORT_PRODUCT_ICON}" icon_path)
      string(APPEND resources "1 ICON \"${icon_path}\"\n")
    endif()
    if(resources)
      set(resource_script "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
      file(CONFIGURE OUTPUT "${resource_script}" CONTENT "${resources}")
      target_sources(${target} PRIVATE "${resource_script}")
    endif()
  endif()
endfunction()
