# abilitycross.py - cross-check pso_turn_ability (pso_turn.h) against rules.py.
#
# pso_turn_ability resolves ability targets with the 49-mode resolver and applies
# one effect to each through the model's effect wrapper. This tool rebuilds the
# same mock battle in rules.py, runs resolve_targets + apply_effect, and compares
# the chosen targets and the resulting HP/AP/TP/status count.
#
#   python tools/abilitycross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# mode, opcode, mag1, mag2, phase_mask
CONFIGS = [
    (1, 0x09, 6, 0, 4),
    (1, 0x10, 5, 0, 4),
    (1, 0x0C, 0, 0, 4),
    (1, 0x09, 20, 0, 4),
    (1, 0x10, 100, 0, 4),
    (0x1B, 0x09, 7, 0, 4),
    (0x1B, 0x10, 4, 0, 4),
    (0x1B, 0x0C, 0, 0, 4),
    (0x18, 0x09, 3, 0, 4),
    (1, 0x09, 6, 0, 1),
    (1, 0x49, 0, 0, 4),
    (0x1B, 0x49, 0, 0, 4),
    (1, 0x4E, 4, 0, 4),
    (1, 0x4F, 3, 0, 4),
    (0x1B, 0x4E, -5, 0, 4),
    (2, 0x09, 6, 0, 4),
    (0x1A, 0x10, 5, 0, 4),
    (1, 0x42, 0, 0, 4),
    (0x1A, 0x09, 7, 0, 4),
    (1, 0x01, 4, 0, 1),
    (1, 0x08, 3, 0, 1),
    (1, 0x03, 3, 0, 1),
    (1, 0x04, 9, 0, 2),
    (1, 0x41, 2, 0, 1),
    (0x1B, 0x08, 5, 0, 1),
]


def find_cli():
    for cand in ('pso_ability_cli.exe', 'pso_ability_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid, rtype, species):
        self.id = rid
        self.type = rtype
        self.species = species
        self.cost = 1
        self.slots = []
        self.raw = bytes(0x128)


def build():
    b = rules.Battle()
    b.players[1].team = 1
    b.players[2].valid = False
    b.players[3].valid = False
    a = rules.LiveCard(b, FakeRecord(0x10, 0, 0x01), 0, 0, hp=10, ap=3, tp=4)
    t = rules.LiveCard(b, FakeRecord(0x11, 0, 0x0A), 1, 0, hp=20, ap=5, tp=6)
    c2 = rules.LiveCard(b, FakeRecord(0x12, 0, 0x01), 1, 1, hp=8, ap=2, tp=1)
    a.cur_hp = 10
    a.status.append(rules.StatusSlot(0x0B))
    t.cur_hp = 10
    c2.cur_hp = 8
    c2.incoming_power = 3
    b.players[0].sc = a
    b.players[1].sc = t
    b.players[1].board[0] = c2
    return b, a, t, c2


def expected(mode, opcode, mag1, mag2, phase):
    b, a, t, c2 = build()
    cards = [a, t, c2]
    out = rules.resolve_targets(b, None, t.instance_id, 0xFFFF,
                                rules.Plan(handle=t.instance_id), mode, False)
    slot = rules.StatusSlot(opcode, src_card=0x0000)
    for target in out:
        rules.apply_effect(b, slot, target, mag1, mag2, opcode, phase, a)
    idx = [cards.index(c) for c in out]
    row = [mode, len(out)] + idx + [t.cur_hp, t.cur_ap, t.cur_tp, len(t.status),
                                    t.power, t.hit_count, t.ap_bonus, t.tp_bonus]
    return ' '.join(str(x) for x in row)


def main():
    cli = find_cli()
    if not cli:
        print('abilitycross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_ability_cli)')
        return 0
    text = ''.join('%d %d %d %d %d\n' % c for c in CONFIGS)
    proc = subprocess.run([cli], input=text, capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = [expected(*c) for c in CONFIGS]
    if got == exp:
        print('abilitycross: PASS - turn ability (resolve -> apply effect) agrees '
              'with rules.py (%d cases)' % len(CONFIGS))
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch config=%s:\n    C  =%s\n    py =%s'
                  % (CONFIGS[i] if i < len(CONFIGS) else '?', g, e))
    print('abilitycross: FAIL - turn ability differs from rules.py')
    return 1


if __name__ == '__main__':
    sys.exit(main())
