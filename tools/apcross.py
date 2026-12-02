# apcross.py - cross-check the full attack-power computation against rules.py.
#
# caelum/core/pso_attack_power.h ports rules.py's compute_attack_power
# (PSO3_Card_ComputeAttackPower 0x80236EE8): stat-mode select, combo/support-Mag
# folding, item inheritance, the freeze flags, the mask-1/mask-2 broadcasts, the
# assist table and the final power overrides. This tool builds the same mock
# battles in rules.py and compares pso_ap_cli's ap_total / tp_total / ap_bonus /
# tp_bonus / power.
#
#   python tools/apcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_ap_cli.exe', 'pso_ap_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid, rtype, species, cost, ap=0, tp=0):
        self.id = rid
        self.type = rtype
        self.species = species
        self.cost = cost
        self._ap = ap
        self._tp = tp
        self.slots = []
        self.raw = bytes(0x128)

    def stat(self, name):
        if name == 'ap':
            return (0, self._ap)
        if name == 'tp':
            return (0, self._tp)
        return (0, 10)


# owner, slot, type, species, cost, ap, tp, base_ap, base_tp
SPECS = [(0, 0, 3, 0x01, 1, 7, 4, 0, 0),
         (0, 1, 3, 0x01, 1, 0, 0, 3, 5),
         (0, 2, 3, 0x01, 1, 0, 0, 3, 5),
         (0, 3, 3, 0x17, 1, 2, 3, 0, 0),
         (1, 0, 3, 0x01, 1, 0, 0, 0, 0),
         (0, 5, 2, 0x01, 1, 7, 4, 0, 0),
         (2, 0, 3, 0x01, 1, 0, 0, 0, 0)]


def base():
    b = rules.Battle()
    b.players[3].valid = False
    cards = []
    for owner, slot, rtype, species, cost, ap, tp, bap, btp in SPECS:
        rec = FakeRecord(0x50 + slot + owner * 8, rtype, species, cost, ap=bap, tp=btp)
        c = rules.LiveCard(b, rec, owner, slot, hp=10, ap=ap, tp=tp)
        c.cur_hp = 10
        c.attack_mode = 1
        cards.append(c)
    b.players[0].sc = cards[0]
    b.players[0].board[0] = cards[3]
    b.players[1].sc = cards[4]
    b.players[2].sc = cards[6]
    return b, cards


def setup(cfg):
    b, cards = base()
    main, broadcast = 0, False
    if cfg == 1:
        cards[0].status.append(rules.StatusSlot(0x71))
    elif cfg == 2:
        cards[0].multiplier = 2
        cards[0].linked = [cards[1], cards[2]]
    elif cfg == 3:
        cards[0].record.type = 0
    elif cfg == 4:
        cards[0].record.type = 3
        cards[0].cur_ap = 5
        cards[0].cur_tp = 2
        cards[5].owner_flag = 1
        main = 5
    elif cfg == 5:
        b.players[0].assist_codes = [7, 0x10]
    elif cfg == 6:
        cards[0].status.append(rules.StatusSlot(0x01, mag=3))
        cards[0].atk_flags = 0x100
        broadcast = True
    elif cfg == 7:
        b.players[0].assist_codes = [8]
    return b, cards, main, broadcast


def expected_text():
    lines = []
    for cfg in range(8):
        b, cards, main, broadcast = setup(cfg)
        power = rules.compute_attack_power(b, cards[main], broadcast=broadcast)
        c = cards[main]
        lines.append('cfg %d' % cfg)
        lines.append('main %d' % main)
        lines.append('%d %d %d %d %d' % (c.ap_total, c.tp_total, c.ap_bonus, c.tp_bonus, power))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('apcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_ap_cli)')
        return 0
    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_text()
    if got == exp:
        print('apcross: PASS - full attack-power computation agrees with rules.py (8 configs)')
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('apcross: FAIL - attack power differs')
    return 1


if __name__ == '__main__':
    sys.exit(main())
