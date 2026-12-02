#!/usr/bin/env bash
# linux_native_tc_a64.sh - the GCC the Linux arm64 release's builder ships (pso_ep3_linux_arm64_plan.md Phase D).
# Bootlin builds its toolchains for x86-64 hosts only, so this script builds the same GCC 13.3.0 + binutils 2.41 to
# RUN on aarch64 ("Canadian cross", with Bootlin's x86-hosted aarch64 cross compiler), from the exact sources of the
# Linux toolchain source release (release_sources/toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1, Buildroot's
# patches applied) and Bootlin's configure options (aarch64-linux-gcc -v), C only. Host programs are linked statically:
# they run on any arm64 distribution whatever its glibc. Everything for the TARGET (sysroot with glibc 2.39, libgcc,
# crt files, GCC's headers) is Bootlin's own, copied from the cross toolchain - same GCC version and configuration,
# so the generated code equals the cross compiler's (2026-11-30: objects compiled by both compared byte for byte).
#   bash linux_native_tc_a64.sh <source release folder> [jobs]   -> ~/caelum/a64/tc_native (Bootlin's tree layout,
#   aarch64 executables). <source release folder> = the unpacked toolchain-sources-linux-gcc-13.3.0-bootlin-2024.05-1.
# Needs ~/caelum/a64/tc (Bootlin aarch64--glibc--stable-2024.05-1, x86-64 hosted). Work folder ~/caelum/a64/native.
set -euo pipefail
S="${1:?usage: linux_native_tc_a64.sh <toolchain source release folder> [jobs]}"
J="${2:-4}"
X="$HOME/caelum/a64/tc"
W="$HOME/caelum/a64/native"
OUT="$HOME/caelum/a64/tc_native"
T=aarch64-buildroot-linux-gnu
P=/opt/caelum-gcc                      # install prefix (GCC and binutils find everything relative to their own folder)
BUILD=x86_64-pc-linux-gnu
export PATH="$X/bin:$PATH"
SYSR="$X/$T/sysroot"
HCC="$X/bin/$T-gcc.br_real --sysroot=$SYSR"   # the real compiler, without the wrapper's -fPIE -pie (host tools are static)
HCXX="$X/bin/$T-g++.br_real --sysroot=$SYSR"
HL="$W/hostlibs"
mkdir -p "$W"
cd "$W"
log() { echo "== $* ($(date +%T))"; }

unpack() {   # unpack <archive> <dir> <patch prefix or ''>
  [ -d "$2" ] && return 0
  mkdir -p "$2.tmp" && tar xf "$S/$1" -C "$2.tmp" --strip-components=1
  if [ -n "$3" ] && [ -f "$S/$3--series" ]; then
    while read -r p; do [ -n "$p" ] && patch -d "$2.tmp" -p1 -s < "$S/$3--$p"; done < "$S/$3--series"
  fi
  mv "$2.tmp" "$2"
}

log "host libraries (static): gmp, mpfr, mpc"
unpack gmp-6.3.0.tar.xz gmp gmp-6.3.0
unpack mpfr-4.1.1.tar.xz mpfr ''
unpack mpc-1.3.1.tar.gz mpc ''
for lib in gmp mpfr mpc; do
  [ -f "$HL/lib/lib$lib.a" ] && continue
  rm -rf "b-$lib"; mkdir "b-$lib"; cd "b-$lib"
  extra=(); [ "$lib" != gmp ] && extra+=(--with-gmp="$HL"); [ "$lib" = mpc ] && extra+=(--with-mpfr="$HL")
  CC="$HCC" CXX="$HCXX" ../$lib/configure --build=$BUILD --host=$T --prefix="$HL" --disable-shared --enable-static \
     "${extra[@]}" > configure.log 2>&1
  make -j"$J" > make.log 2>&1 || { echo "FAILED: $lib (b-$lib/make.log)"; tail -5 make.log; exit 1; }
  make install > install.log 2>&1
  cd "$W"
done

log "binutils 2.41"
unpack binutils-2.41.tar.xz binutils binutils-2.41
if [ ! -f "$W/binutils.done" ]; then
  rm -rf b-binutils; mkdir b-binutils; cd b-binutils
  CC="$HCC" CXX="$HCXX" ../binutils/configure --build=$BUILD --host=$T --target=$T --prefix=$P \
     --with-sysroot="$P/$T/sysroot" --disable-multilib --disable-werror --disable-nls --disable-gprofng --disable-gdb \
     --disable-gdbserver --disable-sim --disable-plugins --disable-shared --enable-static \
     --with-gmp="$HL" --with-mpfr="$HL" > configure.log 2>&1
  # sub-configures first (they would fail with libtool's -all-static), then every program linked fully static
  make -j"$J" configure-host > make0.log 2>&1
  make -j"$J" LDFLAGS="-all-static" > make.log 2>&1 || { echo "FAILED: binutils (b-binutils/make.log)"; tail -5 make.log; exit 1; }
  make install DESTDIR="$W/inst" > install.log 2>&1
  cd "$W"; touch "$W/binutils.done"
fi

log "gcc 13.3.0 (C only)"
unpack gcc-13.3.0.tar.xz gcc gcc-final-13.3.0
if [ ! -f "$W/gcc.done" ]; then
  rm -rf b-gcc; mkdir b-gcc; cd b-gcc
  CC="$HCC" CXX="$HCXX" LDFLAGS="-static" \
  CC_FOR_TARGET="$X/bin/$T-gcc.br_real" GCC_FOR_TARGET="$X/bin/$T-gcc.br_real" AR_FOR_TARGET="$X/bin/$T-ar" \
  AS_FOR_TARGET="$X/bin/$T-as" LD_FOR_TARGET="$X/bin/$T-ld" NM_FOR_TARGET="$X/bin/$T-nm" \
  RANLIB_FOR_TARGET="$X/bin/$T-ranlib" STRIP_FOR_TARGET="$X/bin/$T-strip" \
  ../gcc/configure --build=$BUILD --host=$T --target=$T --prefix=$P --sysconfdir=$P/etc --enable-static \
     --with-sysroot="$P/$T/sysroot" --with-build-sysroot="$SYSR" --enable-__cxa_atexit --with-gnu-ld --disable-libssp --disable-multilib \
     --disable-decimal-float --disable-plugin --disable-lto --with-gmp="$HL" --with-mpc="$HL" --with-mpfr="$HL" \
     --with-pkgversion='Buildroot 2021.11-12449-g1bef613319, Caelum native aarch64 host' \
     --with-bugurl=http://bugs.buildroot.net/ --without-zstd --disable-libquadmath --disable-libquadmath-support \
     --enable-tls --enable-threads --without-isl --without-cloog --with-abi=lp64 --with-cpu=cortex-a53 \
     --enable-languages=c --disable-shared --disable-nls --with-build-time-tools="$X/$T/bin" > configure.log 2>&1
  make -j"$J" all-gcc > make.log 2>&1 || { echo "FAILED: gcc (b-gcc/make.log)"; grep -m3 -iE 'error' make.log; exit 1; }
  make install-gcc DESTDIR="$W/inst" > install.log 2>&1
  cd "$W"; touch "$W/gcc.done"
fi

log "assemble $OUT"
rm -rf "$OUT.tmp"; cp -a "$X" "$OUT.tmp"
# drop every x86-64 executable of the cross toolchain (and what the C-only native build does not provide)
find "$OUT.tmp" -type f -exec sh -c 'file -b "$1" | grep -q "x86-64" && rm -f "$1"' _ {} \;
find "$OUT.tmp/bin" "$OUT.tmp/$T/bin" -xtype l -delete
cp -a "$W/inst$P/." "$OUT.tmp/"
# GCC's own header folders exactly as Bootlin's (same version; the native build regenerated them)
for d in include include-fixed install-tools; do
  [ -d "$X/lib/gcc/$T/13.3.0/$d" ] && { rm -rf "$OUT.tmp/lib/gcc/$T/13.3.0/$d"; cp -a "$X/lib/gcc/$T/13.3.0/$d" "$OUT.tmp/lib/gcc/$T/13.3.0/"; }
done
echo "dynamically linked host programs: $(find "$OUT.tmp/bin" "$OUT.tmp/libexec" "$OUT.tmp/$T/bin" -type f -exec file -b {} \; | grep -c 'dynamically linked' || true)"
rm -rf "$OUT"; mv "$OUT.tmp" "$OUT"
log "check"
echo "x86-64 files left: $(find "$OUT" -type f -exec file -b {} \; | grep -c 'x86-64' || true)"
file -b "$OUT/bin/$T-gcc" "$OUT/libexec/gcc/$T/13.3.0/cc1" "$OUT/$T/bin/ld" | cut -c1-90
echo "NATIVE TC DONE"
