# windows_mingw.cmake - CMake toolchain file: build Caelum's Windows pieces (Caelum.exe, CaelumLauncher.exe,
# libcaelum_core.a, pso_gfx.dll, dolrecomp.exe) on Linux with the MinGW-w64 cross compiler of
# tools/linux_mingw_cross.sh (GCC 14.1 UCRT posix-seh, the same GCC as the Windows build).
#   cmake -S <source> -B <build> -G Ninja -DCMAKE_TOOLCHAIN_FILE=<repo>/tools/windows_mingw.cmake ...
# CAELUM_MINGW (environment or -D): the cross compiler's install folder, default ~/caelum/mingw. A distribution
# package (x86_64-w64-mingw32-gcc on PATH) also works if CAELUM_MINGW does not exist, but it must be a UCRT +
# posix-threads build for results identical to the Windows release.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(_t x86_64-w64-mingw32)

if (NOT CAELUM_MINGW)
  if (DEFINED ENV{CAELUM_MINGW})
    set(CAELUM_MINGW "$ENV{CAELUM_MINGW}")
  else ()
    set(CAELUM_MINGW "$ENV{HOME}/caelum/mingw")
  endif ()
endif ()
set(CAELUM_MINGW "${CAELUM_MINGW}" CACHE PATH "MinGW-w64 cross compiler folder (tools/linux_mingw_cross.sh)")

if (EXISTS "${CAELUM_MINGW}/bin/${_t}-gcc")
  set(_p "${CAELUM_MINGW}/bin/${_t}-")
  set(CMAKE_FIND_ROOT_PATH "${CAELUM_MINGW}/${_t}")
else ()
  set(_p "${_t}-")   # from PATH
endif ()
set(CMAKE_C_COMPILER "${_p}gcc")
set(CMAKE_CXX_COMPILER "${_p}g++")
set(CMAKE_RC_COMPILER "${_p}windres")
set(CMAKE_AR "${_p}ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${_p}ranlib" CACHE FILEPATH "")
set(CMAKE_OBJCOPY "${_p}objcopy" CACHE FILEPATH "")
set(CMAKE_STRIP "${_p}strip" CACHE FILEPATH "")
set(CMAKE_DLLTOOL "${_p}dlltool" CACHE FILEPATH "")

# pkg-config must not report the build machine's Linux libraries (it found the host's zstd: -I/usr/include): only
# the MinGW side's .pc files count, so missing ones make Aurora fetch and build its own copy.
set(ENV{PKG_CONFIG_PATH} "")
set(ENV{PKG_CONFIG_LIBDIR} "${CAELUM_MINGW}/${_t}/lib/pkgconfig")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CAELUM_MINGW}/${_t}")

# Headers and libraries from the target side only; programs (python3, ninja) from the build machine.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)   # Aurora's prebuilt packages are found by explicit PATHS
# ... but never the build machine's own CMake packages: a distribution with absl / fmt / zstd installed (Arch) gave
# find_package Linux .so targets, and the generate step failed ("IMPORTED_IMPLIB not set for imported target
# absl::log_severity"). Ignoring the host prefixes makes Aurora fetch / build its own copies, as on Ubuntu.
# (/ too: Arch's /lib is a link to /usr/lib, and CMake found them again as /lib/cmake/absl)
set(CMAKE_SYSTEM_IGNORE_PREFIX_PATH / /usr /usr/local)
set(CMAKE_IGNORE_PREFIX_PATH / /usr /usr/local)
