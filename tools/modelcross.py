# modelcross.py - cross-check the unified model's attack path against rules.py.
#
# caelum/core/pso_model.h materializes a PsoFxBattle from the unified
# PsoModelBattle and runs pso_simulate_attack, then writes the results back. This
# tool compares that end-to-end path (pso_model_cli) with rules.py's
# simulate_attack over a table of attacker power / target HP / defense / hits, so
# a bad field copy in pso_model_to_fx/from_fx shows up as a diff.
#
#   python tools/modelcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# attacker power, target HP, defense, hits, shield pool (both teams), reduction
CFG = [
    (10, 8, 2, 1, 0, 0),
    (5, 20, 0, 3, 0, 0),
    (0, 5, 0, 1, 0, 0),
    (3, 3, 0, 2, 0, 0),
    (12, 30, 5, 2, 0, 0),
    (7, 7, 7, 4, 0, 0),
    (100, 9, 0, 1, 0, 0),
    (1, 1, 0, 5, 0, 0),
    (6, 10, 1, 2, 0, 0),
    (2, 2, 0, 3, 0, 0),
    (10, 20, 0, 1, 5, 0),
    (10, 20, 0, 1, 50, 0),
    (10, 20, 0, 1, 0, 3),
    (9, 12, 2, 2, 4, 1),
]


def find_cli():
    for cand in ('pso_model_cli.exe', 'pso_model_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid, rtype):
        self.id = rid
        self.type = rtype
        self.species = 0x01
        self.cost = 1
        self.slots = []
        self.raw = bytes(0x128)


def expected_text():
    lines = []
    for P, H, D, K, S, R in CFG:
        b = rules.Battle()
        b.players[3].valid = False
        a = rules.LiveCard(b, FakeRecord(0x10, 0), 0, 0, hp=5, ap=0, tp=0)
        t = rules.LiveCard(b, FakeRecord(0x20, 0), 1, 0, hp=H, ap=0, tp=0)
        a.cur_hp = 5
        t.cur_hp = H
        a.power = P
        b.players[0].sc = a
        b.players[1].sc = t
        shields = {0: S, 1: S}
        target, log = rules.simulate_attack(b, a, t, D, 1, 1, K, shield_pools=shields,
                                            reduction=R, power=P, use_formula=False)
        lines.append('%d %d %d %d' % (len(log), 1 if target is t else 0, t.cur_hp,
                                      t.last_damage))
        for hit, d, destroyed, _note in log:
            lines.append('%d %d' % (d, 1 if destroyed else 0))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('modelcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_model_cli)')
        return 0
    text = ''.join('%d %d %d %d %d %d\n' % c for c in CFG)
    proc = subprocess.run([cli], input=text, capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_text()
    if got == exp:
        print('modelcross: PASS - unified-model attack path agrees with rules.py '
              '(%d configs)' % len(CFG))
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('modelcross: FAIL - unified-model attack differs from rules.py')
    return 1


if __name__ == '__main__':
    sys.exit(main())
