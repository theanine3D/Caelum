# prefix_map.cmake - keep build-machine paths out of the renderer binaries (pso_gfx and its dependency DLLs).
# Included right after Aurora's project() (languages enabled) through -DCMAKE_PROJECT_aurora_INCLUDE=<this file>
# (tools/build_gfx.bat, tools/linux_build_gfx.sh). Aurora's top directory is the parent of every target
# (caelum/gfx, third_party, FetchContent _deps), so the options below reach all of them.
#   MSVC: /d1trimfile strips the prefixes from __FILE__; /PDBALTPATH stores only the PDB file name in each DLL/EXE.
#   GCC/Clang: -ffile-prefix-map rewrites __FILE__, debug info and macro expansions.
# Prefixes: the folder that holds aurora-source (third_party and caelum/ live there too), the build folder and,
# for cross builds, the sysroot.
get_filename_component(PSO_PREFIX_ROOT "${CMAKE_SOURCE_DIR}/.." ABSOLUTE)
set(PSO_PREFIX_DIRS "${CMAKE_BINARY_DIR}")
string(FIND "${CMAKE_BINARY_DIR}/" "${PSO_PREFIX_ROOT}/" PSO_PREFIX_POS)
if(NOT PSO_PREFIX_POS EQUAL 0)
  list(APPEND PSO_PREFIX_DIRS "${PSO_PREFIX_ROOT}")      # build folder outside the source tree (Linux ~/caelum)
else()
  set(PSO_PREFIX_DIRS "${PSO_PREFIX_ROOT}")              # build folder inside the source tree (Windows)
endif()
if(CMAKE_SYSROOT)
  list(APPEND PSO_PREFIX_DIRS "${CMAKE_SYSROOT}")        # cross builds: system headers' inline __FILE__ (arm64)
endif()
if(MSVC)
  foreach(d IN LISTS PSO_PREFIX_DIRS)
    file(TO_NATIVE_PATH "${d}/" d_native)
    add_compile_options("/d1trimfile:${d_native}")
  endforeach()
  add_link_options("/PDBALTPATH:%_PDB%")
else()
  foreach(d IN LISTS PSO_PREFIX_DIRS)
    get_filename_component(d_name "${d}" NAME)
    add_compile_options("-ffile-prefix-map=${d}=${d_name}")
  endforeach()
endif()
