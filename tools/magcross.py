# magcross.py - cross-check the readable-core magnitude evaluator against rules.py.
#
# Every magnitude expression in the shipped card DB is evaluated by BOTH
# tools/rules.py (the reference) and pso_recomp's C evaluator (pso_mag_cli), using
# the same deterministic variable function varfn(index) = index + 1, and the
# results are compared. This pins the C port to the reference on real data.
#
#   python tools/magcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_mag_cli.exe', 'pso_mag_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def main():
    cli = find_cli()
    if not cli:
        print('magcross: SKIP - build caelum (cmake --build caelum/build --target pso_mag_cli)')
        return 0

    recs = rules.load_records()
    exprs = sorted({s.mag for r in recs.values() for s in r.slots if s.mag})
    varfn = lambda name: rules.MAG_INDEX[name] + 1            # noqa: E731
    expected = [rules.eval_magnitude(e, varfn) for e in exprs]

    proc = subprocess.run([cli], input='\n'.join(exprs) + '\n',
                          capture_output=True, text=True, encoding='utf-8', errors='replace')
    got = proc.stdout.split()
    if len(got) != 2 * len(exprs):
        print('magcross: FAIL - C output count %d != expected %d' % (len(got), 2 * len(exprs)))
        return 1

    bad = 0
    for i, e in enumerate(exprs):
        gv, gd = int(got[2 * i]), int(got[2 * i + 1])
        ev, ed = expected[i][0], (1 if expected[i][1] else 0)
        if gv != ev or gd != ed:
            if bad < 10:
                print('  mismatch %r: C=(%d,%d) py=(%d,%d)' % (e, gv, gd, ev, ed))
            bad += 1
    if bad:
        print('magcross: FAIL - %d/%d magnitudes differ' % (bad, len(exprs)))
        return 1
    print('magcross: PASS - %d shipped magnitude expressions agree with rules.py' % len(exprs))
    return 0


if __name__ == '__main__':
    sys.exit(main())
