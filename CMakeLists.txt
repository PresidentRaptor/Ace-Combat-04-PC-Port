cmake_minimum_required(VERSION 3.20)
project(ac4_pc_port C CXX)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(GEN_OPT "-O1")
set(CMAKE_C_FLAGS_RELEASE "-O2")
set(CMAKE_CXX_FLAGS_RELEASE "-O2")

option(PS2_DIAG "compile the entry histogram and the guest-store watch in" OFF)

set(PS2_EXE ac4)

find_package(Threads REQUIRED)

find_package(Vulkan REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL3 REQUIRED sdl3)

set(PS2_GENERATED_DIR "generated" CACHE STRING
    "recompiler output directory, relative to the source tree")
set(GEN_DIR "${CMAKE_SOURCE_DIR}/${PS2_GENERATED_DIR}")

file(GLOB GENERATED_SOURCES CONFIGURE_DEPENDS "${GEN_DIR}/ps2_code_*.c")
list(APPEND GENERATED_SOURCES
     "${GEN_DIR}/ps2_func_table.c"
     "${GEN_DIR}/ps2_image.c"
     "${GEN_DIR}/ps2_symbols.c")

if(NOT GENERATED_SOURCES)
  message(FATAL_ERROR
    "No generated sources. Run:\n"
    "  bash tools/build_ac4.sh path/to/SLUS_201.52")
endif()

set(RUNTIME_SOURCES
    runtime/src/ps2_core.c
    runtime/src/ps2_hostprof.c
    runtime/src/ps2_hw.c
    runtime/src/ps2_gfxq.c
    runtime/src/ps2_gs.c
    runtime/src/ps2_vu.c
    runtime/src/ps2_ipu.c
    runtime/src/ps2_kernel.c
    runtime/src/ps2_spu2.c
    runtime/src/ps2_memcard.c
    runtime/src/ps2_audio.c
    runtime/src/ps2_sif.c
    runtime/src/ps2_vfs.c
    runtime/src/ps2_hle_test.c
    runtime/src/ps2_hle_sif.c
    runtime/src/ps2_hle_cdvd.c
    runtime/src/ps2_hle_pad.c
    runtime/src/ps2_hle_iop.c
    runtime/src/ps2_hle_ac4.c
    runtime/src/ps2_video.c
    runtime/src/ps2_texpack.c
    runtime/src/ps2_state.c
    runtime/src/ps2_capture.c
    runtime/src/ps2_statecap.c
    runtime/src/ps2_settings.c
    runtime/src/ps2_mod.c
    runtime/src/ps2_hook.c
    runtime/src/ps2_modapi.c
    runtime/src/ps2_patch.c
    runtime/src/ps2_lua.c
    runtime/src/ps2_ui.cpp
    runtime/src/rn/rn_dump.c
    runtime/src/ps2_main.c)

set(LUA_DIR "${CMAKE_SOURCE_DIR}/third_party/lua")
file(GLOB LUA_SOURCES CONFIGURE_DEPENDS "${LUA_DIR}/*.c")
add_library(lua54 STATIC ${LUA_SOURCES})
target_include_directories(lua54 PUBLIC "${LUA_DIR}")
set_source_files_properties(${LUA_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
target_compile_options(lua54 PRIVATE -O2)

set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui")
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp)
set_source_files_properties(${IMGUI_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
list(APPEND RUNTIME_SOURCES ${IMGUI_SOURCES})

# VU1 microprograms compiled to C from the game image (tools/vurecomp); ps2_vu.c
# includes the result and interprets whatever it does not cover.  Without it
# every vertex is interpreted, which costs several ms a frame over land.
option(PS2_VU1_RECOMP "compile the game's VU1 microprograms" ON)
if(PS2_VU1_RECOMP)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(VU1_DIR "${CMAKE_BINARY_DIR}/vu1")
  file(MAKE_DIRECTORY "${VU1_DIR}")
  file(GLOB VURECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tools/vurecomp/*.py")
  add_custom_command(
    OUTPUT "${VU1_DIR}/ps2_vu1_progs.inc"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/vurecomp"
            --image "${GEN_DIR}/ps2_image.bin" -o "${VU1_DIR}/ps2_vu1_progs.inc"
    DEPENDS "${GEN_DIR}/ps2_image.bin" ${VURECOMP_SOURCES}
    COMMENT "vurecomp: VU1 microprograms")
  add_custom_target(vu1_progs DEPENDS "${VU1_DIR}/ps2_vu1_progs.inc")
  set_source_files_properties(runtime/src/ps2_vu.c PROPERTIES
    COMPILE_DEFINITIONS "PS2_VU1_RECOMP=1"
    OBJECT_DEPENDS "${VU1_DIR}/ps2_vu1_progs.inc")
endif()

add_executable(${PS2_EXE} ${RUNTIME_SOURCES} ${GENERATED_SOURCES})
target_include_directories(${PS2_EXE} PRIVATE runtime/include "${GEN_DIR}"
                                       ${IMGUI_DIR} ${IMGUI_DIR}/backends
                                       ${SDL3_INCLUDE_DIRS} ${Vulkan_INCLUDE_DIRS})
target_link_directories(${PS2_EXE} PRIVATE ${SDL3_LIBRARY_DIRS})
target_link_libraries(${PS2_EXE} PRIVATE Threads::Threads m
                                  ${SDL3_LIBRARIES} Vulkan::Vulkan lua54)
target_link_options(${PS2_EXE} PRIVATE -static-libstdc++ -static-libgcc)

option(PS2_HOOK_ENTRIES "patchable entry sleds in generated code, for mod hooks" ON)
set(GEN_COMPILE_OPTIONS "${GEN_OPT}")
if(PS2_HOOK_ENTRIES)
  list(APPEND GEN_COMPILE_OPTIONS "-fpatchable-function-entry=8")
endif()
set_source_files_properties(${GENERATED_SOURCES} PROPERTIES
                            COMPILE_OPTIONS "${GEN_COMPILE_OPTIONS}")

set(HOT_SOURCES runtime/src/ps2_vu.c runtime/src/ps2_gs.c runtime/src/ps2_hw.c)
set_source_files_properties(${HOT_SOURCES} PROPERTIES COMPILE_OPTIONS "-O3")

# Opt-in PGO for the shared runtime only. Generated guest code keeps its
# musttail/patchable-entry contract and the third-party sources are untouched.
set(PS2_PGO_MODE "off" CACHE STRING "Runtime PGO: off, generate, or use")
set_property(CACHE PS2_PGO_MODE PROPERTY STRINGS off generate use)
set(PS2_PGO_DIR "${CMAKE_BINARY_DIR}/pgo" CACHE PATH "Runtime profile directory")
if(NOT PS2_PGO_MODE MATCHES "^(off|generate|use)$")
  message(FATAL_ERROR "PS2_PGO_MODE must be off, generate, or use")
endif()
if(NOT PS2_PGO_MODE STREQUAL "off")
  if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "This PGO configuration requires GCC")
  endif()
  if(PS2_PGO_MODE STREQUAL "generate")
    file(MAKE_DIRECTORY "${PS2_PGO_DIR}")
    set(PGO_FLAGS "-fprofile-generate=${PS2_PGO_DIR}" -fprofile-update=atomic)
    # Both executables use shared runtime objects, but each has its own profile.
    target_link_options(${PS2_EXE} PRIVATE "-fprofile-generate=${PS2_PGO_DIR}")
  else()
    file(GLOB_RECURSE PGO_DATA "${PS2_PGO_DIR}/*.gcda")
    if(NOT PGO_DATA)
      message(FATAL_ERROR "No PGO data found; build generate mode and train first")
    endif()
    set(PGO_FLAGS "-fprofile-use=${PS2_PGO_DIR}" -Werror=missing-profile -Werror=coverage-mismatch)
  endif()
  foreach(SOURCE IN LISTS RUNTIME_SOURCES)
    if(SOURCE MATCHES "^runtime/")
      set_property(SOURCE "${SOURCE}" APPEND PROPERTY COMPILE_OPTIONS ${PGO_FLAGS})
    endif()
  endforeach()
endif()

if(PS2_DIAG)
  target_compile_definitions(${PS2_EXE} PRIVATE PS2_DIAG=1)
endif()
if(WIN32)
  enable_language(RC)
  set(AC4_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/runtime/ac4.ico")
  # Regenerate the resource script on an icon-only change, even if the path is unchanged.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AC4_APP_ICON}")
  file(SHA256 "${AC4_APP_ICON}" AC4_APP_ICON_SHA256)
  # Version resource for ac4.exe. Keep in step with the installer version
  # (docs/maintaining.md); antivirus heuristics distrust PEs without one.
  set(AC4_VERSION_NUMBERS "2,2,5,0")
  set(AC4_VERSION_TEXT "2.2.5-beta")
  configure_file(runtime/ac4.rc.in "${CMAKE_CURRENT_BINARY_DIR}/ac4.rc" @ONLY)
  target_sources(${PS2_EXE} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ac4.rc")
endif()

target_compile_options(${PS2_EXE} PRIVATE
    -fno-strict-aliasing
    -fwrapv
    -Wall -Wextra
    -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)

set(REPLAY_SOURCES ${RUNTIME_SOURCES})
list(REMOVE_ITEM REPLAY_SOURCES runtime/src/ps2_main.c
                                runtime/src/ps2_lua.c
                                runtime/src/ps2_modapi.c
                                runtime/src/ps2_mod.c
                                runtime/src/ps2_hook.c
                                runtime/src/ps2_patch.c)
list(APPEND REPLAY_SOURCES runtime/src/ps2_replay.c)

add_executable(gsreplay ${REPLAY_SOURCES})
if(PS2_PGO_MODE STREQUAL "generate")
  target_link_options(gsreplay PRIVATE "-fprofile-generate=${PS2_PGO_DIR}")
endif()
target_include_directories(gsreplay PRIVATE runtime/include "${GEN_DIR}"
                                            "${LUA_DIR}"
                                            ${IMGUI_DIR} ${IMGUI_DIR}/backends
                                            ${SDL3_INCLUDE_DIRS}
                                            ${Vulkan_INCLUDE_DIRS})
target_link_directories(gsreplay PRIVATE ${SDL3_LIBRARY_DIRS})
target_link_libraries(gsreplay PRIVATE Threads::Threads m
                                       ${SDL3_LIBRARIES} Vulkan::Vulkan)
target_link_options(gsreplay PRIVATE -static-libstdc++ -static-libgcc)
if(PS2_DIAG)
  target_compile_definitions(gsreplay PRIVATE PS2_DIAG=1)
endif()

target_compile_options(gsreplay PRIVATE
    -fno-strict-aliasing -fwrapv
    -Wall -Wextra
    -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)

find_program(GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin")
if(NOT GLSLC)
  message(FATAL_ERROR "glslc not found; it ships with the Vulkan SDK")
endif()

set(SHADER_OUT "${CMAKE_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${SHADER_OUT}")
set(SPV_FILES)
foreach(SH gs.vert gs.frag gs_zcopy.frag colclip.frag present.vert present.frag)
  add_custom_command(
    OUTPUT "${SHADER_OUT}/${SH}.spv"
    COMMAND "${GLSLC}" -O "${CMAKE_SOURCE_DIR}/runtime/shaders/${SH}"
            -o "${SHADER_OUT}/${SH}.spv"
    DEPENDS "${CMAKE_SOURCE_DIR}/runtime/shaders/${SH}"
    COMMENT "glslc ${SH}")
  list(APPEND SPV_FILES "${SHADER_OUT}/${SH}.spv")
endforeach()
add_custom_target(shaders ALL DEPENDS ${SPV_FILES})
add_dependencies(${PS2_EXE} shaders)
add_dependencies(gsreplay shaders)
if(PS2_VU1_RECOMP)
  add_dependencies(${PS2_EXE} vu1_progs)
  add_dependencies(gsreplay vu1_progs)
  target_include_directories(${PS2_EXE} PRIVATE "${VU1_DIR}")
  target_include_directories(gsreplay PRIVATE "${VU1_DIR}")
endif()

include(CheckCSourceCompiles)
set(CMAKE_REQUIRED_FLAGS "-std=c23")
check_c_source_compiles("
void g(void){}
void f(void){ [[gnu::musttail]] return g(); }
int main(void){ f(); return 0; }" HAVE_MUSTTAIL)
if(NOT HAVE_MUSTTAIL)
  message(WARNING
    "This compiler has no musttail attribute. Cross-function guest loops will "
    "consume stack. GCC 15+ or Clang 13+ is required for a correct build.")
endif()
