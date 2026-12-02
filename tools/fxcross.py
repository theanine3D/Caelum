# fxcross.py - cross-check the readable-core effect dispatcher against rules.py.
#
# caelum/core/pso_effect_apply.h is a C port of tools/rules.py's apply_effect
# (PSO3_CardEffect_Apply, the 96-opcode master dispatcher). This tool rebuilds
# the same mock battle in rules.py, runs the C build's pso_fx_cli over every
# opcode (0..0x77) x 8 phase masks x 5 input configs, and compares a full state
# snapshot (target card fields, status bookkeeping, source, team shields/pools/
# hand/slots). This pins the C port to the reference across all in-use opcodes.
#
#   python tools/fxcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MASKS = [1, 2, 4, 8, 0x10, 0x20, 0x40, 0x7F]


def find_cli():
    for cand in ('pso_fx_cli.exe', 'pso_fx_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class SlotDef:
    """A record's ability-slot stub (only the effect code is read)."""
    def __init__(self, eff):
        self.eff = eff


class FakeRecord:
    def __init__(self, rid, species, opcodes=()):
        self.id = rid
        self.species = species
        self.slots = [SlotDef(o) for o in opcodes]


def build(cfg):
    b = rules.Battle()
    b.players[3].valid = False
    b.team_shield[0] = 10
    b.team_shield[1] = 4
    b.players[0].pool1 = 50
    b.players[0].pool2 = 30
    b.players[0].hand = [1, 2]

    recs = [FakeRecord(0x10, 0x0A), FakeRecord(0x21, 0x0B, (0x17, 0x1F, 0x05)),
            FakeRecord(0x12, 0x0B), FakeRecord(0x20, 0x0A),
            FakeRecord(0x21, 0x0C), FakeRecord(0x30, 0x01),
            FakeRecord(0x31, 0x0A), FakeRecord(0x32, 0x00)]
    cards = []
    specs = [(0, 20, 20, 5, 5), (0, 12, 20, 7, 3), (0, 10, 10, 9, 8),
             (1, 15, 15, 4, 4), (1, 4, 4, 2, 2), (2, 18, 18, 6, 6),
             (2, 8, 8, 3, 3), (2, 6, 6, 2, 2)]
    for i, (owner, hp, mhp, ap, tp) in enumerate(specs):
        c = rules.LiveCard(b, recs[i], owner, i, hp=mhp, ap=ap, tp=tp)
        c.cur_hp = hp
        cards.append(c)

    t = cards[1]
    t.ap_bonus = 1
    t.tp_bonus = 2
    t.ap_total = 4
    t.tp_total = 5
    t.power = 6
    t.hit_count = 1
    t.attack_mode = 1
    t.incoming_power = 2
    t.defence_value = 3
    t.defence_bonus = 1
    st = rules.StatusSlot(0x05, mag=4, src_card=0x0101, extra=7, rank=2)
    st.related = 0x0101
    t.status.append(st)
    t.targets = [cards[6]]

    s = cards[2]
    s.attack_mode = 1
    s.status.append(rules.StatusSlot(0x09, mag=2, src_card=0x0002, extra=3, rank=5))

    b.players[0].sc = cards[0]
    b.players[0].board[0] = cards[1]
    b.players[0].board[1] = cards[2]
    b.players[1].sc = cards[3]
    b.players[1].board[0] = cards[4]
    b.players[2].sc = cards[5]
    b.players[2].board[0] = cards[6]
    b.players[2].board[1] = cards[7]

    mag1, mag2, source = 3, 5, cards[2]
    if cfg == 1:
        t.flags = 1
    elif cfg == 2:
        t.guard_flags = 0x10
    elif cfg == 3:
        mag1, mag2 = -5, -1
    elif cfg == 4:
        source = None
    return b, cards, mag1, mag2, source


def idx(cards, card):
    try:
        return cards.index(card)
    except ValueError:
        return -1


def run_py(opcode, pm, cfg):
    b, cards, mag1, mag2, source = build(cfg)
    t = cards[1]
    s = cards[2]
    ret = rules.apply_effect(b, t.status[0], t, mag1, mag2, opcode, pm, source)
    row = [opcode, pm, cfg, ret,
           t.cur_hp, t.max_hp, t.cur_ap, t.cur_tp, t.ap_bonus, t.tp_bonus,
           t.ap_total, t.tp_total, t.power, t.hit_count, t.incoming_power,
           t.defence_value, t.defence_bonus, t.guard_flags, t.flags,
           len(t.linked), len(t.status)]
    row += [t.status[0].eff if len(t.status) > 0 else -1,
            t.status[0].flags if len(t.status) > 0 else -1,
            t.status[0].mag_applied if len(t.status) > 0 else -999,
            t.status[1].eff if len(t.status) > 1 else -1,
            len(t.targets)]
    row += [len(s.status), s.cur_ap,
            b.team_shield[0], b.team_shield[1], b.players[0].pool1, b.players[0].pool2,
            len(b.players[0].hand), idx(cards, b.players[0].sc),
            idx(cards, b.players[0].board[0]), idx(cards, b.players[0].board[1]), s.cur_tp]
    return row


def main():
    cli = find_cli()
    if not cli:
        print('fxcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_fx_cli)')
        return 0

    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    if proc.returncode != 0:
        print('fxcross: FAIL - C CLI exited %d' % proc.returncode)
        return 1

    bad = total = 0
    for line in proc.stdout.splitlines():
        parts = line.split()
        if len(parts) < 4:
            continue
        got = [int(x) for x in parts]
        opcode, pm, cfg = got[0], got[1], got[2]
        exp = run_py(opcode, pm, cfg)
        total += 1
        if got != exp:
            if bad < 12:
                print('  mismatch op=0x%02X mask=0x%02X cfg=%d' % (opcode, pm, cfg))
                print('    C  =%s' % got)
                print('    py =%s' % exp)
            bad += 1
    if bad:
        print('fxcross: FAIL - %d/%d effect cases differ' % (bad, total))
        return 1
    print('fxcross: PASS - %d effect cases (opcodes 0..0x77 x 8 masks x 5 configs) '
          'agree with rules.py' % total)
    return 0


if __name__ == '__main__':
    sys.exit(main())
