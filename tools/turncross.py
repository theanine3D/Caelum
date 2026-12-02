# turncross.py - end-to-end cross-check of the turn layer (pso_turn.h).
#
# caelum/core/pso_turn.h sequences a turn step over the unified model:
# resolve targets with the 49-mode resolver, compute the attack power, attack
# each target, flush, and report DetermineWinner. This tool rebuilds the same
# mock battle in rules.py, runs the same sequence, and compares the chosen
# targets, resulting HP, team damage and winner. It ties the individually
# cross-checked pieces (targetcross/modelcross/battlecross) together.
#
#   python tools/turncross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MODES = [1, 5, 0x1B, 0x1C, 0x18, 0xF, 8, 0x12, 0x13, 0x19, 0xC, 0x1A, 2, 6, 7]
# mode, hits, defense, reduction, shield (both teams), intercept (0x39 on card3)
CONFIGS = ([(m, 1, 0, 0, 0, 0) for m in MODES]
           + [(1, 3, 0, 0, 0, 0), (1, 2, 0, 0, 0, 0), (0xF, 2, 0, 0, 0, 0),
              (0x1B, 4, 0, 0, 0, 0),
              (1, 1, 3, 0, 0, 0), (1, 1, 0, 0, 5, 0), (1, 2, 0, 2, 0, 0),
              (1, 3, 4, 1, 6, 0),
              (1, 1, 0, 0, 0, 1), (1, 2, 0, 0, 0, 1), (0x1B, 1, 0, 0, 0, 1),
              (1, 1, 3, 1, 4, 1)])


def find_cli():
    for cand in ('pso_turn_cli.exe', 'pso_turn_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid, rtype, species, ap=0):
        self.id = rid
        self.type = rtype
        self.species = species
        self.cost = 1
        self.slots = []
        self.raw = bytes(0x128)
        self._ap = ap

    def stat(self, name):
        return (0, self._ap) if name == 'ap' else (0, 0)


def build():
    b = rules.Battle()
    b.players[1].team = 1                       # C model puts the target on team 1
    b.players[2].valid = False
    b.players[3].valid = False
    a = rules.LiveCard(b, FakeRecord(0x10, 0, 0x01), 0, 0, hp=5, ap=6, tp=0)
    t = rules.LiveCard(b, FakeRecord(0x11, 0, 0x0A), 1, 0, hp=10, ap=0, tp=0)
    c2 = rules.LiveCard(b, FakeRecord(0x12, 0, 0x01), 0, 1, hp=6, ap=0, tp=0)
    c3 = rules.LiveCard(b, FakeRecord(0x13, 0, 0x01), 1, 1, hp=5, ap=0, tp=0)
    c4 = rules.LiveCard(b, FakeRecord(0x14, 0, 0x01, ap=2), 0, 2, hp=1, ap=2, tp=0)
    a.cur_hp = 5
    a.attack_mode = 1
    a.linked = [c4]
    t.cur_hp = 10
    t.status.append(rules.StatusSlot(0x0B))
    c2.cur_hp = 5
    c2.pass_through = True
    c3.cur_hp = 4
    c3.incoming_power = 4
    b.players[0].sc = a
    b.players[1].sc = t
    b.players[0].board[0] = c2
    b.players[1].board[0] = c3
    return b, a, t, c2, c3, c4


def expected(mode, hits, defense, reduction, shield, intercept):
    b, a, t, c2, c3, c4 = build()
    if intercept:
        c3.status.append(rules.StatusSlot(0x39))
    cards = [a, t, c2, c3, c4]
    out = rules.resolve_targets(b, None, t.instance_id, 0xFFFF,
                                rules.Plan(handle=c2.instance_id), mode, False)
    shields = {0: shield, 1: shield}
    for target in out:
        rules.simulate_attack(b, a, target, defense, 0, 0, hits,
                              shield_pools=shields, reduction=reduction, power=None,
                              use_formula=True)
    rules.flush_incoming_power(b, a, shields)
    for p in b.players:
        if p.valid and p.sc is not None and p.sc.cur_hp < 1:
            b.stats['sc_lost'][p.team] = 1
    winner, _crit = rules.determine_winner(b)
    if winner is None:
        winner = 2
    idx = [cards.index(c) for c in out]
    row = [mode, len(out)] + idx + [a.cur_hp, t.cur_hp, c2.cur_hp, c3.cur_hp,
                                    b.stats['damage'][0], winner]
    return ' '.join(str(x) for x in row)


def main():
    cli = find_cli()
    if not cli:
        print('turncross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_turn_cli)')
        return 0
    text = ''.join('%d %d %d %d %d %d\n' % c for c in CONFIGS)
    proc = subprocess.run([cli], input=text, capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = [expected(*c) for c in CONFIGS]
    if got == exp:
        print('turncross: PASS - turn step (resolve -> power -> attack -> flush -> '
              'winner) agrees with rules.py (%d cases)' % len(CONFIGS))
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch config=%s:\n    C  =%s\n    py =%s'
                  % (CONFIGS[i] if i < len(CONFIGS) else '?', g, e))
    print('turncross: FAIL - turn step differs from rules.py')
    return 1


if __name__ == '__main__':
    sys.exit(main())
