"""stage_release.py - lay out a player release folder: the launcher, the renderer, and the builder that makes the game
from the player's own disc (pso_ep3_launcher_builder_plan.md step 4). No recompiled game code goes in.

    python tools/stage_release.py <out dir> [--version v0.1.0] [--zip] [--python <python dir>] [--mingw <mingw64 dir>, default %CAELUM_MINGW%]
        [--build-dir DIR] [--extra-dir DIR] [--gfx-dll FILE] [--dolrecomp FILE]

--build-dir / --extra-dir / --gfx-dll / --dolrecomp  the build outputs, default the Windows build trees of the work
           folder (caelum/build_release, caelum/build_aurora/extra[_release], DolRecomp/build); a Linux cross build
           (caelum_release/release.py on Linux) passes its own ~/caelum/win_* trees. --python may be any folder holding
           a python.org Windows Python (e.g. one installed under Wine); its version comes from its python3XX.dll.

--version  the release's version, = its GitHub tag (builder/release.json "version"; the updater compares it with the
           newest release's tag). Without it the folder is a 'dev' build that never looks for updates.
--zip      also write caelum-<version>-windows-x64.zip beside the folder (one top folder 'Caelum'), the release asset the
           updater looks for (pso_ep3_updater_plan.md).

<out>/
  Caelum.exe                the launcher (build_release/CaelumLauncher.exe; no game code)
  *.dll                     pso_gfx.dll (release build: build_aurora/extra_release) and its DLLs (build_aurora/extra)
  launcher/                 the launcher's RmlUi files and graphics
  caelum.ini            only [builder] command - the disc is asked for at the first start
  builder/                  everything the build page runs, at the repository's relative paths:
    python/                 a private Python (python.exe + DLLs + the standard library as python3XX.zip, ._pth file)
    tools/                  caelum_builder, builder_text, caelum_compile, caelum_selfcheck, make_toolchain, port_entries,
                            porttable, strip_ported, leafgen, port_plan, dol
    caelum/layout_maps/ layout maps, strip spec, toolchain manifest, self-check tables (numbers / digests only)
    caelum/port/        port.c, the port / leaf / extra-entry lists, the headers the chunks and leaves include
    caelum/runtime/     headers
    caelum/build_release/ libcaelum_core.a + caelum_res.o (our code, prebuilt)
    DolRecomp/              dolrecomp.exe + its core headers
    ghidra_scripts/         the function start / name lists leafgen reads
    toolchain/              the pruned, pinned GCC (tools/make_toolchain.py)
    release.json            the release id: a digest of everything above in builder/ (the launcher rebuilds the game
                            when its build stamp carries another id)
  COPYING.txt               Caelum's licence (GPL v3)
  README.md, recomplauncher.json   the main README; the RecompLauncher manifest
  licenses/                 every shipped component's licence text + THIRD_PARTY_NOTICES.md (tools/make_licenses.py)
Refuses to write into an existing folder.
"""
import hashlib, json, os, shutil, subprocess, sys, time, zipfile
from pathlib import Path

R = Path(__file__).resolve().parents[1]
TOOLS = ['caelum_builder.py', 'builder_text.py', 'caelum_compile.py', 'caelum_selfcheck.py', 'make_toolchain.py',
         'port_entries.py', 'porttable.py', 'strip_ported.py', 'leafgen.py', 'port_plan.py', 'dol.py', 'caelum_update.py',
         'port_src.py']   # port_src: strip_ported / port_plan read port names through it (2026-12-01)
LIB_SKIP = {'site-packages', 'test', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'lib2to3', 'pydoc_data',
            '__pycache__', 'venv', 'unittest', 'tomllib', 'sqlite3', 'curses', 'dbm', 'xmlrpc', 'wsgiref'}


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def stage_python(src, out):
    """a private Python like the official 'embeddable package': exe + DLLs + zipped stdlib + a ._pth (no site, no
    registry or environment lookups)"""
    out.mkdir(parents=True)
    # the Windows Python's own version (python313.dll ...), not the version of the Python running this script
    ver = next((p.stem for p in sorted(src.glob('python3?*.dll')) if p.stem != 'python3'), 'python%d%d' % sys.version_info[:2])
    for f in ('python.exe', 'python3.dll', f'{ver}.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'):
        copy(src / f, out / f)
    for f in (src / 'DLLs').iterdir():
        if f.suffix.lower() in ('.pyd', '.dll') and not f.name.startswith(('_tkinter', 'tcl', 'tk', '_sqlite', 'sqlite')):
            copy(f, out / f.name)
    with zipfile.ZipFile(out / f'{ver}.zip', 'w', zipfile.ZIP_DEFLATED) as z:
        lib = src / 'Lib'
        for p in sorted(lib.rglob('*.py')):
            rel = p.relative_to(lib)
            if rel.parts[0] in LIB_SKIP or '__pycache__' in rel.parts:
                continue
            z.write(p, str(rel).replace('\\', '/'))
    (out / f'{ver}._pth').write_text(f'{ver}.zip\n.\n', encoding='ascii')


def main():
    if len(sys.argv) < 2 or sys.argv[1].startswith('--'):
        print(__doc__)
        return 1
    out = Path(sys.argv[1]).resolve()
    if out.exists():
        print('stage_release: refusing to write into an existing folder:', out)
        return 2
    py = Path(arg('--python', str(Path(sys.executable).parent)))
    mingw = arg('--mingw', os.environ.get('CAELUM_MINGW', ''))
    if not mingw:
        print('stage_release: pass --mingw <mingw64 dir> or set CAELUM_MINGW')
        return 1
    rel = Path(arg('--build-dir', str(R / 'caelum' / 'build_release')))
    extra = Path(arg('--extra-dir', str(R / 'caelum' / 'build_aurora' / 'extra')))
    dolrecomp = Path(arg('--dolrecomp', str(R / 'DolRecomp/build/dolrecomp.exe')))
    player = R / 'caelum' / 'player'
    # the release renderer: pso_gfx.dll built with PSO_ENABLE_DEBUG=OFF (tools\build_gfx.bat pso_gfx OFF, copied to
    # build_aurora\extra_release; the development DLL in build_aurora\extra keeps the developer features)
    gfx = Path(arg('--gfx-dll', str(R / 'caelum/build_aurora/extra_release/pso_gfx.dll')))
    for need in (rel / 'CaelumLauncher.exe', rel / 'libcaelum_core.a', rel / 'caelum_res.o', gfx, dolrecomp,
                 py / 'python.exe'):
        if not need.exists():
            print('stage_release: missing', need)
            return 3
    out.mkdir(parents=True)
    # the player-facing part
    copy(rel / 'CaelumLauncher.exe', out / 'Caelum.exe')
    for f in extra.glob('*.dll'):   # gfx POST_BUILD puts them there
        copy(gfx if f.name == 'pso_gfx.dll' else f, out / f.name)
    for f in (R / 'caelum' / 'launcher').iterdir():
        if f.is_file() and '.bak' not in f.name:
            copy(f, out / 'launcher' / f.name)
    # Nothing from player/launcher: its only extra files are title_background.png - the launcher's background cut from
    # the player's own disc at run time (launcher_background.hpp), which must never be distributed - and the retired
    # logo_cardinal.png. The launcher rebuilds the background from the disc in the release folder.
    b = 'builder'
    cmd = ('"{dir}\\%s\\python\\python.exe" "{dir}\\%s\\tools\\caelum_builder.py" "{disc}" "{work}" '
           '--exe "{dir}\\Caelum.exe" --disc-dll "{dir}\\pso_gfx.dll" --compile --toolchain "{dir}\\%s\\toolchain" '
           '--check --player "{dir}" --progress') % (b, b, b)
    (out / 'caelum.ini').write_bytes(('[builder]\r\ncommand=' + cmd + '\r\n').encode('utf-8'))
    # the builder
    B = out / b
    stage_python(py, B / 'python')
    for t in TOOLS:
        copy(R / 'tools' / t, B / 'tools' / t)
    for f in (R / 'caelum' / 'layout_maps').iterdir():
        copy(f, B / 'caelum' / 'layout_maps' / f.name)
    port = R / 'caelum' / 'port'
    for n in ('port.c', 'generated/ports_table.inc', 'generated/leaves_table.inc', 'extra_entries.txt', 'leaf_list.txt'):
        copy(port / n, B / 'caelum' / 'port' / n)
    for f in port.glob('*.h'):
        copy(f, B / 'caelum' / 'port' / f.name)
    # port.h includes the readable-port name headers (tools/port_names.py, port_data_names.py; 2026-12-01); the
    # builder's include path has port/, not port/generated/
    for n in ('guest_names.h', 'guest_data_names.h'):
        copy(port / 'generated' / n, B / 'caelum' / 'port' / n)
    for f in (R / 'caelum' / 'runtime').glob('*.h'):
        copy(f, B / 'caelum' / 'runtime' / f.name)
    for n in ('libcaelum_core.a', 'caelum_res.o'):
        copy(rel / n, B / 'caelum' / 'build_release' / n)
    copy(dolrecomp, B / 'DolRecomp/build/dolrecomp.exe')
    for f in (R / 'DolRecomp/src/core').glob('*.h'):
        copy(f, B / 'DolRecomp/src/core' / f.name)
    for n in ('ApplyPsoEntryPoints.txt', 'ApplyPsoNames.txt'):
        copy(R / 'ghidra_scripts' / n, B / 'ghidra_scripts' / n)
    r = subprocess.run([sys.executable, str(R / 'tools' / 'make_toolchain.py'), mingw, str(B / 'toolchain')],
                       capture_output=True, text=True)
    print(r.stdout.strip())
    if r.returncode != 0:
        print(r.stderr[-400:])
        return 4
    # the release id (updater): a digest of every file the builder uses, so any update that changes what the game exe
    # is made from (code, data, scripts, toolchain) gets a new id; the launcher rebuilds when the game's build stamp
    # carries another id (the builder then redoes only the stages whose inputs changed)
    h = hashlib.sha256()
    for p in sorted(B.rglob('*')):
        if p.is_file():
            h.update(p.relative_to(B).as_posix().encode() + b'\0')
            with p.open('rb') as f:
                for blk in iter(lambda: f.read(1 << 20), b''):
                    h.update(blk)
    rid = h.hexdigest()[:16]
    version = arg('--version', 'dev')
    (B / 'release.json').write_text(json.dumps(dict(release_id=rid, version=version,
                                                    staged=time.strftime('%Y-%m-%d %H:%M:%S')), indent=1), encoding='utf-8')
    print('stage_release: release id', rid, 'version', version)
    # licences (pso_ep3_licensing.md): Caelum is GPL v3 (COPYING); every shipped component's licence text and
    # licenses/THIRD_PARTY_NOTICES.md, assembled by tools/make_licenses.py
    lic = R / 'caelum' / 'licenses'
    r = subprocess.run([sys.executable, str(R / 'tools' / 'make_licenses.py')], capture_output=True, text=True,
                       env=dict(os.environ, CAELUM_WIN_PYTHON=str(py)))   # the shipped Python's LICENSE.txt
    print(r.stdout.strip())
    if r.returncode != 0:
        print(r.stderr[-400:])
        return 5
    for f in lic.iterdir():
        if f.is_file():
            copy(f, out / 'licenses' / f.name)
    copy(lic / 'GPL-3.0.txt', out / 'COPYING.txt')
    # the main README (work folder caelum/README.md; the repository keeps it at its root)
    readme = R / 'caelum' / 'README.md'
    copy(readme if readme.is_file() else R / 'README.md', out / 'README.md')
    # the RecompLauncher manifest (work folder caelum/recomplauncher.json; the repository keeps it at its root)
    man = R / 'caelum' / 'recomplauncher.json'
    copy(man if man.is_file() else R / 'recomplauncher.json', out / 'recomplauncher.json')
    size = sum(p.stat().st_size for p in out.rglob('*') if p.is_file())
    print(f'stage_release: {out} - {size / 1e6:.0f} MB, {sum(1 for p in out.rglob("*") if p.is_file())} files')
    if '--zip' in sys.argv:
        zp = out.parent / f'caelum-{version}-windows-x64.zip'
        with zipfile.ZipFile(zp, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for p in sorted(out.rglob('*')):
                if p.is_file():
                    z.write(p, 'Caelum/' + p.relative_to(out).as_posix())
        print(f'stage_release: {zp} - {zp.stat().st_size / 1e6:.0f} MB')
    return 0


if __name__ == '__main__':
    sys.exit(main())
