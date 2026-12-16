cmake_minimum_required(VERSION 3.20)
project(caelum C CXX)

# Native PC runtime for the PSO Episode III static recompilation.
#
# The game code is DolRecomp's split C output (func_XXXXXXXX operating on a
# CPUState memory model); this project links that output with DolRecomp's CPU
# runtime and a small host layer (ppc_host_call + MMIO hooks) that will hand the
# vendor band to Aurora.
#
#   DOLRECOMP_DIR  - path to the DolRecomp checkout (default ../DolRecomp)
#   PSO_RECOMP_USE_AURORA - when ON, link aurora::* from AURORA_DIR

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)

set(DOLRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../DolRecomp" CACHE PATH "DolRecomp checkout")
# PSO_BUILD: which game build this exe is generated from (pso_ep3_ntsc_support_plan.md). PAL is the original
# build; NTSC / JPN use their own DolRecomp output (DolRecomp/pso_output_ntsc, pso_output_jpn) once it exists.
set(PSO_BUILD "PAL" CACHE STRING "Game build: PAL, NTSC or JPN")
set_property(CACHE PSO_BUILD PROPERTY STRINGS PAL NTSC JPN)
if(PSO_BUILD STREQUAL "PAL")
    set(PSO_BUILD_ID 1)
    set(PSO_EXE_NAME Caelum)   # the player executable's name (project name)
    set(GEN_DIR "${DOLRECOMP_DIR}/pso_output/generated")
elseif(PSO_BUILD STREQUAL "NTSC")
    set(PSO_BUILD_ID 2)
    set(PSO_EXE_NAME pso_recomp_ntsc)
    set(GEN_DIR "${DOLRECOMP_DIR}/pso_output_ntsc/generated")
elseif(PSO_BUILD STREQUAL "JPN")
    set(PSO_BUILD_ID 3)
    set(PSO_EXE_NAME pso_recomp_jpn)
    set(GEN_DIR "${DOLRECOMP_DIR}/pso_output_jpn/generated")
else()
    message(FATAL_ERROR "PSO_BUILD must be PAL, NTSC or JPN")
endif()
# PSO_GEN_DIR_OVERRIDE: compile from another generated tree - the builder's output for the player's disc
# (tools/caelum_builder.py <disc> <work dir> -> <work dir>/generated; builder plan step 2d / 4). Empty = the default.
set(PSO_GEN_DIR_OVERRIDE "" CACHE PATH "Generated C tree to compile instead of DolRecomp/pso_output (builder output)")
if(PSO_GEN_DIR_OVERRIDE)
    set(GEN_DIR "${PSO_GEN_DIR_OVERRIDE}")
endif()
# PSO_LEAVES_DIR_OVERRIDE: the machine-translated leaf ports (leaves_gen.c / .h / leaves_table.inc) from another folder -
# the builder regenerates them from the player's disc (tools/caelum_builder.py stage 5, builder plan step 3)
set(PSO_LEAVES_DIR_OVERRIDE "" CACHE PATH "Folder with leaves_gen.c / leaves_gen.h / leaves_table.inc (builder output)")
if(NOT EXISTS "${GEN_DIR}/generated.h")
    message(FATAL_ERROR "PSO_BUILD=${PSO_BUILD}: no DolRecomp output at ${GEN_DIR} (run DolRecomp on that build's PsoV3.dol first)")
endif()
option(PSO_RECOMP_USE_AURORA "Link the Aurora SDK compatibility layer" OFF)
# the catch-all switch for developer features; leave it OFF for public releases. Configure pso_gfx.dll the same way
# (tools/build_gfx.bat, gfx/CMakeLists.txt).
option(PSO_ENABLE_DEBUG "Compile in developer features: debug menu, Tab fast-forward, save states, switching ports off" OFF)
set(PSO_SAVESTATE_DIR "savestates" CACHE STRING "Where the player's F5 save states go (PSO_ENABLE_DEBUG builds; a relative path is under the working folder)")
set(AURORA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../aurora-source" CACHE PATH "Aurora checkout")

# the hand-written sources (runtime/, port/, core/) hold PAL addresses; for another build tools/region_port.py writes a
# translated copy to <build>_src/ and the exe is compiled from that copy
if(PSO_BUILD STREQUAL "PAL")
    set(PSO_SRC "${CMAKE_CURRENT_SOURCE_DIR}")
else()
    string(TOLOWER "${PSO_BUILD}" PSO_BUILD_LC)
    set(PSO_SRC "${CMAKE_CURRENT_SOURCE_DIR}/${PSO_BUILD_LC}_src")
    if(NOT EXISTS "${PSO_SRC}/runtime/host.c")
        message(FATAL_ERROR "PSO_BUILD=${PSO_BUILD}: run  python tools/region_port.py --to ${PSO_BUILD_LC}  first (no ${PSO_SRC})")
    endif()
endif()

set(PSO_LEAVES_DIR "${PSO_SRC}/port/generated")
if(PSO_LEAVES_DIR_OVERRIDE)
    set(PSO_LEAVES_DIR "${PSO_LEAVES_DIR_OVERRIDE}")
endif()
file(GLOB GEN_CHUNKS "${GEN_DIR}/chunks/*.c")
list(LENGTH GEN_CHUNKS GEN_CHUNK_COUNT)
message(STATUS "caelum: ${GEN_CHUNK_COUNT} generated chunks from ${GEN_DIR}")

# Without debug the readable ports always run, so the PAL build leaves out the recompiled bodies they replace.
# (other game builds keep them: ports blocked for that build still need their originals)
if(NOT PSO_ENABLE_DEBUG AND PSO_BUILD STREQUAL "PAL")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(PSO_STRIP_DIR "${CMAKE_CURRENT_BINARY_DIR}/stripped_chunks")
    set(PSO_STRIP_STAMP "${PSO_STRIP_DIR}/stripped.txt")
    set(PSO_STRIPPED_CHUNKS "")
    foreach(chunk ${GEN_CHUNKS})
        get_filename_component(chunk_name "${chunk}" NAME)
        list(APPEND PSO_STRIPPED_CHUNKS "${PSO_STRIP_DIR}/${chunk_name}")
    endforeach()
    # strip_ported.py works out what to strip from our sources + the PAL DOL; without the DOL (a fresh clone) it
    # uses the shipped spec layout_maps/strip_spec.json (numbers only, written by strip_ported.py --write-spec)
    set(PSO_PAL_DOL "${CMAKE_CURRENT_SOURCE_DIR}/../pso_ep3_extracted/PsoV3.dol" CACHE FILEPATH
        "PAL PsoV3.dol for tools/strip_ported.py (missing = use layout_maps/strip_spec.json)")
    if(EXISTS "${PSO_PAL_DOL}")
        set(PSO_STRIP_ARGS --dol "${PSO_PAL_DOL}")
    else()
        set(PSO_STRIP_ARGS --spec "${CMAKE_CURRENT_SOURCE_DIR}/layout_maps/strip_spec.json")
        message(STATUS "caelum: no PAL DOL at PSO_PAL_DOL - stripping with layout_maps/strip_spec.json")
    endif()
    add_custom_command(OUTPUT "${PSO_STRIP_STAMP}"
        BYPRODUCTS ${PSO_STRIPPED_CHUNKS}
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/strip_ported.py" ${PSO_STRIP_ARGS}
                "${GEN_DIR}/chunks" "${PSO_STRIP_DIR}" "${PSO_STRIP_STAMP}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/strip_ported.py" "${PSO_SRC}/port/port.c"
                "${PSO_SRC}/port/generated/ports_table.inc" "${PSO_LEAVES_DIR}/leaves_table.inc" ${GEN_CHUNKS}
        VERBATIM)
    add_custom_target(pso_strip_ported DEPENDS "${PSO_STRIP_STAMP}")
    set(GEN_CHUNKS ${PSO_STRIPPED_CHUNKS})
endif()

# hand-written cluster ports (tools/portmerge.py merges their .rows into generated/ports_table.inc / generated/ports_protos.h)
# one directory per category (port/README.md); every .c in them is a port file. port/draft and port/_split_done are not built.
file(GLOB PSO_READABLE_PORTS CONFIGURE_DEPENDS
    ${PSO_SRC}/port/rules/*.c
    ${PSO_SRC}/port/ai/*.c
    ${PSO_SRC}/port/render/*.c
    ${PSO_SRC}/port/quest/*.c
    ${PSO_SRC}/port/ui/*.c
    ${PSO_SRC}/port/sys/*.c
    ${PSO_SRC}/port/net/*.c
    ${PSO_SRC}/port/battle/*.c)

# Builder step 4a (pso_ep3_builder_step4_plan.md): our own code - runtime, readable ports, core - is the static library
# caelum_core (shipped prebuilt in a release); the executable adds only the machine output: the generated chunks and the
# machine-translated leaf ports (made on the player's machine by tools/caelum_builder.py). pso_common carries the
# include paths / definitions / options both are compiled with, so the chunks compile exactly as before.
add_library(pso_common INTERFACE)
add_library(caelum_core STATIC
    ${PSO_SRC}/runtime/main.c
    ${PSO_SRC}/runtime/dol_image.c
    ${PSO_SRC}/runtime/canonical_data.c   # one PAL execution ABI, selected-disc data imports
    ${PSO_SRC}/runtime/canonical_card.c   # normalize selected-disc gameplay tables, preserve canonical mods
    ${PSO_SRC}/runtime/pso_source_profile.c # selected-disc capabilities; no regional game implementation
    ${PSO_SRC}/runtime/pso_build.c         # which game build (PAL / NTSC-U / NTSC-J) the exe, a disc and a DOL belong to
    ${PSO_SRC}/runtime/launcher_boot.c    # player start-up: disc dialog, launcher window (pso_gfx.dll), caelum.ini
    ${PSO_SRC}/runtime/launcher_os.c      # launcher_boot.c operating-system calls (Windows / Linux)
    ${PSO_SRC}/runtime/pso_disc_identify.c # which disc image is this (builder step 1): header, PsoV3.dol, reasons
    ${PSO_SRC}/runtime/disc_cli.c          # --identify / --extract-dol (shared with the launcher exe)
    ${PSO_SRC}/runtime/host.c
    ${PSO_SRC}/runtime/host_card.c         # opt-in host memory card (PSO_HOST_CARD)
    ${PSO_SRC}/runtime/host_gfx.c          # opt-in live renderer (PSO_GFX=<pso_gfx.dll>, caelum/gfx)
    ${PSO_SRC}/port/port.c                 # PSO_PORT=1: readable replacements of recompiled functions (the core swap)
    ${PSO_READABLE_PORTS}           # port/<category>/*.c
    ${PSO_SRC}/runtime/host_shadow.c       # PSO_SHADOW=1: the readable core checked against the running game
    ${PSO_SRC}/runtime/host_movie.c        # host movie player: pl_mpeg video + the ADX sound track (needs PSO_GFX)
    ${PSO_SRC}/runtime/host_audio.c        # host sound: ADX streams + MusyX effects (PSO_AUDIO, on with PSO_GFX)
    ${PSO_SRC}/runtime/game_symbols.c      # generated by tools/symmap.py
    "${DOLRECOMP_DIR}/src/core/cpu.c")
target_link_libraries(caelum_core PRIVATE pso_common)
add_executable(caelum_game
    ${PSO_LEAVES_DIR}/leaves_gen.c                   # generated register-exact leaf ports (tools/leafgen.py)
    ${GEN_CHUNKS})
target_link_libraries(caelum_game PRIVATE pso_common "$<LINK_LIBRARY:WHOLE_ARCHIVE,caelum_core>")

if(TARGET pso_strip_ported)
    add_dependencies(caelum_game pso_strip_ported)
endif()

# runtime/fast_chain.h: the hooked addresses no host hook can match, which skip the hook chain (tools/gen_fast_chain.py,
# pso_ep3_perf_profile.md rank 2). Regenerated whenever a scanned source changes, so a new hook literal is never skipped.
if(PSO_BUILD STREQUAL "PAL")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    file(GLOB PSO_CHAIN_SOURCES CONFIGURE_DEPENDS
        ${PSO_SRC}/runtime/*.c ${PSO_SRC}/runtime/*.h ${PSO_SRC}/runtime/*.inc ${PSO_SRC}/port/*.inc ${PSO_SRC}/port/net/*.c)
    list(FILTER PSO_CHAIN_SOURCES EXCLUDE REGEX "fast_(chain|dispatch)\\.h$")
    # runtime/fast_dispatch.h: every address a host hook or port can match (tools/gen_fast_dispatch.py), kept current
    file(GLOB_RECURSE PSO_DISPATCH_SOURCES CONFIGURE_DEPENDS
        ${PSO_SRC}/runtime/host*.c ${PSO_SRC}/runtime/*.h ${PSO_SRC}/port/*.c ${PSO_SRC}/port/*.inc ${PSO_SRC}/port/*.rows)
    list(FILTER PSO_DISPATCH_SOURCES EXCLUDE REGEX "fast_(chain|dispatch)\\.h$|/port/(draft|_split_done)/")
    add_custom_command(OUTPUT "${PSO_SRC}/runtime/fast_dispatch.h"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_fast_dispatch.py" --gen "${GEN_DIR}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_fast_dispatch.py" "${GEN_DIR}/generated.h" ${PSO_DISPATCH_SOURCES}
        COMMENT "fast_dispatch.h: hook and port addresses")
    target_sources(caelum_core PRIVATE "${PSO_SRC}/runtime/fast_dispatch.h")
    add_custom_command(OUTPUT "${PSO_SRC}/runtime/fast_chain.h"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_fast_chain.py"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_fast_chain.py" ${PSO_CHAIN_SOURCES} "${PSO_SRC}/port/ui/pc_prompts.c"
                "${PSO_SRC}/runtime/fast_dispatch.h"
        COMMENT "fast_chain.h: port-only hooked addresses")
    target_sources(caelum_core PRIVATE "${PSO_SRC}/runtime/fast_chain.h")
endif()

target_include_directories(pso_common INTERFACE
    "${PSO_LEAVES_DIR}"                  # first: leaves_gen.h / leaves_table.inc (default port/generated)
    "${DOLRECOMP_DIR}/src"
    "${GEN_DIR}"
    "${PSO_SRC}/runtime"
    "${PSO_SRC}/port"
    "${PSO_SRC}/port/generated")

# (pso_build.h defaults to PAL, so the PAL flags stay unchanged and the chunks are not rebuilt when this file changes)
if(NOT PSO_BUILD_ID EQUAL 1)
    target_compile_definitions(pso_common INTERFACE PSO_THIS_BUILD=${PSO_BUILD_ID} PSO_PORT_BLOCKLIST=1)
endif()
set_target_properties(caelum_game PROPERTIES OUTPUT_NAME ${PSO_EXE_NAME})
if(WIN32)
    # icon + version info; windres runs on its own (the target's include paths contain spaces, which
    # windres passes to its preprocessor unquoted)
    if(CMAKE_RC_COMPILER)   # a cross toolchain file names its windres (tools/windows_mingw.cmake)
        set(PSO_WINDRES "${CMAKE_RC_COMPILER}")
    else()
        find_program(PSO_WINDRES NAMES windres REQUIRED)
    endif()
    # icon, version info (res/caelum_version.h) and manifest. Two objects from one caelum.rc: caelum_res.o for the game
    # exe (a release ships it to the builder, which links CaelumGame.exe) and caelum_launcher_res.o for Caelum.exe, so
    # each exe's OriginalFilename / description match its own file
    set(PSO_RES_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/res/caelum.rc" "${CMAKE_CURRENT_SOURCE_DIR}/res/caelum.ico"
        "${CMAKE_CURRENT_SOURCE_DIR}/res/caelum_version.h" "${CMAKE_CURRENT_SOURCE_DIR}/res/caelum.manifest")
    set(PSO_RES_OBJ "${CMAKE_CURRENT_BINARY_DIR}/caelum_res.o")
    add_custom_command(OUTPUT "${PSO_RES_OBJ}"
        COMMAND "${PSO_WINDRES}" -O coff -i caelum.rc -o "${PSO_RES_OBJ}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/res"
        DEPENDS ${PSO_RES_DEPS}
        VERBATIM)
    set(PSO_LAUNCHER_RES_OBJ "${CMAKE_CURRENT_BINARY_DIR}/caelum_launcher_res.o")
    add_custom_command(OUTPUT "${PSO_LAUNCHER_RES_OBJ}"
        COMMAND "${PSO_WINDRES}" -O coff -DCAELUM_LAUNCHER_RES -i caelum.rc -o "${PSO_LAUNCHER_RES_OBJ}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/res"
        DEPENDS ${PSO_RES_DEPS}
        VERBATIM)
    target_sources(caelum_game PRIVATE "${PSO_RES_OBJ}")
endif()

# The player launcher exe (pso_ep3_launcher_builder_plan.md): no game code - the RmlUi launcher of pso_gfx.dll, the disc
# checks the builder needs, and Play starting CaelumGame.exe (the exe the builder made). A release ships it as Caelum.exe.
add_executable(caelum_launcher
    ${PSO_SRC}/runtime/launcher_main.c
    ${PSO_SRC}/runtime/launcher_boot.c
    ${PSO_SRC}/runtime/launcher_os.c
    ${PSO_SRC}/runtime/disc_cli.c
    ${PSO_SRC}/runtime/pso_build.c
    ${PSO_SRC}/runtime/pso_disc_identify.c)
target_compile_definitions(caelum_launcher PRIVATE CAELUM_LAUNCHER=1)
target_include_directories(caelum_launcher PRIVATE "${PSO_SRC}/runtime" "${PSO_SRC}/port" "${DOLRECOMP_DIR}/src")
set_target_properties(caelum_launcher PROPERTIES OUTPUT_NAME CaelumLauncher)
if(WIN32)
    target_link_libraries(caelum_launcher PRIVATE comdlg32 shell32)
    target_sources(caelum_launcher PRIVATE "${PSO_LAUNCHER_RES_OBJ}")
    # no symbol table / debug sections in the shipped launcher: an unstripped MinGW exe carries them as an "overlay"
    # and odd section names, which antivirus heuristics read as packing (Evo-gen false positives, 2026-12-05)
    if(NOT MSVC)
        target_link_options(caelum_launcher PRIVATE -s)
    endif()
endif()

if(WIN32)
    target_link_libraries(caelum_game PRIVATE winmm comdlg32 ws2_32 shell32)   # ws2_32: port/net sockets   # host_gfx.c frame pacing: timeBeginPeriod
else()
    # Linux / POSIX: runtime/host_posix.h maps the few Windows C runtime names the shared code uses (strcasecmp,
    # fseeko, a recursive CRITICAL_SECTION, atomics). The generated chunks are compiled with -w, which would also hide
    # a missing declaration in our own code, so that one warning stays an error for the hand-written sources.
    foreach(pso_tgt caelum_core caelum_launcher)
        target_compile_options(${pso_tgt} PRIVATE
            "SHELL:-include ${PSO_SRC}/runtime/host_posix.h"
            "SHELL:-include ${PSO_SRC}/runtime/glibc_pin.h"   # the release builder links with a newer glibc sysroot
            "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/core/glibc_pin_core.h" # glibc 2.38+ headers: keep strtol & co. at their old versions
            $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>
            $<$<COMPILE_LANGUAGE:C>:-Werror=int-conversion>)
    endforeach()
    target_link_libraries(caelum_game PRIVATE m dl pthread)                    # dl: dlopen of pso_gfx.so
    target_link_libraries(caelum_launcher PRIVATE dl pthread)
    # One simulation on every CPU (pso_ep3_linux_arm64_plan.md R1/R4): never fuse a*b+c into one FMA (GCC does on
    # aarch64 by default; x86-64 has no FMA in its baseline, so these change nothing there) and plain char signed
    # as on x86. tools/caelum_compile.py passes the same flags to the builder's compile.
    target_compile_options(pso_common INTERFACE $<$<COMPILE_LANGUAGE:C,CXX>:-ffp-contract=off -fsigned-char>)
    target_compile_options(caelum_launcher PRIVATE -ffp-contract=off -fsigned-char)
endif()

# Developer aid (pso_ep3_linux_arm64_plan.md Phase A): sanitizer flags for our own runtime code only, e.g.
# -DPSO_CORE_SANITIZE=thread. The generated chunks stay uninstrumented (single-threaded game code, and far too big).
set(PSO_CORE_SANITIZE "" CACHE STRING "-fsanitize= value for caelum_core only (thread, undefined, ...); empty = off")
if(PSO_CORE_SANITIZE)
    target_compile_options(caelum_core PRIVATE -fsanitize=${PSO_CORE_SANITIZE} -g -fno-omit-frame-pointer)
    target_link_options(caelum_game PRIVATE -fsanitize=${PSO_CORE_SANITIZE})
endif()

# -w: the generated code is machine output; warnings are meaningless there.
target_compile_options(pso_common INTERFACE $<$<COMPILE_LANGUAGE:C>:-w>)

# The readable core (hand-written, replacing recompiled subsystems). Its
# compile-time offset assertions and runtime self-test are independent of the
# huge generated chunks, so they build in a second.
add_executable(pso_core_selftest core/core_selftest.c)
target_include_directories(pso_core_selftest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
if(NOT WIN32)
    target_link_libraries(pso_core_selftest PRIVATE m)
endif()

# Cross-check CLI: stdin magnitude expressions -> "<value> <dice>" (used by
# tools/magcross.py against tools/rules.py).
add_executable(pso_mag_cli core/mag_eval_cli.c)
target_include_directories(pso_mag_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
if(NOT WIN32)
    target_link_libraries(pso_mag_cli PRIVATE m)
endif()

# PRS decompressor CLI (used by tools/prscross.py against tools/prs.py).
add_executable(pso_prs_cli core/prs_cli.c)
target_include_directories(pso_prs_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
if(NOT WIN32)
    target_link_libraries(caelum_game PRIVATE m)
endif()

# Target-resolver CLI (used by tools/targetcross.py against tools/rules.py).
add_executable(pso_target_cli core/target_cli.c)
target_include_directories(pso_target_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Effect-dispatcher CLI (used by tools/fxcross.py against tools/rules.py).
add_executable(pso_fx_cli core/fx_cli.c)
target_include_directories(pso_fx_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
if(NOT WIN32)
    target_link_libraries(pso_fx_cli PRIVATE m)
endif()

# Randomness CLI (used by tools/rngcross.py against tools/rules.py: CRand/Dice).
add_executable(pso_rng_cli core/rng_cli.c)
target_include_directories(pso_rng_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Assist-power CLI (used by tools/atkcross.py against tools/rules.py).
add_executable(pso_atk_cli core/atk_cli.c)
target_include_directories(pso_atk_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Incoming-power flush CLI (used by tools/flushcross.py against tools/rules.py).
add_executable(pso_flush_cli core/flush_cli.c)
target_include_directories(pso_flush_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Attack-simulation CLI (used by tools/simcross.py against tools/rules.py).
add_executable(pso_sim_cli core/sim_cli.c)
target_include_directories(pso_sim_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Attack-power CLI (used by tools/apcross.py against tools/rules.py).
add_executable(pso_ap_cli core/ap_cli.c)
target_include_directories(pso_ap_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Movement-flood CLI (used by tools/pfcross.py against tools/rules.py).
add_executable(pso_pf_cli core/pf_cli.c)
target_include_directories(pso_pf_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Movement-ability CLI (used by tools/abcross.py against tools/rules.py).
add_executable(pso_ab_cli core/ab_cli.c)
target_include_directories(pso_ab_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Move/step-cost CLI (used by tools/movecross.py against tools/rules.py).
add_executable(pso_move_cli core/move_cli.c)
target_include_directories(pso_move_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# V2 stream CLI (used by tools/v2cross.py against tools/psocrypt.py + lfg.py).
add_executable(pso_v2_cli core/v2_cli.c)
target_include_directories(pso_v2_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# LFG save-cipher CLI (used by tools/lfgcross.py against tools/lfg.py).
add_executable(pso_lfg_cli core/lfg_cli.c)
target_include_directories(pso_lfg_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Battle-outcome CLI (used by tools/battlecross.py against tools/rules.py).
add_executable(pso_battle_cli core/battle_cli.c)
target_include_directories(pso_battle_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Condition-DSL CLI (used by tools/condcross.py against tools/rules.py).
add_executable(pso_cond_cli core/cond_cli.c)
target_include_directories(pso_cond_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Unified-model attack CLI (used by tools/modelcross.py against tools/rules.py).
add_executable(pso_model_cli core/model_cli.c)
target_include_directories(pso_model_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Turn-step CLI (used by tools/turncross.py against tools/rules.py).
add_executable(pso_turn_cli core/turn_cli.c)
target_include_directories(pso_turn_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Turn-ability CLI (used by tools/abilitycross.py against tools/rules.py).
add_executable(pso_ability_cli core/ability_cli.c)
target_include_directories(pso_ability_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# AI-planner helper CLI (used by tools/aicross.py against tools/aiprm.py).
add_executable(pso_ai_cli core/ai_cli.c)
target_include_directories(pso_ai_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Save-state CLI (used by tools/snapcheck.py): the core's live-card/record/SC-HP/status rules
# checked against the live cards in REAL recomp battle states.
add_executable(pso_snap_cli core/snap_cli.c)
target_include_directories(pso_snap_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# Hit CLI (used by tools/cardlog.py): the core's damage modifiers + one-hit rule on hits the
# game logged (PSO_CARDLOG).
add_executable(pso_hit_cli core/hit_cli.c)
target_include_directories(pso_hit_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")

# developer features (outside the Aurora block: it applies to every tree). PSO_DEBUG_BUILD goes on the files that use
# it only, so that switching the option on does not recompile the generated chunks a second time.
if(PSO_ENABLE_DEBUG)
    target_compile_definitions(pso_common INTERFACE PSO_SAVESTATES=1 "PSO_SAVESTATE_DIR=\"${PSO_SAVESTATE_DIR}\"")
    set_property(SOURCE
        ${PSO_SRC}/runtime/main.c ${PSO_SRC}/runtime/launcher_boot.c ${PSO_SRC}/runtime/host.c
        ${PSO_SRC}/runtime/host_gfx.c ${PSO_SRC}/port/port.c
        APPEND PROPERTY COMPILE_DEFINITIONS PSO_DEBUG_BUILD=1)
endif()

if(PSO_RECOMP_USE_AURORA)
    set(AURORA_ENABLE_DVD ON CACHE BOOL "" FORCE)
    set(AURORA_ENABLE_CARD ON CACHE BOOL "" FORCE)
    add_subdirectory("${AURORA_DIR}" "${CMAKE_BINARY_DIR}/aurora" EXCLUDE_FROM_ALL)
    target_compile_definitions(pso_common INTERFACE PSO_RECOMP_USE_AURORA=1)
    target_link_libraries(caelum_game PRIVATE aurora::main aurora::core aurora::os aurora::gx
        aurora::vi aurora::pad aurora::mtx aurora::dvd aurora::card)
endif()
