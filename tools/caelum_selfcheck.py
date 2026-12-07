"""caelum_selfcheck.py - builder step 5: after building, check the new game exe before the player starts it
(pso_ep3_builder_plan.md section 3, step 5).

    python tools/caelum_selfcheck.py <Caelum.exe> <disc image> [--table FILE] [--frames N] [--player DIR] [--keep]
    python tools/caelum_selfcheck.py --make-table <Caelum.exe> <disc image> <out.json> [--frames N] [--player DIR]

A cold boot of the player's own disc in a private folder: the exe hard-linked beside the DLLs of the player folder,
its own caelum.ini (the disc, a small window, no network), an empty memory-card folder (the player's saves are
never touched), the deterministic clock, no audio, no pacing, no launcher; it stops at frame N (default 600) and logs
one GX digest per frame. The digests must equal the shipped table of that disc's region, made on our side with our
own exe (`--make-table`; the table holds digests only). Exit 0 = identical; 1 = a frame differs (the first is reported);
2 = the run failed. Release builds can run it (no save states needed).
"""
import configparser, hashlib, json, os, shutil, subprocess, sys, tempfile, time
from pathlib import Path

R = Path(__file__).resolve().parents[1]
TABLES = R / 'caelum' / 'layout_maps'


WINDOWS = os.name == 'nt'
EXE_NAME = 'Caelum.exe' if WINDOWS else 'Caelum'           # the game exe inside the private test player folder
GFX_LIB = 'pso_gfx.dll' if WINDOWS else 'pso_gfx.so'
LIB_GLOB = '*.dll' if WINDOWS else '*.so*'


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def boot(exe, disc, frames, player_dir, keep):
    # inside the project's temp/ in development; in a release the builder points TMP at <work>/tmp, never the system
    # temp folder (portable rule 2026-11-23); standalone in a release: <builder>/temp
    base = R / 'temp' if (R / 'temp').is_dir() else Path(os.environ.get('TMP') or (R / 'temp'))
    if not str(base).lower().startswith(str(R.parent).lower()):
        base = R / 'temp'
    base.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='caelum_check_', dir=str(base)))
    try:
        player = work / 'player'
        player.mkdir()
        for p in Path(player_dir).glob(LIB_GLOB):
            os.link(p, player / p.name)
        os.link(exe, player / EXE_NAME)
        if (Path(player_dir) / 'launcher').is_dir():
            shutil.copytree(Path(player_dir) / 'launcher', player / 'launcher', copy_function=os.link)
        card = work / 'card'
        card.mkdir()
        cfg = configparser.ConfigParser()
        src_ini = Path(player_dir) / 'caelum.ini'
        if not src_ini.exists():
            src_ini = Path(player_dir) / 'pso_recomp.ini'     # a player folder from before 2026-11-29
        if src_ini.exists():
            cfg.read(src_ini, encoding='utf-8')
        for sec in ('general', 'video', 'network', 'gameplay'):
            if not cfg.has_section(sec):
                cfg.add_section(sec)
        cfg['general']['disc'] = str(disc)
        # The reference tables are English. The launcher writes [general] language from the OS language on first run,
        # and on the multilingual PAL disc a German, French or Spanish game differs from frame 1 on (two players'
        # first PAL builds failed this way; USA and Japan ignore a language their disc lacks). The check always runs
        # in English; the player's own setting is untouched.
        cfg['general']['language'] = 'en'
        cfg['network'] = {'dns': '127.0.0.1', 'server': ''}
        for k, v in {'fullscreen': '0', 'width': '1280', 'height': '720', 'backend': '1', 'widescreen': '0',
                     'show_stats': '0'}.items():
            cfg['video'][k] = v
        cfg['gameplay']['skip_intro'] = '0'
        with (player / 'caelum.ini').open('w', encoding='utf-8') as f:
            cfg.write(f, space_around_delimiters=False)
        (work / 'empty.net').write_bytes(b'NREC\0\0\0\1')
        gx = work / 'gx.txt'
        env = {k: v for k, v in os.environ.items() if not k.startswith('PSO_')}
        env.update(PSO_DET_CLOCK='1', PSO_LIVE_PAD='0', PSO_RESET_BOOT='1', PSO_CONSOLE='1', PSO_SKIP_INTRO='0',
                   PSO_NET_REPLAY=str(work / 'empty.net'), PSO_HOST_CARD=str(card), PSO_CARD_B_DIR=str(work / 'card_b'),
                   PSO_AUDIO_STUB='1', PSO_WIDESCREEN='0', PSO_WINDOW_SIZE='1280x720', PSO_GFX_PACE='0',
                   PSO_EXIT_FRAME=str(frames), PSO_GXLOG=str(gx))
        try:
            sys.path.insert(0, str(R / 'tools'))
            import nofocus                          # our dev machines: the hidden test desktop
            start = nofocus.popen
        except Exception:
            start = subprocess.Popen
        with (work / 'run.txt').open('wb') as log:
            proc = start([str(player / EXE_NAME), '--card-dir', str(card)], cwd=player, env=env, stdout=log,
                         stderr=subprocess.STDOUT)
            try:
                # CAELUM_SELFCHECK_TIMEOUT (seconds): a longer limit for slow test setups (an arm64 build under QEMU)
                proc.wait(timeout=int(os.environ.get('CAELUM_SELFCHECK_TIMEOUT') or 0) or max(120, frames // 2))
            except subprocess.TimeoutExpired:
                proc.kill()                         # never leave a test process running
                proc.wait()
                return None, 'timeout', work
        digests = gx.read_text(encoding='utf-8', errors='replace').splitlines() if gx.exists() else []
        return digests, proc.returncode, work
    finally:
        if not keep:
            shutil.rmtree(work, ignore_errors=True)


def region_of(exe, disc, player_dir):
    env = dict(os.environ, PSO_DISC_DLL=str(Path(player_dir) / GFX_LIB))
    r = subprocess.run([str(exe), '--identify', str(disc)], capture_output=True, text=True, env=env)
    for k, v in (('PAL (Europe)', 'pal'), ('NTSC-U (USA)', 'usa'), ('NTSC-J (Japan)', 'jpn')):
        if f'build={k}' in r.stdout:
            return v
    return None


def main():
    a = sys.argv[1:]
    frames = int(arg('--frames', '600'))
    player_dir = arg('--player', str(R / 'caelum' / 'player'))
    keep = '--keep' in a
    if a and a[0] == '--make-table':
        exe, disc, out = Path(a[1]).resolve(), Path(a[2]), Path(a[3])
        region = region_of(exe, disc, player_dir)
        d, code, _ = boot(exe, disc, frames, player_dir, keep)
        if not d or len(d) < frames - 1:
            print('selfcheck: reference run failed', code, len(d or []))
            return 2
        out.write_text(json.dumps(dict(region=region, frames=len(d), exe_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),
                                       digests=d), indent=0), encoding='utf-8')
        print(f'selfcheck: table {out} ({region}, {len(d)} frames)')
        return 0
    if len(a) < 2:
        print(__doc__)
        return 2
    exe, disc = Path(a[0]).resolve(), Path(a[1])
    region = region_of(exe, disc, player_dir)
    table = Path(arg('--table', str(TABLES / f'selfcheck_{region}.json')))
    if not region or not table.exists():
        print('selfcheck: no table for this disc', region, table)
        return 2
    want = json.loads(table.read_text(encoding='utf-8'))['digests']
    n = min(len(want), frames)                  # frames to compare
    t = time.time()
    got, code, _ = boot(exe, disc, n + 1, player_dir, keep)   # an exit at frame N logs N - 1 digests
    if got is None:
        print(f'selfcheck: the game did not finish its check run ({code})')
        return 2
    bad = next((i for i in range(min(n, len(got))) if got[i] != want[i]), None)
    if bad is None and len(got) >= n:
        print(f'selfcheck: OK - {n} frames identical to the reference ({region}, {time.time() - t:.0f} s)')
        return 0
    print(f'selfcheck: FAILED - frame {bad if bad is not None else len(got)} differs from the reference '
          f'({len(got)} of {n} frames run, {region})')
    return 1


if __name__ == '__main__':
    sys.exit(main())
