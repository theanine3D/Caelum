"""Check the readable core against REAL battle states (session 27).

    python tools/snapcheck.py [folder or save-state files ...] [-v]

Runs pso_recomp's pso_snap_cli (core/snap_cli.c) over recomp save states - by default every
state in the PSO_STATES folder (default: pso_states next to tools/) - and totals its checks:
the core's live-card accessors (pso_livecard.h), definition-record accessors (pso_card.h),
the Story Character HP rule (pso_sc_effective_hp), the destroyed flag and the status-slot
duration forms (pso_status.h), all against the live cards of the battle in each state.
States outside a battle (no card server) are skipped. The expected values come from the game
itself, not from Python written from the same reading of the decompile - this caught the wrong
card-type enum / cost / species fields in pso_card.h on its first run.

Exit code 0 when every check passes (or nothing could be checked), 1 on any failure.
-v prints every live card.
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
STATES = os.environ.get('PSO_STATES', os.path.join(ROOT, 'pso_states'))


def find_cli():
    for build in ('build_o1s', 'build', 'build_o1'):
        for name in ('pso_snap_cli.exe', 'pso_snap_cli'):
            p = os.path.join(ROOT, 'caelum', build, name)
            if os.path.exists(p):
                return p
    return None


def is_state(path):
    if not os.path.isfile(path):
        return False
    with open(path, 'rb') as f:
        return f.read(8) in (b'PSOSNAP1', b'PSOSNAP2')


def main(argv):
    verbose = '-v' in argv
    args = [a for a in argv if a != '-v']
    paths = []
    for a in args or [STATES]:
        if os.path.isdir(a):
            paths += sorted(p for p in glob.glob(os.path.join(a, '*')) if is_state(p))
        elif is_state(a):
            paths.append(a)
    cli = find_cli()
    if not cli:
        print('SKIP: pso_snap_cli not built (cmake --build caelum/build_o1s --target pso_snap_cli)')
        return 0
    if not paths:
        print('SKIP: no save states found (%s)' % (', '.join(args) or STATES))
        return 0
    totals, fails, cards, battles = {}, [], 0, 0
    for i in range(0, len(paths), 16):                  # a few states per CLI call (RAM 24 MB each)
        out = subprocess.run([cli] + paths[i:i + 16], capture_output=True, text=True).stdout
        for line in out.splitlines():
            m = re.match(r'check (\S+) (\d+) (\d+)', line)
            if m:
                t = totals.setdefault(m.group(1), [0, 0])
                t[0] += int(m.group(2)); t[1] += int(m.group(3))
            elif line.startswith('fail '):
                fails.append(line)
            elif line.startswith('card '):
                cards += 1
                if verbose:
                    print(line)
            elif line.startswith('state ') and ' server ' in line:
                battles += 1
                if verbose:
                    print(line)
    print('snapcheck: %d save states, %d in a battle, %d live cards' % (len(paths), battles, cards))
    for name, (ok, bad) in sorted(totals.items()):
        print('  %-28s %5d pass %4d fail' % (name, ok, bad))
    for line in fails[:40]:
        print('  ' + line)
    if len(fails) > 40:
        print('  ... %d more failures' % (len(fails) - 40))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
