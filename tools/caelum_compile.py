"""caelum_compile.py - builder step 4b: compile the player's generated C into the game executable
(pso_ep3_builder_step4_plan.md; called by tools/caelum_builder.py as stage 6, or on its own).

    python tools/caelum_compile.py <work dir> [--core libcaelum_core.a] [--res caelum_res.o] [--spec strip_spec.json]
                                   [--gcc gcc(.exe) | --toolchain DIR [--manifest FILE]] [--headers DIR]
                                   [--jobs N] [--out FILE]

Inputs: <work>/generated (DolRecomp output + entry checks) and <work>/leaves (leaf ports) from the builder; our
prebuilt library and resource object (a release ships them; default: caelum/build_release); the strip spec
(numbers only: ported entries, pinned addresses, function starts - `tools/strip_ported.py --write-spec`); the headers
the chunks and leaves include (DolRecomp/src, caelum/runtime, caelum/port).

1 strip    tools/strip_ported.py --spec: the ported functions' recompiled bodies leave the chunks  -> <work>/stripped
2 compile  every stripped chunk and leaves_gen.c with the release flags, include order as CMake's   -> <work>/obj
           (parallel; an object is reused when the hash of its source + compiler + flags is unchanged)
3 link     objects + the core library (whole archive) + the Windows libraries                      -> <work>/CaelumGame.exe

The flags and the include order are those of the CMake release build (build_release, 2026-11-23): any change here must
follow caelum/CMakeLists.txt, or the compiled code may differ from ours.
"""
import concurrent.futures, hashlib, json, os, subprocess, sys, time
from pathlib import Path

R = Path(__file__).resolve().parents[1]


def release_id():
    """the release this builder belongs to (builder/release.json, written by tools/stage_release.py); 'dev' in the
    repository. The launcher rebuilds the game when the stamp's id differs from the installed release.json."""
    try:
        return json.loads((R / 'release.json').read_text(encoding='utf-8'))['release_id']
    except (OSError, ValueError, KeyError):
        return 'dev'
FLAGS = ['-O2', '-fno-strict-aliasing', '-fwrapv', '-DNDEBUG', '-std=gnu11', '-w']
if os.name != 'nt':   # one simulation on every CPU: no fused multiply-add, signed char (pso_ep3_linux_arm64_plan.md)
    FLAGS = FLAGS[:4] + ['-ffp-contract=off', '-fsigned-char'] + FLAGS[4:]
WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''           # Linux: CaelumGame, no suffix
LIBS = (['-lwinmm', '-lcomdlg32', '-lws2_32', '-lshell32', '-lkernel32', '-luser32', '-lgdi32', '-lwinspool', '-lshell32',
         '-lole32', '-loleaut32', '-luuid', '-lcomdlg32', '-ladvapi32'] if WINDOWS else
        ['-lm', '-ldl', '-lpthread'])     # dl: dlopen of pso_gfx.so
if not WINDOWS and os.uname().machine in ('aarch64', 'arm64'):
    # arm64: 64K segment alignment (the Debian / Ubuntu default) - kernels with 16K or 64K pages (Raspberry Pi 5,
    # Asahi) cannot load an exe linked for 4K pages (pso_ep3_linux_arm64_plan.md)
    LIBS = LIBS + ['-Wl,-z,max-page-size=65536']
GLIBC_BASELINE = 35                       # Linux: the newest glibc 2.x symbol version a release exe may need


def glibc_needed(exe):
    """the highest GLIBC_2.<n> version string in an ELF file (its version-needed table names them), 0 if none"""
    import re
    return max((int(m) for m in re.findall(rb'GLIBC_2\.(\d+)', Path(exe).read_bytes())), default=0)


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def sha_file(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def main():
    if len(sys.argv) < 2 or sys.argv[1].startswith('--'):
        print(__doc__)
        return 1
    work = Path(sys.argv[1]).resolve()
    rel = R / 'caelum' / 'build_release'
    core = Path(arg('--core', str(rel / 'libcaelum_core.a')))
    res = Path(arg('--res', str(rel / 'caelum_res.o')))
    spec = Path(arg('--spec', str(R / 'caelum' / 'layout_maps' / 'strip_spec.json')))
    gcc = arg('--gcc', os.path.join(os.environ['CAELUM_MINGW'], 'bin', 'gcc.exe')
              if os.name == 'nt' and os.environ.get('CAELUM_MINGW') else 'gcc')   # else gcc on PATH
    if '--toolchain' in sys.argv:       # the shipped pruned compiler (tools/make_toolchain.py): verified before use
        tc = Path(arg('--toolchain', ''))
        sys.path.insert(0, str(R / 'tools'))
        import make_toolchain
        m, bad = make_toolchain.check(tc, arg('--manifest', str(make_toolchain.MANIFEST)))
        if bad:
            print(f'compile: the toolchain in {tc} does not match the manifest ({len(bad)} files missing or different, '
                  f'e.g. {bad[0]}) - refusing to compile with it')
            return 6
        gcc = str(tc / m.get('gcc', 'bin/gcc.exe' if os.name == 'nt' else 'bin/gcc'))   # Linux manifest: the Bootlin driver
        print(f'[toolchain] {m["gcc_version"]} - {len(m["files"])} files verified')
    hdr = Path(arg('--headers', str(R)))
    jobs = int(arg('--jobs', str(max(1, (os.cpu_count() or 2) - 1))))
    out = Path(arg('--out', str(work / ('CaelumGame' + EXE))))   # the game exe (the launcher is Caelum.exe)
    gen, leaves = work / 'generated', work / 'leaves'
    stripped, objdir = work / 'stripped', work / 'obj'
    for p in (gen / 'generated.h', leaves / 'leaves_gen.c', core, spec) + ((res,) if WINDOWS else ()):
        if not p.exists():
            print('compile: missing', p)
            return 2
    t0 = time.time()

    # 1 strip
    r = subprocess.run([sys.executable, str(R / 'tools' / 'strip_ported.py'), '--spec', str(spec), str(gen / 'chunks'),
                        str(stripped), str(stripped / 'stripped.txt')], capture_output=True, text=True)
    if r.returncode != 0:
        print('[strip] failed:', r.stdout[-400:], r.stderr[-400:])
        return 3
    print('[strip]', r.stdout.strip())

    # 2 compile (include order as CMake: leaves dir, DolRecomp/src, generated, runtime, port)
    inc = ['-I' + str(leaves), '-I' + str(hdr / 'DolRecomp' / 'src'), '-I' + str(gen),
           '-I' + str(hdr / 'caelum' / 'runtime'), '-I' + str(hdr / 'caelum' / 'port')]
    if not WINDOWS:   # keep a newer toolchain sysroot from raising the glibc the game needs (runtime/glibc_pin.h)
        inc += ['-include', str(hdr / 'caelum' / 'runtime' / 'glibc_pin.h')]
    ver = subprocess.run([gcc, '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    sources = [leaves / 'leaves_gen.c'] + sorted(stripped.glob('chunk_*.c'))   # CMake's link order: leaves, chunks
    objdir.mkdir(parents=True, exist_ok=True)
    salt = json.dumps([ver, FLAGS, [str(x) for x in inc]])

    def compile_one(src):
        obj = objdir / (src.name + '.obj')
        key = hashlib.sha256((salt + sha_file(src)).encode()).hexdigest()
        kf = objdir / (src.name + '.key')
        if obj.exists() and kf.exists() and kf.read_text() == key:
            return src.name, 'reused', ''
        rr = subprocess.run([gcc] + inc + FLAGS + ['-o', str(obj), '-c', str(src)], capture_output=True, text=True)
        if rr.returncode != 0:
            return src.name, 'FAILED', rr.stderr[-600:]
        kf.write_text(key)
        return src.name, 'compiled', ''

    done = fails = reused = 0
    every = 1 if '--every-chunk' in sys.argv else 25   # the builder's --progress wants one line per chunk
    t = time.time()
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for name, st, err in ex.map(compile_one, sources):
            done += 1
            reused += st == 'reused'
            if st == 'FAILED':
                fails += 1
                print(f'[compile] {name} FAILED: {err}')
            if done % every == 0 or done == len(sources):
                print(f'[compile] {done} of {len(sources)} ({reused} reused) {time.time() - t:.0f} s', flush=True)
    if fails:
        return 4

    # 3 link
    # Run from the work folder with relative object paths: gcc hands every object on to collect2 / ld on one command
    # line, and 248 absolute paths in a deep or non-ASCII install folder went past Windows' 32,767-character limit
    # (the last objects were cut off - found 2026-11-23). Same objects, same order, so the same exe.
    # ld (binutils, no UTF-8 manifest unlike gcc / cc1) reads paths in the ANSI code page, so a non-ASCII folder name
    # in an absolute path fails there: the core library and resource object are passed relative to the work folder
    # too (..\builder\... - ASCII as long as the builder folder's own names are). The exe is written to its final path.
    def rel(p):
        try:
            return os.path.relpath(str(p), str(work))
        except ValueError:                  # another drive: no relative path exists
            return str(p)
    objs = ([rel(res)] if WINDOWS else []) + [str((objdir / (s.name + '.obj')).relative_to(work)) for s in sources]
    rsp = work / 'link.rsp'
    rsp.write_text(' '.join('"%s"' % o.replace('\\', '/') for o in objs), encoding='utf-8')
    tmp = out.with_name(out.stem + '.tmp' + EXE)
    rr = subprocess.run([gcc] + FLAGS[:4] + ['@link.rsp', '-o', rel(tmp),
                         '-Wl,--push-state,--whole-archive', rel(core), '-Wl,--pop-state'] + LIBS,
                        capture_output=True, text=True, cwd=str(work))
    if rr.returncode != 0:
        print('[link] failed:', rr.stderr[-800:])
        return 5
    if not WINDOWS and glibc_needed(tmp) > GLIBC_BASELINE:
        print(f'[link] failed: the exe needs glibc 2.{glibc_needed(tmp)}, newer than the release baseline '
              f'2.{GLIBC_BASELINE} (a toolchain / glibc_pin.h problem)')
        return 5
    os.replace(tmp, out)
    print(f'[link] {out} ({out.stat().st_size} bytes)')
    # build stamp beside the exe (builder step 4d): what it was made from, so the launcher / updater can tell whether a
    # new release needs a relink (only libcaelum_core / the resource changed) or more builder stages
    objs_digest = hashlib.sha256(''.join(
        s.name + (objdir / (s.name + '.key')).read_text() for s in sources).encode()).hexdigest()
    stamp = dict(exe=out.name, exe_sha256=sha_file(out), built=time.strftime('%Y-%m-%d %H:%M:%S'), compiler=ver,
                 core_sha256=sha_file(core), res_sha256=sha_file(res) if WINDOWS else None, spec_sha256=sha_file(spec),
                 objects_sha256=objs_digest, objects=len(sources), release_id=release_id())
    out.with_name(out.stem + '.build.json').write_text(json.dumps(stamp, indent=1), encoding='utf-8')
    print(f'compile: done in {time.time() - t0:.0f} s')
    return 0


if __name__ == '__main__':
    sys.exit(main())
