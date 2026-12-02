# flushcross.py - cross-check the readable incoming-power flush against rules.py.
#
# caelum/core/pso_attack_resolve.h ports rules.py's apply_one_hit /
# apply_power_overrides / apply_damage_modifiers / flush_incoming_power
# (PSO3_Battle_RefreshAllCards 0x80236B04). This tool rebuilds the same battle in
# rules.py and compares pso_flush_cli's log, shields, stats, HP, incoming-power
# and last-damage.
#
#   python tools/flushcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_flush_cli.exe', 'pso_flush_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid):
        self.id = rid
        self.type = 3
        self.species = 0x01
        self.cost = 1
        self.slots = []
        self.raw = bytes(0x128)


def build():
    b = rules.Battle()
    b.players[3].valid = False
    specs = [(0, 0, 20, 20), (0, 1, 12, 20), (0, 2, 10, 10),
             (1, 0, 15, 15), (1, 1, 4, 4),
             (2, 0, 18, 18), (2, 1, 8, 8), (2, 2, 6, 6)]
    cards = []
    for i, (owner, slot, hp, mhp) in enumerate(specs):
        c = rules.LiveCard(b, FakeRecord(0x50 + slot + owner * 8), owner, slot, hp=mhp, ap=0, tp=0)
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

    s = rules.StatusSlot(0x60, mag=8, extra=cards[1].instance_id)
    cards[0].status.append(s)

    cards[1].incoming_power = 10
    cards[1].defence_value = 3
    cards[1].status.append(rules.StatusSlot(0x72, mag=5))

    cards[2].incoming_power = 2
    cards[2].status.append(rules.StatusSlot(0x6E, mag=5))

    cards[3].incoming_power = 100
    cards[3].guard_flags = 0x20

    cards[5].guard_flags = 0x20

    cards[6].incoming_power = 4
    cards[6].defence_value = 10
    cards[6].status.append(rules.StatusSlot(0x73, mag=3))

    cards[7].incoming_power = 6
    cards[7].status.append(rules.StatusSlot(0x73, mag=5))
    return b, cards


def expected_text():
    b, cards = build()
    shields = {0: 0, 1: 2}
    log = rules.flush_incoming_power(b, cards[2], shields)
    lines = ['count %d' % len(log)]
    for card, dmg, destroyed, _note in log:
        lines.append('%d %d %d' % (cards.index(card), dmg, 1 if destroyed else 0))
    lines.append('shields %d %d' % (shields[0], shields[1]))
    lines.append('stats %d %d %d %d' % (b.stats['damage'][0], b.stats['kills'][0],
                                        b.stats['damage'][1], b.stats['kills'][1]))
    lines.append('hp ' + ' '.join(str(c.cur_hp) for c in cards))
    lines.append('in ' + ' '.join(str(c.incoming_power) for c in cards))
    lines.append('last ' + ' '.join(str(c.last_damage) for c in cards))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('flushcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_flush_cli)')
        return 0
    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_text()
    if got == exp:
        print('flushcross: PASS - incoming-power flush, one-hit resolution, shields and stats agree with rules.py')
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('flushcross: FAIL - flush results differ')
    return 1


if __name__ == '__main__':
    sys.exit(main())
