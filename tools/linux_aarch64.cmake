# linux_aarch64.cmake - CMake toolchain file: Linux arm64 (aarch64) cross-build in WSL (pso_ep3_linux_arm64_plan.md
# Phase B). Compiler: Bootlin aarch64--glibc--stable-2024.05-1 (GCC 13.3, as for x86-64). Sysroot: Ubuntu 22.04 arm64
# development packages (glibc 2.35 = the release baseline), made by tools/linux_sysroot_a64.sh.
#   CAELUM_A64 (environment): folder with tc/ (the toolchain) and sysroot/; default ~/caelum/a64
# The Bootlin GCC does not know Debian's multiarch folders (usr/lib/aarch64-linux-gnu ...): they are added below.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

if(DEFINED ENV{CAELUM_A64})
  set(CAELUM_A64 "$ENV{CAELUM_A64}")
else()
  set(CAELUM_A64 "$ENV{HOME}/caelum/a64")
endif()
set(A64_TC "${CAELUM_A64}/tc")
set(A64_SR "${CAELUM_A64}/sysroot")
set(A64_MA aarch64-linux-gnu)

set(CMAKE_C_COMPILER "${A64_TC}/bin/aarch64-linux-gcc")
set(CMAKE_CXX_COMPILER "${A64_TC}/bin/aarch64-linux-g++")
set(CMAKE_AR "${A64_TC}/bin/aarch64-linux-gcc-ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${A64_TC}/bin/aarch64-linux-gcc-ranlib" CACHE FILEPATH "")
set(CMAKE_STRIP "${A64_TC}/bin/aarch64-linux-strip" CACHE FILEPATH "")
set(CMAKE_SYSROOT "${A64_SR}")
set(CMAKE_LIBRARY_ARCHITECTURE ${A64_MA})

set(A64_INC "-idirafter ${A64_SR}/usr/include/${A64_MA}")

# The Bootlin libstdc++ was built against glibc 2.39: link it statically (as pso_gfx.so on x86-64) and supply the
# newer glibc names it calls (__isoc23_strto*, arc4random) from a weak copy of caelum/gfx/glibc_compat.c.
set(A64_COMPAT_SRC "${CMAKE_CURRENT_LIST_DIR}/../caelum/gfx/glibc_compat.c")
set(A64_COMPAT "${CAELUM_A64}/compat/glibc_compat_weak.o")
if(NOT EXISTS "${A64_COMPAT}" OR "${A64_COMPAT_SRC}" IS_NEWER_THAN "${A64_COMPAT}")
  file(MAKE_DIRECTORY "${CAELUM_A64}/compat")
  execute_process(COMMAND "${CMAKE_C_COMPILER}" --sysroot=${A64_SR} -idirafter ${A64_SR}/usr/include/${A64_MA}
                          -O2 -fPIC -DCAELUM_COMPAT_WEAK -c "${A64_COMPAT_SRC}" -o "${A64_COMPAT}"
                  RESULT_VARIABLE A64_COMPAT_RC)
  if(NOT A64_COMPAT_RC EQUAL 0)
    message(FATAL_ERROR "linux_aarch64.cmake: could not build ${A64_COMPAT}")
  endif()
endif()
# max-page-size: Bootlin's wrapper links with 4096, which kernels with 16K pages (Raspberry Pi 5's default kernel,
# Asahi) or 64K pages cannot load; 65536 (the Debian / Ubuntu arm64 default) loads on all. A later -z wins.
set(A64_LINK "-Wl,-z,max-page-size=65536 -B${A64_SR}/usr/lib/${A64_MA} -L${A64_SR}/usr/lib/${A64_MA} -L${A64_SR}/lib/${A64_MA} -Wl,-rpath-link,${A64_SR}/usr/lib/${A64_MA}:${A64_SR}/lib/${A64_MA} -static-libstdc++ -static-libgcc ${A64_COMPAT}")
set(CMAKE_C_FLAGS_INIT "${A64_INC}")
set(CMAKE_CXX_FLAGS_INIT "${A64_INC}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${A64_LINK}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${A64_LINK}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${A64_LINK}")

set(CMAKE_FIND_ROOT_PATH "${A64_SR}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# pkg-config (SDL3's X11 / Wayland / audio checks) reads the sysroot's .pc files
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${A64_SR}")
set(ENV{PKG_CONFIG_LIBDIR} "${A64_SR}/usr/lib/${A64_MA}/pkgconfig:${A64_SR}/usr/share/pkgconfig:${A64_SR}/usr/lib/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")

# programs built for the target run under QEMU user mode (qemu-user-static)
set(CMAKE_CROSSCOMPILING_EMULATOR qemu-aarch64-static -L "${A64_SR}")
