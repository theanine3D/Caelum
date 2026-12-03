"""caelum_builder.py - builder step 2c: from the player's disc image to the generated C the exe is compiled from
(pso_ep3_builder_step2_plan.md section 6; step 4 compiles the result).

    python tools/caelum_builder.py <disc image> <work dir> [--exe Caelum.exe] [--disc-dll pso_gfx.dll]
                                   [--dolrecomp dolrecomp(.exe)] [--maps DIR] [--jobs N] [--keep] [--fresh]

--fresh: every stage again - the stage records, <work>/obj and <work>/stripped are removed first.

Stages (each one records what it was made from in <work dir>/builder_state.json, so a rerun skips stages that are
done and redoes a stage whose inputs changed - an interrupted run resumes):

  1 identify   Caelum.exe --extract-dol: which disc, and PsoV3.dol of a supported one          -> source.dol
  2 layout     PAL disc: the DOL as it is; USA / Japan: tools/builder_text.py rebuild with
               caelum/layout_maps/layout_<region>.json (text digest checked)                     -> pal_layout.dol
  3 recompile  DolRecomp on the PAL-layout DOL (into generated.tmp, renamed when complete)       -> generated/
  4 entries    tools/port_entries.py --chunks generated/chunks (the readable ports' entry checks)
  5 leaves     tools/leafgen.py --only-file caelum/port/leaf_list.txt --dol pal_layout.dol    -> leaves/
  6 compile    (--compile) tools/caelum_compile.py: strip, compile, link with the prebuilt core  -> CaelumGame.exe
  7 check      (--compile --check) tools/caelum_selfcheck.py: 600-frame cold boot vs the region's digest table

The result, <work dir>/generated and <work dir>/leaves, is what CMake compiles (PSO_GEN_DIR_OVERRIDE /
PSO_LEAVES_DIR_OVERRIDE); on a PAL disc it is byte-identical to
DolRecomp/pso_output/generated. Space: about 240 MB; --keep keeps the intermediate DOLs (5 MB each), otherwise they
are deleted at the end. Windows today (Caelum.exe and dolrecomp.exe); the Linux path needs a Linux Caelum build for
stage 1 (plan: Modkit / runtime rule - every feature on both).
"""
import hashlib, json, os, shutil, subprocess, sys, time
GAME = 'CaelumGame.exe' if os.name == 'nt' else 'CaelumGame'   # the built game executable
from pathlib import Path

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / 'tools'))
import builder_text

REGION_OF_BUILD = {'NTSC-U (USA)': 'usa', 'NTSC-J (Japan)': 'jpn', 'PAL (Europe)': 'pal'}


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def main():
    if len(sys.argv) < 3 or sys.argv[1].startswith('--'):
        print(__doc__)
        return 1
    image, work = sys.argv[1], Path(sys.argv[2]).resolve()
    exe = arg('--exe', str(R / 'caelum' / 'build_o1s' / ('Caelum.exe' if os.name == 'nt' else 'Caelum')))
    dll = arg('--disc-dll', '')
    dolrecomp = arg('--dolrecomp', str(R / 'DolRecomp' / 'build' / ('dolrecomp.exe' if os.name == 'nt' else 'dolrecomp')))
    maps = Path(arg('--maps', str(R / 'caelum' / 'layout_maps')))
    jobs = arg('--jobs', str(max(1, (os.cpu_count() or 2) - 1)))
    keep = '--keep' in sys.argv
    progress = '--progress' in sys.argv          # machine-readable lines for the launcher's build page
    sys.stdout.reconfigure(line_buffering=True)

    def prog(*fields):
        """@stage <name> start|done|skip, @step <name> <n> <total>, @error <stage> <text>, @done <exe>"""
        if progress:
            print('@' + ' '.join(str(f) for f in fields), flush=True)

    def fail(stage_name, code, text):
        print(text)
        prog('error', stage_name, text.replace('\n', ' '))
        return code
    work.mkdir(parents=True, exist_ok=True)
    # portable (user rule 2026-11-23): nothing outside the install folder - every temporary file of the builder and of
    # its children (GCC's intermediate files, Python's tempfile, the self-check's private folder) goes to <work>/tmp
    tmp = work / 'tmp'
    if tmp.is_dir() and tmp.parent == work:
        shutil.rmtree(tmp, ignore_errors=True)   # what a cancelled run left (RecompLauncher ends the whole tree)
    tmp.mkdir(exist_ok=True)
    for k in ('TMP', 'TEMP', 'TMPDIR'):
        os.environ[k] = str(tmp)
    import tempfile
    tempfile.tempdir = str(tmp)
    state_path = work / 'builder_state.json'
    if '--fresh' in sys.argv:
        # every stage again (the launcher's Options > "Rebuild the game at the next start"): forget the stage records
        # and drop the compiled objects and stripped copies, so nothing of an earlier build is reused. Only these
        # fixed sub-folders of the work folder are removed.
        if state_path.exists():
            state_path.unlink()
        for d in (work / 'obj', work / 'stripped'):
            if d.is_dir() and d.parent == work:
                shutil.rmtree(d)
        print('[fresh] earlier stage records and objects removed - every stage runs again')
    state = json.loads(state_path.read_text(encoding='utf-8')) if state_path.exists() else {}

    def save():
        state_path.write_text(json.dumps(state, indent=1), encoding='utf-8')

    def stage(name, key):
        """True when the stage must run (not done, or made from other inputs); clears the later stages then"""
        done = state.get(name)
        if done and done.get('key') == key:
            print(f'[{name}] done earlier - skipped')
            prog('stage', name, 'skip')
            return False
        prog('stage', name, 'start')
        order = ['identify', 'layout', 'recompile', 'entries', 'leaves']
        for later in order[order.index(name):]:
            state.pop(later, None)
        save()
        return True

    t0 = time.time()
    # 1 identify + extract
    src = work / 'source.dol'
    st = os.stat(image)
    key1 = f'{os.path.abspath(image)}|{st.st_size}|{int(st.st_mtime)}'
    if stage('identify', key1) or not src.exists():
        env = dict(os.environ)
        if dll:
            env['PSO_DISC_DLL'] = dll
        r = subprocess.run([exe, '--extract-dol', image, str(src)], capture_output=True, text=True, env=env)
        print(r.stdout.strip())
        if r.returncode != 0:
            reason = (r.stdout.strip().splitlines() or [''])[0].replace('extract-dol: ', '')
            return fail('identify', 2, f'[identify] this disc cannot be used (code {r.returncode}): {reason} '
                                       f'{r.stderr.strip()}')
        build = next((b for b in REGION_OF_BUILD if f'build {b}' in r.stdout), None)
        state['identify'] = dict(key=key1, build=build, dol_sha256=sha(src))
        save()
        prog('stage', 'identify', 'done')
    region = REGION_OF_BUILD[state['identify']['build']]
    print(f'[identify] {state["identify"]["build"]} disc')

    # 2 PAL layout
    pal = work / 'pal_layout.dol'
    mp_path = maps / f'layout_{region}.json'
    key2 = state['identify']['dol_sha256'] + '|' + (sha(mp_path) if region != 'pal' else 'pal')
    if stage('layout', key2) or not pal.exists():
        if region == 'pal':
            shutil.copyfile(src, pal)
            print('[layout] PAL disc: the DOL is used as it is')
        else:
            mp = json.loads(mp_path.read_text(encoding='utf-8'))
            b = src.read_bytes()
            if len(b) != mp['source_dol_size'] or f'{builder_text.fnv1a64(b):016X}' != mp['source_dol_fnv1a64']:
                return fail('layout', 3, '[layout] the disc\'s PsoV3.dol does not match the layout map')
            dol, dig = builder_text.rebuild(b, mp)
            if dig != mp['text_sha256']:
                return fail('layout', 3, '[layout] rebuilt text digest mismatch')
            pal.write_bytes(dol)
            print(f'[layout] PAL-layout text rebuilt from the {region.upper()} DOL '
                  f'({len(mp["funcs"])} functions, {len(mp["stubs"])} stubs for the readable ports), digest ok')
        state['layout'] = dict(key=key2, dol_sha256=sha(pal))
        save()
        prog('stage', 'layout', 'done')

    # 3 recompile - also redone when the port data changes (an update that adds or drops ports): stage 4 then patches a
    # fresh tree, never one that still carries the old entry checks (DolRecomp takes seconds)
    gen, tmp = work / 'generated', work / 'generated.tmp'
    porttable = R / 'caelum' / 'port' / 'generated' / 'ports_table.inc'
    extra = R / 'caelum' / 'port' / 'extra_entries.txt'
    portdata = sha(porttable) + '|' + (sha(extra) if extra.exists() else '')
    key3 = state['layout']['dol_sha256'] + '|' + sha(dolrecomp) + '|' + portdata
    free = shutil.disk_usage(work).free
    if free < 1_000_000_000 and not (gen / 'generated.h').exists():
        return fail('recompile', 9, f'[space] {free // 1_000_000} MB free on the build drive - the build needs about '
                                    f'1000 MB (generated C, stripped copies, objects)')
    if stage('recompile', key3) or not (gen / 'generated.h').exists():
        for d in (gen, tmp):
            if d.exists() and d.parent == work:            # our own output folders only
                shutil.rmtree(d)
        t = time.time()
        r = subprocess.run([dolrecomp, '--gamecube', f'-j{jobs}', str(pal), str(tmp)], capture_output=True, text=True)
        if r.returncode != 0 or not (tmp / 'generated' / 'generated.h').exists():
            return fail('recompile', 4, '[recompile] DolRecomp failed: ' + (r.stderr or r.stdout)[-500:])
        (tmp / 'generated').rename(gen)
        tmp.rmdir()
        n = len(list((gen / 'chunks').glob('*.c')))
        print(f'[recompile] DolRecomp: {n} chunk files in {time.time() - t:.1f} s')
        state['recompile'] = dict(key=key3, chunks=n)
        save()
        prog('stage', 'recompile', 'done')

    # 4 entry checks for the readable ports
    key4 = state['recompile']['key'] + '|' + portdata
    if stage('entries', key4):
        r = subprocess.run([sys.executable, str(R / 'tools' / 'port_entries.py'), '--chunks', str(gen / 'chunks')],
                           capture_output=True, text=True)
        if r.returncode != 0:
            return fail('entries', 5, '[entries] port_entries failed: ' + r.stdout[-300:] + r.stderr[-300:])
        added = r.stdout.count('entry check added')
        print(f'[entries] {added} entry checks added')
        state['entries'] = dict(key=key4, added=added)
        save()
        prog('stage', 'entries', 'done')

    # 5 leaf ports: the machine-translated leaves regenerated from the PAL-layout DOL (builder plan step 3)
    leaves = work / 'leaves'
    llist = R / 'caelum' / 'port' / 'leaf_list.txt'
    key5 = (state['layout']['dol_sha256'] + '|' + sha(llist) + '|' + sha(R / 'tools' / 'leafgen.py') + '|' +
            sha(porttable))
    if stage('leaves', key5) or not (leaves / 'leaves_table.inc').exists():
        if not pal.exists():
            return fail('leaves', 6, '[leaves] the PAL-layout DOL is gone - rerun with the layout stage cleared')
        r = subprocess.run([sys.executable, str(R / 'tools' / 'leafgen.py'), '--only-file', str(llist), '--dol', str(pal),
                            '--out', str(leaves)], capture_output=True, text=True)
        want = sum(1 for l in open(llist, encoding='utf-8') if l.split('#')[0].strip())
        got = (leaves / 'leaves_table.inc').read_text(encoding='utf-8').count(', port_leaf_')             if (leaves / 'leaves_table.inc').exists() else 0
        if r.returncode != 0 or got != want:
            return fail('leaves', 6, f'[leaves] leafgen failed or incomplete: {got} of {want} ' + r.stderr[-300:])
        print(f'[leaves] {got} leaf ports regenerated')
        state['leaves'] = dict(key=key5, leaves=got)
        save()
        prog('stage', 'leaves', 'done')

    # 6 compile (builder step 4b): strip, compile, link -> <work>/Caelum.exe; objects are reused on a rerun
    if '--compile' in sys.argv:
        cmd = [sys.executable, str(R / 'tools' / 'caelum_compile.py'), str(work), '--jobs', jobs] + (['--every-chunk'] if progress else [])
        for opt in ('--core', '--res', '--spec', '--gcc', '--headers', '--toolchain', '--manifest'):
            if opt in sys.argv:
                cmd += [opt, arg(opt, '')]
        prog('stage', 'compile', 'start')
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        tail = []
        for line in p.stdout:                       # live: the launcher shows chunk n of N
            line = line.rstrip()
            tail = (tail + [line])[-20:]
            if line.startswith('[compile] ') and ' of ' in line:
                n_of = line.split()[1:4]            # ['n', 'of', 'N']
                prog('step', 'compile', n_of[0], n_of[2])
                continue
            if line.startswith(('[strip]', '[link]', 'compile:', '[toolchain]')) or 'FAILED' in line:
                print(line)
        if p.wait() != 0:
            return fail('compile', 7, '[compile] failed: ' + ' | '.join(tail[-5:]))
        prog('stage', 'compile', 'done')
        # 7 check (builder step 5): a short deterministic cold boot of the player's disc, GX digests vs the shipped table
        if '--check' in sys.argv:
            prog('stage', 'check', 'start')
            cmd = [sys.executable, str(R / 'tools' / 'caelum_selfcheck.py'), str(work / GAME), image]
            if '--player' in sys.argv:
                cmd += ['--player', arg('--player', '')]
            r = subprocess.run(cmd, capture_output=True, text=True)
            last = (r.stdout.strip().splitlines() or ['no output'])[-1]
            print('[check]', last)
            if r.returncode != 0:
                return fail('check', 8, '[check] ' + last)
            prog('stage', 'check', 'done')

    if not keep:
        for f in (src, pal):
            if f.exists() and f.parent == work:
                f.unlink()
        # a rerun re-extracts them; the stage keys stay valid
    print(f'builder: done in {time.time() - t0:.1f} s - generated C in {gen}')
    prog('done', work / GAME if '--compile' in sys.argv else gen)
    return 0


if __name__ == '__main__':
    sys.exit(main())
