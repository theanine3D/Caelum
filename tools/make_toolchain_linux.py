"""make_toolchain_linux.py - the Linux twin of make_toolchain.py: the pruned, pinned GCC the Linux release's builder ships.
Runs inside Linux (WSL): python3 tools/make_toolchain_linux.py <bootlin dir> <builder work dir> <out dir> [--core LIB]
                         [--arch aarch64]
--arch aarch64: <bootlin dir> is the native arm64 GCC of tools/linux_native_tc_a64.sh (Bootlin's tree, GCC 13.3 /
binutils 2.41 built to run on arm64, no toolchain wrapper); its programs run under QEMU user mode here (binfmt),
and strace sees the files they open. Manifest copy: caelum/layout_maps/toolchain_manifest_linux_aarch64.json.

The compiler is Bootlin's x86-64 glibc stable 2024.05-1 toolchain (GCC 13.3.0, binutils 2.41, glibc 2.39 sysroot;
toolchains.bootlin.com, sha256 932823ca...aa955 of x86-64--glibc--stable-2024.05-1.tar.xz). It is self-contained
(own sysroot, relocatable), so it works on any x86-64 distribution, the Steam Deck included. Games built with it need
glibc 2.35+ (runtime/glibc_pin.h, checked by caelum_compile.py).

The file list is not guessed: tools/caelum_compile.py runs a complete compile + link of <builder work dir> (a finished
builder run: generated/, leaves/) under strace, and every toolchain file that run executes or opens is kept - the same
method as make_toolchain.py's `gcc -###` / `ld --trace` lists. GCC's own header folder and the sysroot's usr/include
are kept whole (small; a later port may include another standard header). Bootlin's README.txt and summary.csv (the
component / licence list) go along; the licence texts are added by tools/make_licenses.py.

Writes <out>/toolchain_manifest.json: {"gcc": <driver path in the toolchain>, "gcc_version", "files": {path: sha256}}.
The copy for caelum/layout_maps is toolchain_manifest_linux.json (the builder passes --manifest).
"""
import hashlib, json, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

R = Path(__file__).resolve().parents[1]
DRIVER = 'bin/x86_64-linux-gcc'          # Bootlin's toolchain-wrapper: adds the sysroot, then runs <name>.br_real
KEEP_TREES = ['lib/gcc/x86_64-buildroot-linux-gnu/13.3.0/include', 'x86_64-buildroot-linux-gnu/sysroot/usr/include']
ARCHES = {   # --arch: driver, trees kept whole, whether the driver is a Bootlin wrapper (+ <driver>.br_real)
    'x86_64': (DRIVER, KEEP_TREES, True),
    'aarch64': ('bin/aarch64-buildroot-linux-gnu-gcc', ['lib/gcc/aarch64-buildroot-linux-gnu/13.3.0/include',
                'aarch64-buildroot-linux-gnu/sysroot/usr/include'], False),
}
KEEP_FILES = ['README.txt', 'summary.csv']


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def main():
    a = sys.argv[1:]
    core = str(R / 'caelum/build_release/libcaelum_core.a')
    arch = 'x86_64'
    if '--arch' in a:
        i = a.index('--arch')
        arch = a[i + 1]
        del a[i:i + 2]
    driver, keep_trees, wrapper = ARCHES[arch]
    if '--core' in a:
        i = a.index('--core')
        core = a[i + 1]
        del a[i:i + 2]
    if len(a) != 3:
        print(__doc__)
        return 1
    tc, work, out = Path(a[0]).resolve(), Path(a[1]).resolve(), Path(a[2]).resolve()
    if out.exists():
        print('make_toolchain_linux: refusing to write into an existing folder:', out)
        return 2
    trace = Path(tempfile.mkdtemp(prefix='tc_trace_', dir=str(work))) / 'trace.txt'
    # a full compile: no object reused (the keys name the compiler, so a new --out folder recompiles nothing else)
    for k in (work / 'obj').glob('*.key'):
        k.unlink()
    cmd = ['strace', '-f', '-qq', '-e', 'trace=execve,open,openat', '-o', str(trace), sys.executable,
           str(R / 'tools' / 'caelum_compile.py'), str(work), '--gcc', str(tc / driver), '--core', core,
           '--out', str(work / 'CaelumGame.toolchain_probe')]
    r = subprocess.run(cmd, capture_output=True, text=True)
    print(r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-300:])
    if r.returncode != 0:
        print(r.stdout[-600:], r.stderr[-600:])
        return 3
    used = set()
    pat = re.compile(r'(?:execve|open|openat)\((?:AT_FDCWD, )?"([^"]+)"[^)]*\)[^=]*= (\d+)')
    for line in trace.read_text(errors='replace').splitlines():
        m = pat.search(line)
        if not m:
            continue
        p = Path(os.path.normpath(m.group(1) if m.group(1).startswith('/') else str(work / m.group(1))))
        try:
            rel = p.relative_to(tc)
        except ValueError:
            continue
        if (tc / rel).is_file():
            used.add(rel.as_posix())
    files = set(used)
    for t in keep_trees:
        files.update(q.relative_to(tc).as_posix() for q in (tc / t).rglob('*') if q.is_file())
    files.update(f for f in KEEP_FILES if (tc / f).is_file())
    files.add(driver)
    if wrapper:
        files.add(driver + '.br_real')
    out.mkdir(parents=True)
    # the folder skeleton WITH its folder symlinks (sysroot lib64 -> lib ...): GCC and ld reach files through paths
    # like usr/lib/../lib64/Scrt1.o and lib64/../lib/libgcc_s.so, which resolve only as in the original tree (a real
    # folder in place of a symlink changes where '..' leads - tried 2026-11-29, -lgcc_s was not found). The Linux
    # release zip stores these symlinks (stage_release_linux.py) and caelum_update.py recreates them.
    links = []
    for d in sorted(tc.rglob('*')):        # rglob does not descend into folder symlinks
        rel = d.relative_to(tc)
        if d.is_symlink() and d.is_dir():
            links.append((rel, os.readlink(d)))
        elif d.is_dir():
            (out / rel).mkdir(parents=True, exist_ok=True)
    for rel, target in links:
        (out / rel).parent.mkdir(parents=True, exist_ok=True)
        os.symlink(target, out / rel)
    # each used file once, in its real folder: a folder path through a folder symlink is resolved; the file name stays
    # (file symlinks such as libgcc_s.so or the gcc driver names become copies under their own names)
    files = {((tc / f).parent.resolve() / Path(f).name).relative_to(tc.resolve()).as_posix()
             for f in files if (tc / f).is_file()}
    for f in sorted(files):
        (out / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(tc / f, out / f)          # symlinks become plain files (the names stay)
    ver = subprocess.run([str(out / driver), '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    m = dict(gcc=driver, gcc_version=ver, arch=arch, files={f: sha(out / f) for f in sorted(files)})
    (out / 'toolchain_manifest.json').write_text(json.dumps(m, indent=1), encoding='utf-8')
    size = sum((out / f).stat().st_size for f in files)
    print(f'toolchain: {len(files)} files ({len(used)} used by a real build), {size / 1e6:.1f} MB -> {out}; {ver}')
    shutil.rmtree(trace.parent, ignore_errors=True)
    (work / 'CaelumGame.toolchain_probe').unlink(missing_ok=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
