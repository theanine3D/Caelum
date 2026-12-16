#!/usr/bin/env bash
# linux_mingw_cross.sh - a Linux-hosted MinGW-w64 cross compiler for building Caelum's Windows pieces on Linux
# (Caelum.exe, CaelumLauncher.exe, libcaelum_core.a, pso_gfx.dll, dolrecomp.exe). It is the same GCC as the Windows
# build and the Windows release's builder use - GCC 14.1.0, Binutils 2.42, mingw-w64 v12.0.0, UCRT, posix threads,
# SEH (winlibs "x86_64-ucrt-posix-seh" r3) - built from the archives of the toolchain source release
# toolchain-sources-gcc-14.1.0-winlibs-r3, so code compiled here matches code compiled on Windows.
#   bash tools/linux_mingw_cross.sh <toolchain source release folder> [jobs] [install dir, default ~/caelum/mingw]
# Needs the usual build tools: gcc g++ make m4 bison flex texinfo bzip2 xz-utils. Takes about an hour.
# Then: cmake -DCMAKE_TOOLCHAIN_FILE=tools/windows_mingw.cmake ... (CAELUM_MINGW = the install dir).
set -euo pipefail
S="${1:?usage: linux_mingw_cross.sh <toolchain source release folder> [jobs] [install dir]}"
J="${2:-4}"
P="${3:-$HOME/caelum/mingw}"
T=x86_64-w64-mingw32
W="$P.work"
PKG="Caelum MinGW-W64 x86_64-ucrt-posix-seh cross, winlibs r3 sources"
export PATH="$P/bin:$PATH"
# the HOST compiler for binutils / GCC (never the Windows-side CRT or libraries): GCC 15+ defaults to C23, which
# GMP 6.3's configure and parts of GCC 14.1 do not build with, so pin the older dialect (no effect on older hosts)
HOSTCC=(CC="gcc -std=gnu17" CXX="g++ -std=gnu++17")
mkdir -p "$W" "$P"
cd "$W"
log() { echo "== $* ($(date +%T))"; }
fail() { echo "FAILED: $1 (see $W/$2)"; tail -15 "$W/$2"; exit 1; }
unpack() {   # unpack <archive> <dir>
  [ -d "$2" ] && return 0
  mkdir -p "$2.tmp" && tar xf "$S/$1" -C "$2.tmp" --strip-components=1 && mv "$2.tmp" "$2"
}

log "unpack"
unpack binutils-2.42.tar.xz binutils
unpack gcc-14.1.0.tar.xz gcc
unpack mingw-w64-v12.0.0.tar.bz2 mingw-w64
for lib in gmp:gmp-6.3.0.tar.xz mpfr:mpfr-4.2.1.tar.xz mpc:mpc-1.3.1.tar.gz isl:isl-0.26.tar.xz; do
  unpack "${lib#*:}" "gcc/${lib%%:*}"   # built in-tree by GCC
done

if [ ! -f binutils.done ]; then
  log "binutils"
  rm -rf b-binutils && mkdir b-binutils && cd b-binutils
  env "${HOSTCC[@]}" ../binutils/configure --target=$T --prefix="$P" --with-sysroot="$P" --disable-multilib --disable-nls --disable-werror \
      > configure.log 2>&1 || fail binutils b-binutils/configure.log
  make -j"$J" > make.log 2>&1 || fail binutils b-binutils/make.log
  make install > install.log 2>&1 || fail binutils b-binutils/install.log
  cd .. && touch binutils.done
fi

if [ ! -f headers.done ]; then
  log "mingw-w64 headers (UCRT)"
  rm -rf b-headers && mkdir b-headers && cd b-headers
  ../mingw-w64/mingw-w64-headers/configure --host=$T --prefix="$P/$T" --with-default-msvcrt=ucrt \
      > configure.log 2>&1 || fail headers b-headers/configure.log
  make install > install.log 2>&1 || fail headers b-headers/install.log
  cd .. && ln -sfn "$T" "$P/mingw" && touch headers.done   # GCC's --with-sysroot looks in <sysroot>/mingw
fi

GCC_CONF=(--target=$T --prefix="$P" --with-sysroot="$P" --enable-languages=c,c++ --disable-multilib --disable-nls
          --enable-threads=posix --disable-sjlj-exceptions --enable-lto --enable-libstdcxx-time
          --enable-fully-dynamic-string --disable-libstdcxx-pch --disable-libstdcxx-debug --disable-libstdcxx-backtrace
          --disable-win32-registry --with-tune=generic --with-pkgversion="$PKG")
if [ ! -f gcc1.done ]; then
  log "gcc stage 1 (compiler only)"
  rm -rf b-gcc && mkdir b-gcc && cd b-gcc
  env "${HOSTCC[@]}" ../gcc/configure "${GCC_CONF[@]}" > configure.log 2>&1 || fail gcc1 b-gcc/configure.log
  make -j"$J" all-gcc > make1.log 2>&1 || fail gcc1 b-gcc/make1.log
  make install-gcc > install1.log 2>&1 || fail gcc1 b-gcc/install1.log
  cd .. && touch gcc1.done
fi

if [ ! -f crt.done ]; then
  log "mingw-w64 CRT (UCRT, 64-bit)"
  rm -rf b-crt && mkdir b-crt && cd b-crt
  ../mingw-w64/mingw-w64-crt/configure --host=$T --prefix="$P/$T" --with-sysroot="$P" --with-default-msvcrt=ucrt \
      --enable-lib64 --disable-lib32 > configure.log 2>&1 || fail crt b-crt/configure.log
  make -j"$J" > make.log 2>&1 || fail crt b-crt/make.log
  make install > install.log 2>&1 || fail crt b-crt/install.log
  cd .. && touch crt.done
fi

if [ ! -f winpthreads.done ]; then
  log "winpthreads"
  rm -rf b-winpthreads && mkdir b-winpthreads && cd b-winpthreads
  ../mingw-w64/mingw-w64-libraries/winpthreads/configure --host=$T --prefix="$P/$T" \
      > configure.log 2>&1 || fail winpthreads b-winpthreads/configure.log
  make -j"$J" > make.log 2>&1 || fail winpthreads b-winpthreads/make.log
  make install > install.log 2>&1 || fail winpthreads b-winpthreads/install.log
  cd .. && touch winpthreads.done
fi

if [ ! -f gcc2.done ]; then
  log "gcc stage 2 (libgcc, libstdc++)"
  cd b-gcc
  make -j"$J" > make2.log 2>&1 || fail gcc2 b-gcc/make2.log
  make install > install2.log 2>&1 || fail gcc2 b-gcc/install2.log
  cd .. && touch gcc2.done
fi

if [ ! -f strip.done ]; then
  # The target libraries (libgcc, libstdc++, winpthread, the CRT) carry debug info naming this build folder
  # (/home/<user>/caelum/mingw.work/...). Statically linked into release programs it put local paths in them (the
  # release checks refuse those), so drop it once; the Windows-built MinGW (Apps/mingw64) ships its libraries this way too.
  log "strip debug info from the target libraries"
  find "$P/$T/lib" "$P/lib/gcc/$T" \( -name '*.a' -o -name '*.o' \) -type f -print0 |
      xargs -0 "$P/bin/$T-strip" --strip-debug 2> strip.log || fail strip strip.log
  find "$P/$T/lib" "$P/$T/bin" -name '*.dll' -type f -print0 | xargs -0 -r "$P/bin/$T-strip" --strip-debug
  touch strip.done
fi

log "done: $P/bin/$T-gcc"
"$P/bin/$T-gcc" --version | head -1
