# caelum/gfx (rendering bring-up, 2026-09-30): targets built INSIDE the Aurora build tree
# (aurora-source/CMakeLists.txt AURORA_EXTRA_DIR hook), with MSVC - Aurora's Dawn/SDL3 packages
# are MSVC builds, so the gcc-built recomp reaches them through a DLL with a plain C interface.
#
#   cmake -S aurora-source -B caelum/build_aurora -G Ninja ... -DAURORA_EXTRA_DIR=<this dir>
#
#   gxreplay - plays a PSO_GXDUMP capture (host.c: <prefix>.fifo/.idx/.ram) in an Aurora window

# developer features (debug menu, Tab, F5, the ports option); set like the exe's option of the same name
option(PSO_ENABLE_DEBUG "Compile in developer features" OFF)
if(PSO_ENABLE_DEBUG)
    add_compile_definitions(PSO_DEBUG_BUILD=1)
endif()

add_executable(gxreplay gxreplay.c)
target_link_libraries(gxreplay PRIVATE aurora::core aurora::gx aurora::main aurora::vi)

# Voice chat libraries and engine (pso_ep3_caelum_voice_chat.md), before the targets that link them.
include(voice/voice_deps.cmake)

#   pso_gfx  - the recomp's renderer DLL (pso_gfx.h); host.c loads it with PSO_GFX=<dll path>
add_library(pso_gfx SHARED pso_gfx.c pso_launcher.cpp pso_i18n.cpp pso_overlay.cpp voice_panel.cpp builder_runner.cpp)
if (MINGW)
  # MinGW builds (Linux cross builds, tools/windows_mingw.cmake): the runtime loads pso_gfx.dll, not libpso_gfx.dll, and
  # the DLL carries its own GCC runtime so it needs no libstdc++-6.dll / libgcc_s_seh-1.dll / libwinpthread-1.dll
  set_target_properties(pso_gfx PROPERTIES PREFIX "")
  target_link_options(pso_gfx PRIVATE -static-libgcc -static-libstdc++ -Wl,-Bstatic,--whole-archive -lwinpthread
                      -Wl,--no-whole-archive,-Bdynamic)
endif ()

add_library(caelum_snapshots STATIC pso_snapshot_feedback.cpp)
target_link_libraries(caelum_snapshots PUBLIC aurora::core)
if(WIN32)
  target_link_libraries(caelum_snapshots PUBLIC user32 shell32)
endif()
target_link_libraries(pso_gfx PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)
# runtime DLLs next to pso_gfx.dll after every build (linked DLLs + Dawn's dynamically loaded DXC), so build_aurora/extra
# runs as it is from a fresh clone; tools/stage_release.py takes them from here
if(WIN32)
  include(FetchContent)
  FetchContent_GetProperties(dawn_prebuilt)
  file(GLOB PSO_DAWN_DLLS "${dawn_prebuilt_SOURCE_DIR}/bin/*.dll")
  add_custom_command(TARGET pso_gfx POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:pso_gfx> ${PSO_DAWN_DLLS} $<TARGET_FILE_DIR:pso_gfx>
    COMMAND_EXPAND_LISTS)
else()
  # Linux: pso_gfx.so (no "lib" prefix: the exe and launcher load it by the same name as on Windows) finds the shared
  # libraries it links (Dawn, SDL3, nod) in its own folder through RPATH $ORIGIN; they are copied there after the build
  set_target_properties(pso_gfx PROPERTIES PREFIX "" BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN"
    BUILD_WITH_INSTALL_RPATH ON)
  # the C++ runtime inside the .so: a player's distribution may ship an older libstdc++ than the compiler used here
  target_link_options(pso_gfx PRIVATE -static-libstdc++ -static-libgcc)
endif()
# pso_launcher.cpp: libnod disc access + the RmlUi launcher (needs nod.h; aurora::dvd links libnod)

# Opt-in integration check: real launcher handlers, Aurora PAD and two SDL virtual
# gamepads. A private INI and a distinct Aurora app name isolate player settings.
add_executable(pso_input_check EXCLUDE_FROM_ALL ../../tools/two_player_input_check.cpp pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_input_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)

# Private disc/cache and real RmlUi integration check; takes explicit image/output paths.
add_executable(pso_launcher_background_check EXCLUDE_FROM_ALL
    ../../tools/launcher_background_check.cpp pso_gfx.c pso_overlay.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_launcher_background_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)

# Blocking movies must continue servicing the real host menus and pad capture.
add_executable(pso_movie_overlay_check EXCLUDE_FROM_ALL
    ../../tools/movie_overlay_check.cpp pso_gfx.c pso_launcher.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_movie_overlay_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)

add_executable(pso_live_options_check EXCLUDE_FROM_ALL ../../tools/live_options_check.cpp pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_live_options_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)

add_executable(pso_shadow_launcher_check EXCLUDE_FROM_ALL ../../tools/shadow_launcher_check.cpp pso_gfx.c pso_overlay.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_shadow_launcher_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)

add_executable(pso_options_navigation_check EXCLUDE_FROM_ALL ../../tools/options_navigation_check.cpp pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_options_navigation_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)

add_executable(pso_snapshot_feedback_check EXCLUDE_FROM_ALL ../../tools/snapshot_feedback_check.cpp pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_snapshot_feedback_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks gdi32 user32 caelum_voice_engine)

# Optional source-to-source check against the supplied Dolphin tree; no runtime dependency.
find_package(Python3 QUIET COMPONENTS Interpreter)
set(PSO_DOLPHIN_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../dolphin-emulator-source-code/dolphin-master")
if(Python3_FOUND AND EXISTS "${PSO_DOLPHIN_SOURCE}/Source/Core/VideoCommon/TextureInfo.cpp")
  set(PSO_DUMP_REFERENCE "${CMAKE_CURRENT_BINARY_DIR}/dolphin_dump_reference.inc")
  add_custom_command(OUTPUT "${PSO_DUMP_REFERENCE}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/make_texture_dump_reference.py"
      "${PSO_DOLPHIN_SOURCE}" "${PSO_DUMP_REFERENCE}"
    DEPENDS ../../tools/make_texture_dump_reference.py
      "${PSO_DOLPHIN_SOURCE}/Source/Core/VideoCommon/TextureInfo.cpp"
      "${PSO_DOLPHIN_SOURCE}/Source/Core/VideoCommon/TextureDecoder_Generic.cpp"
      "${PSO_DOLPHIN_SOURCE}/Source/Core/VideoCommon/TextureDecoder.h"
      "${PSO_DOLPHIN_SOURCE}/Source/Core/VideoCommon/TextureDecoder_Util.h"
      "${PSO_DOLPHIN_SOURCE}/Source/Core/VideoCommon/LookUpTables.h"
    VERBATIM)
  add_executable(pso_texture_dump_check EXCLUDE_FROM_ALL ../../tools/texture_dump_check.cpp "${PSO_DUMP_REFERENCE}" pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
  target_include_directories(pso_texture_dump_check PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(pso_texture_dump_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks xxhash caelum_voice_engine)
endif()


# Voice chat (pso_ep3_caelum_voice_chat.md): libraries from third_party/, the core and peer sessions, and checks.
add_executable(pso_voice_panel_check EXCLUDE_FROM_ALL ../../tools/voice_panel_check.cpp pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_voice_panel_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_voice_engine)
add_executable(voice_core_check EXCLUDE_FROM_ALL ../../tools/voice_core_check.cpp voice/voice_core.cpp)
target_include_directories(voice_core_check PRIVATE voice)
target_compile_features(voice_core_check PRIVATE cxx_std_20)
add_executable(voice_loopback_check EXCLUDE_FROM_ALL ../../tools/voice_loopback_check.cpp)
target_link_libraries(voice_loopback_check PRIVATE caelum_voice)
add_executable(voice_echo_check EXCLUDE_FROM_ALL ../../tools/voice_echo_check.cpp)
target_link_libraries(voice_echo_check PRIVATE caelum_voice)
add_executable(voice_device_check EXCLUDE_FROM_ALL ../../tools/voice_device_check.cpp)
target_link_libraries(voice_device_check PRIVATE caelum_voice_engine)

# F5 short taps must survive render-thread event pumping until the game polls.
add_executable(pso_quicksave_check EXCLUDE_FROM_ALL ../../tools/quicksave_check.cpp)
target_link_libraries(pso_quicksave_check PRIVATE SDL3::SDL3)

# Modpacks are shared by launcher checks that include pso_launcher.cpp directly.
# mod_platform_win.cpp (WinHTTP, Win32 dialogs) / mod_platform_posix.cpp (libcurl at run time, zenity/kdialog).
if(WIN32)
  add_library(caelum_modpacks STATIC modpacks.cpp pso_mods.cpp mod_download.cpp mod_platform_win.cpp ../shared/monocypher/monocypher.c)
  target_link_libraries(caelum_modpacks PUBLIC aurora::gx ZLIB::ZLIB bcrypt comdlg32 winhttp comctl32 caelum_snapshots)
else()
  find_package(Threads REQUIRED)
  add_library(caelum_modpacks STATIC modpacks.cpp pso_mods.cpp mod_download.cpp mod_platform_posix.cpp ../shared/monocypher/monocypher.c)
  target_link_libraries(caelum_modpacks PUBLIC aurora::gx ZLIB::ZLIB caelum_snapshots Threads::Threads ${CMAKE_DL_LIBS})
endif()
foreach(t pso_gfx pso_input_check pso_launcher_background_check pso_movie_overlay_check pso_live_options_check pso_shadow_launcher_check pso_options_navigation_check pso_voice_panel_check)
  target_link_libraries(${t} PRIVATE caelum_modpacks)
endforeach()
add_executable(pso_modpack_check EXCLUDE_FROM_ALL ../../tools/modpack_check.cpp modpacks.cpp ../shared/monocypher/monocypher.c)   # monocypher: server pack seal (modpacks.cpp)
target_link_libraries(pso_modpack_check PRIVATE ZLIB::ZLIB bcrypt)
add_executable(pso_modpack_dedupe_check EXCLUDE_FROM_ALL ../../tools/modpack_dedupe_check.cpp modpacks.cpp ../shared/monocypher/monocypher.c)   # server modpack updates replace older copies (2026-11-20)
target_link_libraries(pso_modpack_dedupe_check PRIVATE ZLIB::ZLIB bcrypt)
add_executable(pso_mods_launcher_check EXCLUDE_FROM_ALL ../../tools/mods_launcher_check.cpp pso_gfx.c pso_overlay.cpp pso_i18n.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_mods_launcher_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks gdi32 user32 caelum_voice_engine)
# Server modpacks (pso_ep3_server_modpacks.md): identity keys, seal and check packs
add_executable(caelum_pack_tool EXCLUDE_FROM_ALL ../../tools/caelum_pack_tool.cpp)
target_link_libraries(caelum_pack_tool PRIVATE caelum_modpacks)
add_executable(pso_mod_download_check EXCLUDE_FROM_ALL ../../tools/mod_download_check.cpp pso_gfx.c pso_launcher.cpp pso_i18n.cpp pso_overlay.cpp builder_runner.cpp)
target_link_libraries(pso_mod_download_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks)
add_executable(pso_server_pack_client_check EXCLUDE_FROM_ALL ../../tools/server_pack_client_check.cpp pso_gfx.c pso_launcher.cpp pso_i18n.cpp pso_overlay.cpp voice_panel.cpp builder_runner.cpp)
target_link_libraries(pso_server_pack_client_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks caelum_voice_engine)
add_executable(pso_modpack_update_client_check EXCLUDE_FROM_ALL ../../tools/modpack_update_client_check.cpp pso_gfx.c pso_launcher.cpp pso_i18n.cpp pso_overlay.cpp voice_panel.cpp builder_runner.cpp)   # 2026-11-20
target_link_libraries(pso_modpack_update_client_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks caelum_voice_engine)
add_executable(pso_mod_prompt_check EXCLUDE_FROM_ALL ../../tools/mod_prompt_check.cpp pso_gfx.c pso_launcher.cpp pso_i18n.cpp pso_overlay.cpp builder_runner.cpp)
target_link_libraries(pso_mod_prompt_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks)

add_executable(pso_tonemap_controls_check EXCLUDE_FROM_ALL ../../tools/tonemap_controls_check.cpp pso_gfx.c pso_overlay.cpp builder_runner.cpp)
target_link_libraries(pso_tonemap_controls_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks)

add_executable(pso_options_reset_check EXCLUDE_FROM_ALL ../../tools/options_reset_check.cpp pso_gfx.c pso_overlay.cpp builder_runner.cpp)
target_link_libraries(pso_options_reset_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks)

add_executable(pso_mouse_menu_check EXCLUDE_FROM_ALL ../../tools/mouse_menu_check.cpp ../../tools/mouse_menu_gfx.c pso_launcher.cpp pso_i18n.cpp builder_runner.cpp)
target_link_libraries(pso_mouse_menu_check PRIVATE aurora::core aurora::gx aurora::vi aurora::pad aurora::dvd PNG::PNG caelum_modpacks)

# Linux: glibc_compat.c keeps every target here that links Dawn at the glibc 2.35 baseline (the glibc 2.38+ names
# prebuilt Dawn needs; on a newer build machine also the newer symbol versions everything else binds to).
if(NOT WIN32)
  get_property(PSO_GFX_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(t ${PSO_GFX_TARGETS})
    get_target_property(t_type ${t} TYPE)
    if(t_type STREQUAL "EXECUTABLE" OR t_type STREQUAL "SHARED_LIBRARY")
      target_sources(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/glibc_compat.c)
      set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/glibc_compat.c PROPERTIES COMPILE_OPTIONS -fno-builtin)
    endif()
  endforeach()
endif()
