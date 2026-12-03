"""stage_release_linux.py - the Linux twin of stage_release.py: lay out a Linux player release folder (launcher, renderer,
builder) and optionally its zip. Runs inside Linux (WSL), from the synced tree (~/caelum/src/tools):

    python3 tools/stage_release_linux.py <out dir> --python DIR --toolchain DIR [--version v0.1.0] [--zip]
        [--launcher ~/caelum/build_release/CaelumLauncher] [--core ~/caelum/build_release/libcaelum_core.a]
        [--gfx ~/caelum/build_gfx_release/extra/pso_gfx.so] [--dolrecomp ~/caelum/build_dolrecomp/dolrecomp]
        [--arch aarch64]

--python     the unpacked portable CPython (python-build-standalone install_only_stripped, x86_64-unknown-linux-gnu);
             staged pruned, with bin/python3 a plain file (zips carry no symlinks)
--toolchain  the pruned GCC from tools/make_toolchain_linux.py (its manifest = caelum/layout_maps/
             toolchain_manifest_linux.json, checked here)
--zip        also write caelum-<version>-linux-x86_64.zip beside the folder (top folder 'Caelum'; file modes kept, so
             Caelum, pso_gfx.so, python3, gcc ... stay executable) - the asset the updater picks on Linux x86_64
--arch      aarch64: the Linux arm64 release (default inputs from the *_a64 trees, the native arm64 GCC of
             tools/linux_native_tc_a64.sh + make_toolchain_linux.py --arch aarch64, manifest
             toolchain_manifest_linux_aarch64.json, Python aarch64-unknown-linux-gnu) -> caelum-<version>-linux-arm64.zip

<out>/ as on Windows (stage_release.py), with Linux names: Caelum (the launcher, no game code), pso_gfx.so (debug info
stripped), launcher/, caelum.ini ([builder] command), builder/ (python/, tools/, caelum/..., DolRecomp/build/
dolrecomp, ghidra_scripts/, toolchain/, release.json), COPYING.txt, licenses/. Refuses to write into an existing folder.
"""
import hashlib, json, os, shutil, stat, subprocess, sys, time, zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage_release                                    # TOOLS list, the shared layout
R = stage_release.R
H = Path.home() / 'caelum'
PY_SKIP = {'test', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'lib2to3', 'pydoc_data', '__pycache__', 'venv',
           'unittest', 'sqlite3', 'curses', 'dbm', 'xmlrpc', 'wsgiref', 'site-packages', 'config-3.13-x86_64-linux-gnu',
           'config-3.13-aarch64-linux-gnu'}
ARCHES = {   # --arch: build-tree suffix, toolchain manifest, strip tool, release platform, zip name part
    'x86_64': ('', 'toolchain_manifest_linux.json', 'strip', 'linux-x86_64', 'linux-x86_64'),
    'aarch64': ('_a64', 'toolchain_manifest_linux_aarch64.json', str(H / 'a64' / 'tc' / 'bin' / 'aarch64-linux-strip'),
                'linux-aarch64', 'linux-arm64'),
}


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def stage_python(src, out):
    """the portable CPython without tests, Tk, pip, headers and static libraries; bin/python3 a plain file"""
    real = (src / 'bin' / 'python3').resolve()
    copy(real, out / 'bin' / 'python3')
    for f in (src / 'lib').iterdir():
        # bin/python3 has the interpreter built in (no libpython in its ldd): the libpython*.so copies are only for
        # embedding, 62 MB unused here
        if f.is_file() and f.suffix != '.a' and not f.name.startswith(('libtcl', 'libtk', 'libpython')):
            copy(f.resolve(), out / 'lib' / f.name)
    lib = next((src / 'lib').glob('python3.*'))
    for p in sorted(lib.rglob('*')):
        rel = p.relative_to(lib)
        if p.is_dir() or any(part in PY_SKIP for part in rel.parts) or p.suffix in ('.pyc', '.a'):
            continue
        # _dbm holds Berkeley DB 6.0.19 (AGPL-3.0 / Sleepycat); nothing in the builder uses dbm
        if rel.parts[0] == 'lib-dynload' and p.name.startswith(('_tkinter', '_sqlite3', '_curses', '_test', 'xx', '_dbm')):
            continue
        copy(p, out / 'lib' / lib.name / rel)
    for n in ('LICENSE.txt',):
        if (lib / n).is_file():
            copy(lib / n, out / n)


def zip_folder(folder, zp):
    with zipfile.ZipFile(zp, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for p in sorted(folder.rglob('*')):
            if p.is_symlink():   # the toolchain's folder symlinks: stored as links (caelum_update.py recreates them)
                info = zipfile.ZipInfo('Caelum/' + p.relative_to(folder).as_posix())
                info.external_attr = (stat.S_IFLNK | 0o777) << 16
                info.create_system = 3   # Unix, so unzip tools read the mode
                z.writestr(info, os.readlink(p))
            elif p.is_file():
                info = zipfile.ZipInfo.from_file(p, 'Caelum/' + p.relative_to(folder).as_posix())
                info.external_attr = (stat.S_IMODE(p.stat().st_mode) | stat.S_IFREG) << 16   # caelum_update keeps modes
                info.compress_type = zipfile.ZIP_DEFLATED
                with p.open('rb') as f:
                    z.writestr(info, f.read(), compresslevel=6)


def main():
    if len(sys.argv) < 2 or sys.argv[1].startswith('--') or '--python' not in sys.argv or '--toolchain' not in sys.argv:
        print(__doc__)
        return 1
    out = Path(sys.argv[1]).resolve()
    if out.exists():
        print('stage_release_linux: refusing to write into an existing folder:', out)
        return 2
    out.parent.mkdir(parents=True, exist_ok=True)
    probe = out.parent / '.Caelum_Case_Probe'   # the toolchain has headers that differ only in case (xt_DSCP.h /
    probe.write_text('')                        # xt_dscp.h): staged on a case-insensitive folder (e.g. a Windows
    folded = (out.parent / '.caelum_case_probe').exists()   # drive in WSL) they collide and the builder's
    probe.unlink()                              # manifest check refuses the toolchain (2026-11-30)
    if folded:
        print('stage_release_linux: the output folder is on a case-insensitive file system - stage on a Linux one:', out)
        return 2
    py, tc = Path(arg('--python', '')), Path(arg('--toolchain', ''))
    arch = arg('--arch', 'x86_64')
    if arch not in ARCHES:
        print('stage_release_linux: --arch must be one of', ', '.join(ARCHES))
        return 1
    sfx, manifest_name, strip_tool, platform, zip_tag = ARCHES[arch]
    launcher = Path(arg('--launcher', str(H / ('build_release' + sfx) / 'CaelumLauncher')))
    core = Path(arg('--core', str(H / ('build_release' + sfx) / 'libcaelum_core.a')))
    gfx = Path(arg('--gfx', str(H / ('build_gfx_release' + sfx) / 'extra' / 'pso_gfx.so')))
    dolrecomp = Path(arg('--dolrecomp', str(H / ('build_dolrecomp' + sfx) / 'dolrecomp')))
    manifest = R / 'caelum' / 'layout_maps' / manifest_name
    for need in (launcher, core, gfx, dolrecomp, py / 'bin' / 'python3', tc, manifest):
        if not need.exists():
            print('stage_release_linux: missing', need)
            return 3
    import make_toolchain
    m, bad = make_toolchain.check(tc, manifest)
    if bad:
        print(f'stage_release_linux: the toolchain {tc} does not match {manifest.name} ({len(bad)} files, e.g. {bad[0]})')
        return 4
    out.mkdir(parents=True)
    # the player-facing part
    copy(launcher, out / 'Caelum')
    copy(gfx, out / 'pso_gfx.so')
    subprocess.run([strip_tool, '--strip-debug', str(out / 'pso_gfx.so')], check=True)   # 280 MB of debug info
    for f in (R / 'caelum' / 'launcher').iterdir():
        if f.is_file() and '.bak' not in f.name and f.name != 'title_background.png':   # never the disc's own art
            copy(f, out / 'launcher' / f.name)
    b = 'builder'
    cmd = ('"{dir}/%s/python/bin/python3" "{dir}/%s/tools/caelum_builder.py" "{disc}" "{work}" '
           '--exe "{dir}/Caelum" --disc-dll "{dir}/pso_gfx.so" --compile --toolchain "{dir}/%s/toolchain" '
           '--manifest "{dir}/%s/caelum/layout_maps/%s" '
           '--check --player "{dir}" --progress') % (b, b, b, b, manifest_name)
    (out / 'caelum.ini').write_text('[builder]\ncommand=' + cmd + '\n', encoding='utf-8')
    # the builder
    B = out / b
    stage_python(py, B / 'python')
    for t in stage_release.TOOLS:
        copy(R / 'tools' / t, B / 'tools' / t)
    for f in (R / 'caelum' / 'layout_maps').iterdir():
        copy(f, B / 'caelum' / 'layout_maps' / f.name)
    port = R / 'caelum' / 'port'
    for n in ('port.c', 'generated/ports_table.inc', 'generated/leaves_table.inc', 'extra_entries.txt', 'leaf_list.txt'):
        copy(port / n, B / 'caelum' / 'port' / n)
    for f in port.glob('*.h'):
        copy(f, B / 'caelum' / 'port' / f.name)
    for n in ('guest_names.h', 'guest_data_names.h'):   # port.h includes them (as on Windows, stage_release.py)
        copy(port / 'generated' / n, B / 'caelum' / 'port' / n)
    for f in (R / 'caelum' / 'runtime').glob('*.h'):
        copy(f, B / 'caelum' / 'runtime' / f.name)
    copy(core, B / 'caelum' / 'build_release' / 'libcaelum_core.a')
    copy(dolrecomp, B / 'DolRecomp' / 'build' / 'dolrecomp')
    for f in (R / 'DolRecomp/src/core').glob('*.h'):
        copy(f, B / 'DolRecomp/src/core' / f.name)
    for n in ('ApplyPsoEntryPoints.txt', 'ApplyPsoNames.txt'):
        copy(R / 'ghidra_scripts' / n, B / 'ghidra_scripts' / n)
    shutil.copytree(tc, B / 'toolchain', symlinks=True)   # keep its folder symlinks (make_toolchain_linux.py)
    # empty folders matter too (ld finds libgcc_s.so through x86_64-buildroot-linux-gnu/lib/../lib64), and zips and
    # unzip tools drop empty folders: each one gets a .keep file
    for d in sorted((B / 'toolchain').rglob('*')):
        if d.is_dir() and not d.is_symlink() and not any(d.iterdir()):
            (d / '.keep').write_bytes(b'')
    print(f'[toolchain] {m["gcc_version"]} - {len(m["files"])} files verified')
    # the release id: a digest of every builder file (as on Windows)
    h = hashlib.sha256()
    for p in sorted(B.rglob('*')):
        if p.is_file():
            h.update(p.relative_to(B).as_posix().encode() + b'\0')
            with p.open('rb') as f:
                for blk in iter(lambda: f.read(1 << 20), b''):
                    h.update(blk)
    rid = h.hexdigest()[:16]
    version = arg('--version', 'dev')
    (B / 'release.json').write_text(json.dumps(dict(release_id=rid, version=version, platform=platform,
                                                    staged=time.strftime('%Y-%m-%d %H:%M:%S')), indent=1), encoding='utf-8')
    print('stage_release_linux: release id', rid, 'version', version)
    # licences: caelum/licenses_linux, made on Windows by `tools/make_licenses.py --linux` (it reads the Windows
    # dependency trees and _fetched/linux; pso_ep3_licensing.md section 5) and copied here by the repository / sync
    lic = R / 'caelum' / ('licenses_linux_aarch64' if arch == 'aarch64' else 'licenses_linux')
    if not (lic / 'THIRD_PARTY_NOTICES.md').is_file():
        print('stage_release_linux: no', lic / 'THIRD_PARTY_NOTICES.md', '- run tools/make_licenses.py --linux',
              '--arch aarch64' if arch == 'aarch64' else '', 'first')
        return 5
    if '--no-licences' in sys.argv:     # test staging without notices: such a folder must not be published
        (out / 'NOT_FOR_DISTRIBUTION.txt').write_text('Test staging without licence notices.\n', encoding='utf-8')
    else:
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
    print(f'stage_release_linux: {out} - {size / 1e6:.0f} MB, {sum(1 for p in out.rglob("*") if p.is_file())} files')
    if '--zip' in sys.argv:
        zp = out.parent / f'caelum-{version}-{zip_tag}.zip'
        zip_folder(out, zp)
        print(f'stage_release_linux: {zp} - {zp.stat().st_size / 1e6:.0f} MB')
    return 0


if __name__ == '__main__':
    sys.exit(main())
