"""make_toolchain.py - builder step 4c: the pruned, pinned compiler the builder ships (pso_ep3_builder_step4_plan.md).

    python tools/make_toolchain.py <full mingw64 dir> <out dir>      copy the files the game's compile + link use, and
                                                                     write <out>/toolchain_manifest.json
    python tools/make_toolchain.py --check <toolchain dir> [MANIFEST] verify a toolchain against the manifest
                                                                     (default caelum/layout_maps/toolchain_manifest.json)

The compiler is the exact GCC 14.1.0 WinLibs build (x86_64-ucrt-posix-seh, Brecht Sanders r3) the project builds with:
another compiler or version could generate different code (float paths, wrapv corner cases), so the builder only
accepts a toolchain whose files hash as in the manifest. The file list was taken from the real compile and link of the
release exe (2026-11-23): `gcc -###` (programs), `gcc -H` (headers), `ld --trace` (startup objects and libraries),
`objdump -p` (each program's DLLs). Licences: GCC (GPL v3 with the GCC runtime library exception), binutils (GPL),
MinGW-w64 (ZPL / public domain headers and import libraries); the licence files are copied along.
"""
import hashlib, json, os, shutil, subprocess, sys
from pathlib import Path

R = Path(__file__).resolve().parents[1]
MANIFEST = R / 'caelum' / 'layout_maps' / 'toolchain_manifest.json'
V = 'x86_64-w64-mingw32'
GV = '14.1.0'
LX = f'libexec/gcc/{V}/{GV}'
LG = f'lib/gcc/{V}/{GV}'
DLLS_BIN = ['libiconv-2.dll', 'libwinpthread-1.dll']
DLLS_LX = ['libgmp-10.dll', 'libiconv-2.dll', 'libisl-23.dll', 'libmpc-3.dll', 'libmpfr-6.dll', 'zlib1.dll', 'libzstd.dll',
           'libwinpthread-1.dll', 'libgcc_s_seh-1.dll']
DLLS_VB = ['libintl-8.dll', 'libiconv-2.dll', 'zlib1.dll', 'libzstd.dll', 'libwinpthread-1.dll']
FILES = (
    ['bin/gcc.exe'] + [f'bin/{d}' for d in DLLS_BIN] +
    [f'{LX}/cc1.exe', f'{LX}/collect2.exe', f'{LX}/lto-wrapper.exe', f'{LX}/liblto_plugin.dll'] + [f'{LX}/{d}' for d in DLLS_LX] +
    [f'{V}/bin/as.exe', f'{V}/bin/ld.exe', f'{V}/bin/ld.bfd.exe'] + [f'{V}/bin/{d}' for d in DLLS_VB] +
    [f'{LG}/crtbegin.o', f'{LG}/crtend.o', f'{LG}/libgcc.a', f'{LG}/libgcc_eh.a'] +
    [f'{V}/lib/{n}' for n in ('crt2.o', 'libmingw32.a', 'libmingwex.a', 'libmsvcrt.a', 'libpthread.dll.a', 'libpthread.a',
                              'libwinpthread.dll.a', 'libadvapi32.a', 'libcomdlg32.a', 'libgdi32.a', 'libkernel32.a',
                              'libole32.a', 'liboleaut32.a', 'libshell32.a', 'libuser32.a', 'libuuid.a', 'libwinmm.a',
                              'libwinspool.a', 'libws2_32.a', 'libmoldname.a', 'libucrt.a', 'libucrtbase.a')] +
    [f'{V}/include/{n}' for n in ('_mingw.h', '_mingw_mac.h', '_mingw_secapi.h', 'corecrt.h', 'crtdefs.h', 'math.h',
                                  'sdks/_mingw_ddk.h', 'sec_api/string_s.h', 'stddef.h', 'stdint.h', 'string.h',
                                  'vadefs.h')]
)
TREES = [f'{LG}/include']           # GCC's own headers (small): whole folder
# the WinLibs build carries no licence texts, only its version file; a release must add the upstream texts (GCC GPL v3 +
# runtime library exception, binutils GPL, MinGW-w64 licence, gmp / mpfr / mpc LGPL, isl MIT, zlib, zstd, libiconv / libintl)
LICENCES = ['version_info.txt']


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def check(tc, manifest):
    m = json.loads(Path(manifest).read_text(encoding='utf-8'))
    bad = [f for f, h in m['files'].items() if not (Path(tc) / f).is_file() or sha(Path(tc) / f) != h]
    return m, bad


def main():
    a = sys.argv[1:]
    if a and a[0] == '--check':
        m, bad = check(a[1], a[2] if len(a) > 2 else MANIFEST)
        print(f'toolchain {a[1]}: {len(m["files"])} files, {len(bad)} missing or different')
        for f in bad[:20]:
            print('  ', f)
        return 1 if bad else 0
    if len(a) != 2:
        print(__doc__)
        return 1
    src, out = Path(a[0]), Path(a[1])
    files = []
    for f in FILES:
        if (src / f).is_file():
            files.append(f)
        elif not f.endswith(('libpthread.a', 'libmoldname.a', 'libucrt.a', 'libucrtbase.a', 'libwinpthread.dll.a')):
            print('missing in the source toolchain:', f)
            return 2
    for t in TREES:
        files += sorted(str(p.relative_to(src)).replace('\\', '/') for p in (src / t).rglob('*') if p.is_file())
    lic = []
    for t in LICENCES:
        p = src / t
        if p.is_file():
            lic.append(t)
        elif p.is_dir():
            lic += sorted(str(q.relative_to(src)).replace('\\', '/') for q in p.rglob('*') if q.is_file())
    out.mkdir(parents=True, exist_ok=True)
    for f in files + lic:
        (out / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src / f, out / f)
    ver = subprocess.run([str(out / 'bin' / 'gcc.exe'), '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    m = dict(gcc_version=ver, files={f: sha(out / f) for f in files}, licences=lic)
    (out / 'toolchain_manifest.json').write_text(json.dumps(m, indent=1), encoding='utf-8')
    size = sum((out / f).stat().st_size for f in files + lic)
    print(f'toolchain: {len(files)} files + {len(lic)} licence files, {size / 1e6:.1f} MB -> {out}; {ver}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
