# atkcross.py - cross-check the readable assist-power table against rules.py.
#
# caelum/core/pso_assist_power.h ports the tail of rules.py's
# compute_attack_power: the assist AP/TP bonus table and the final attack-power
# aggregation + overrides. This tool builds the same controlled battle in
# rules.py, generates one scenario per (config, assist code), runs pso_atk_cli
# and compares the resulting ap_bonus / tp_bonus / power.
#
#   python tools/atkcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

CODES = list(range(0x46))
CONFIGS = [
    dict(type=3, species=0x0B, cost=4, mode=1, T=2, losses=3, adj=1, mult=1, flags=0),
    dict(type=2, species=0x00, cost=5, mode=2, T=1, losses=0, adj=0, mult=2, flags=0x10),
    dict(type=0, species=0x1A, cost=0, mode=0, T=5, losses=1, adj=1, mult=1, flags=0),
    dict(type=1, species=0x18, cost=2, mode=1, T=3, losses=6, adj=0, mult=2, flags=0x20),
]
AP_TOTAL, TP_TOTAL = 7, 4


def find_cli():
    for cand in ('pso_atk_cli.exe', 'pso_atk_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, rid, rtype, species, cost):
        self.id = rid
        self.type = rtype
        self.species = species
        self.cost = cost
        self.slots = []
        self.raw = bytes(0x128)


def build_battle(cfg):
    b = rules.Battle()
    card = rules.LiveCard(b, FakeRecord(0x50, cfg['type'], cfg['species'], cfg['cost']),
                          0, 0, hp=10, ap=AP_TOTAL, tp=TP_TOTAL, x=0, y=0)
    card.cur_hp = 10
    card.cur_ap = AP_TOTAL
    card.cur_tp = TP_TOTAL
    card.attack_mode = cfg['mode']
    card.multiplier = cfg['mult']
    card.atk_flags = cfg['flags']      # the attack record's flag word (card+0x80)
    b.players[0].sc = card
    b.team_loss_count[0] = cfg['losses']

    remaining = cfg['T'] - 1
    if remaining > 0:
        adj = rules.LiveCard(b, FakeRecord(0x51, 3, 0x01, 1), 1, 0,
                             hp=5, ap=0, tp=0, x=(1 if cfg['adj'] else 9), y=0)
        adj.cur_hp = 5
        b.players[1].sc = adj
        remaining -= 1
    i = 0
    while remaining > 0:
        if i < 8:
            c = rules.LiveCard(b, FakeRecord(0x60 + i, 3, 0x01, 1), 0, 1 + i,
                               hp=5, ap=0, tp=0, x=5, y=5)
            b.players[0].board[i] = c
        else:
            c = rules.LiveCard(b, FakeRecord(0x60 + i, 3, 0x01, 1), 1, 1 + (i - 8),
                               hp=5, ap=0, tp=0, x=5, y=5)
            b.players[1].board[i - 8] = c
        c.cur_hp = 5
        i += 1
        remaining -= 1
    return b, card


def build_inputs():
    lines = []
    for cfg in CONFIGS:
        for code in CODES:
            lines.append('%d %d %d %d %d %d %d %d %d %d %d 1 %d' % (
                cfg['type'], cfg['species'], cfg['cost'], cfg['mode'], cfg['T'],
                cfg['losses'], cfg['adj'], AP_TOTAL, TP_TOTAL, cfg['mult'],
                cfg['flags'], code))
    return lines


def expected_rows():
    out = []
    for cfg in CONFIGS:
        for code in CODES:
            b, card = build_battle(cfg)
            b.players[0].assist_codes = [code]
            rules.compute_attack_power(b, card, broadcast=False)
            out.append((card.ap_bonus, card.tp_bonus, card.power,
                        card.ap_total, card.tp_total))
    return out


def main():
    cli = find_cli()
    if not cli:
        print('atkcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_atk_cli)')
        return 0

    inputs = build_inputs()
    proc = subprocess.run([cli], input='\n'.join(inputs) + '\n',
                          capture_output=True, text=True, encoding='utf-8', errors='replace')
    got = [tuple(int(x) for x in l.split()) for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_rows()
    if len(got) != len(exp):
        print('atkcross: FAIL - C returned %d rows, expected %d' % (len(got), len(exp)))
        return 1
    bad = 0
    for i, (g, e) in enumerate(zip(got, exp)):
        if g != e:
            if bad < 12:
                print('  mismatch case %d (cfg %d code 0x%02X): C=%s py=%s'
                      % (i, i // len(CODES), i % len(CODES), g, e))
            bad += 1
    if bad:
        print('atkcross: FAIL - %d/%d assist-power cases differ' % (bad, len(exp)))
        return 1
    print('atkcross: PASS - %d assist-power cases (%d configs x %d codes) agree with rules.py'
          % (len(exp), len(CONFIGS), len(CODES)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
