# simcross.py - cross-check the readable interception + full attack against rules.py.
#
# caelum/core/pso_attack_resolve.h ports rules.py's resolve_interceptor and
# simulate_attack (PSO3_Combat_ResolveInterceptor 0x80244318 + the attack loop).
# This tool rebuilds the same mock battles in rules.py and compares pso_sim_cli's
# chosen target, hit log and resulting HP over a table of configs covering every
# intercept opcode, a team mismatch, the crowd threshold, a mid-attack kill and a
# power override.
#
#   python tools/simcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# op, card, related(target), target defence_count, target hp, hits, power_none
CFG = [
    (0, 0, 0, 0, 8, 2, 0),
    (0x39, 7, 0, 0, 8, 2, 0),
    (0x39, 5, 0, 0, 8, 2, 0),
    (0, 0, 0, 0, 8, 2, 1),
    (0x43, 5, 0, 0, 8, 2, 0),
    (0x43, 4, 0, 0, 8, 2, 0),
    (0x3A, 7, 1, 0, 8, 2, 0),
    (0x3B, 7, 0, 2, 8, 2, 0),
    (0x3B, 7, 0, 1, 8, 2, 0),
    (0, 0, 0, 0, 4, 3, 0),
    (0x39, 7, 0, 0, 8, 2, 0),
]

SPECS = [(0, 0, 0, 20), (0, 1, 3, 12), (0, 2, 3, 10),
         (1, 0, 0, 15), (1, 1, 3, 4),
         (2, 0, 0, 18), (2, 1, 3, 8), (2, 2, 3, 6)]


def find_cli():
    for cand in ('pso_sim_cli.exe', 'pso_sim_cli'):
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


def build(cfg):
    op, card, rel, defcnt, thp, hits, pnone = CFG[cfg]
    b = rules.Battle()
    b.players[3].valid = False
    cards = []
    for i, (owner, slot, rtype, hp) in enumerate(SPECS):
        c = rules.LiveCard(b, FakeRecord(0x50 + slot + owner * 8, rtype), owner, slot, hp=hp, ap=0, tp=0)
        c.cur_hp = hp
        cards.append(c)
    b.players[0].sc = cards[0]
    b.players[0].board[0] = cards[1]
    b.players[0].board[1] = cards[2]
    b.players[1].sc = cards[3]
    b.players[1].board[0] = cards[4]
    b.players[2].sc = cards[5]
    b.players[2].board[0] = cards[6]
    b.players[2].board[1] = cards[7]

    cards[6].max_hp = thp
    cards[6].cur_hp = thp
    cards[6].defence_count = defcnt
    if op:
        s = rules.StatusSlot(op)
        if rel:
            s.related = cards[6].instance_id
        cards[card].status.append(s)
        if op == 0x39 and card == 5:
            cards[7].status.append(rules.StatusSlot(0x39))
        if cfg == 10:
            cards[7].status.append(rules.StatusSlot(0x39))
    power = 5
    if pnone:
        power = None
        cards[2].power = 7
        s = rules.StatusSlot(0x5F, mag=4)
        s.related = cards[6].instance_id
        cards[0].status.append(s)
    return b, cards, power, hits


def expected_text():
    lines = []
    for cfg in range(len(CFG)):
        b, cards, power, hits = build(cfg)
        shields = {0: 0, 1: 0}
        target, log = rules.simulate_attack(b, cards[2], cards[6], 2, 1, 1, hits,
                                            shield_pools=shields, reduction=0,
                                            power=power, use_formula=False)
        lines.append('cfg %d' % cfg)
        lines.append('target %d' % cards.index(target))
        lines.append('n %d' % len(log))
        for hit, d, destroyed, _note in log:
            lines.append('%d %d %d' % (hit, d, 1 if destroyed else 0))
        lines.append('hp ' + ' '.join(str(c.cur_hp) for c in cards))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('simcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_sim_cli)')
        return 0
    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_text()
    if got == exp:
        print('simcross: PASS - interception choice + attack hit log agree with rules.py '
              '(%d configs)' % len(CFG))
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('simcross: FAIL - attack simulation differs')
    return 1


if __name__ == '__main__':
    sys.exit(main())
