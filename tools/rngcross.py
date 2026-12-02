# rngcross.py - cross-check the readable-core randomness against rules.py.
#
# caelum/core/pso_rng.h ports the C runtime LCG (PSO3 `rand` 0x80346500,
# including PSO3_Rand_ShuffledIndices 0x80269DF4) and the turn-dice roller. This
# tool reproduces pso_rng_cli's output with tools/rules.py's CRand/Dice and
# compares it line for line.
#
#   python tools/rngcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_rng_cli.exe', 'pso_rng_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def expected_lines():
    cr = rules.CRand(0x12345678)
    lines = []
    lines.append('rand ' + ' '.join(str(cr.rand()) for _ in range(16)))
    lines.append('below ' + ' '.join(str(cr.rand_below(6)) for _ in range(8)))
    lines.append('shuf ' + ' '.join(str(v) for v in cr.shuffled_indices(10)))
    d = rules.Dice(cr.rand01)
    for mods, plus_one, team_bonus, swap in (
            ((), 0, 0, False), ((1,), 0, 0, False), ((2, 3), 0, 0, False),
            ((0x49,), 0, 0, False), ((), 1, 0, False), ((), 0, 2, False),
            ((), 0, 0, True), ((1, 2), 1, 1, False)):
        d.roll_turn(1, 6, modifiers=mods, plus_one=bool(plus_one),
                    team_bonus=team_bonus, swap=swap)
        lines.append('roll %d %d' % d.last)

    w = rules.CRand(0x0BADF00D)
    gate = ([rules.weighted_roll(50, w.rand01) for _ in range(10)] +
            [rules.weighted_roll(0, w.rand01) for _ in range(3)] +
            [rules.weighted_roll(200, w.rand01) for _ in range(3)])
    lines.append('gate ' + ' '.join(str(1 if b else 0) for b in gate))
    wts = [50, 30, 10, 5, 3, 2]
    lines.append('pick ' + ' '.join(str(rules.weighted_pick(wts, w.rand01)) for _ in range(16)))
    lines.append('pick0 %d' % rules.weighted_pick([0, 0], w.rand01))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('rngcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_rng_cli)')
        return 0

    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_lines()
    if got == exp:
        print('rngcross: PASS - LCG stream, shuffled indices, 8 dice rolls and the AI gate/pick '
              'agree with rules.py')
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('rngcross: FAIL - randomness streams differ')
    return 1


if __name__ == '__main__':
    sys.exit(main())
