# battlecross.py - cross-check pso_battle.h (DetermineWinner) against rules.py.
#
# caelum/core/pso_battle.h holds pso_battle_decide (the PSO3_Battle_
# DetermineWinner 0x8023DD54 cascade: fewer SC losses, then more SC HP / kills /
# damage, then a dice-off). This tool builds the same battle state in rules.py
# and compares the winner/criterion.
#
#   python tools/battlecross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# a_lost b_lost a_hp b_hp a_kills b_kills a_dmg b_dmg
SCENARIOS = [
    (0, 1, 30, 30, 5, 5, 100, 100),
    (1, 0, 30, 30, 5, 5, 100, 100),
    (0, 0, 30, 20, 5, 5, 100, 100),
    (0, 0, 20, 30, 5, 5, 100, 100),
    (0, 0, 30, 30, 5, 3, 100, 100),
    (0, 0, 30, 30, 3, 5, 100, 100),
    (0, 0, 30, 30, 5, 5, 100, 50),
    (0, 0, 30, 30, 5, 5, 50, 100),
    (0, 0, 30, 30, 5, 5, 100, 100),
    (0, 0, 0, 0, 0, 0, 0, 0),
    (2, 1, 10, 10, 0, 0, 0, 0),
    (1, 1, 10, 10, 5, 5, 100, 100),
]


def find_cli():
    for cand in ('pso_battle_cli.exe', 'pso_battle_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid):
        self.id = rid
        self.type = 0
        self.species = 0x01
        self.cost = 1
        self.slots = []
        self.raw = bytes(0x128)

    def stat(self, name):
        return (0, 1)


def expected(vals):
    a_lost, b_lost, a_hp, b_hp, a_k, b_k, a_d, b_d = vals
    b = rules.Battle()
    b.players[1].valid = False
    b.players[3].valid = False
    ca = rules.LiveCard(b, FakeRecord(0x10), 0, 0, hp=a_hp, ap=0, tp=0)
    ca.cur_hp = a_hp
    cb = rules.LiveCard(b, FakeRecord(0x20), 2, 0, hp=b_hp, ap=0, tp=0)
    cb.cur_hp = b_hp
    b.players[0].sc = ca
    b.players[2].sc = cb
    b.stats['sc_lost'] = [a_lost, b_lost]
    b.stats['kills'] = [a_k, b_k]
    b.stats['damage'] = [a_d, b_d]
    team, _crit = rules.determine_winner(b)
    return 2 if team is None else team


def main():
    cli = find_cli()
    if not cli:
        print('battlecross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_battle_cli)')
        return 0
    text = '\n'.join(' '.join(str(x) for x in s) for s in SCENARIOS) + '\n'
    proc = subprocess.run([cli], input=text, capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [int(l) for l in proc.stdout.strip().splitlines() if l.strip()]
    bad = 0
    for i, s in enumerate(SCENARIOS):
        exp = expected(s)
        if i >= len(got) or got[i] != exp:
            if bad < 10:
                print('  mismatch %s: C=%s py=%s' % (s, got[i] if i < len(got) else None, exp))
            bad += 1
    if bad:
        print('battlecross: FAIL - %d/%d outcome cases differ' % (bad, len(SCENARIOS)))
        return 1
    print('battlecross: PASS - %d DetermineWinner cases agree with rules.py' % len(SCENARIOS))
    return 0


if __name__ == '__main__':
    sys.exit(main())
