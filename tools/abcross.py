# abcross.py - cross-check the readable movement ability predicates against rules.py.
#
# caelum/core/pso_abilities.h ports rules.py's _has_ability / has_pass_through
# / can_enter_occupied (PSO3_Card_HasPassThroughEffect 0x80278B78 /
# PSO3_Card_CanEnterOccupied 0x80278AF0). This tool enumerates live status codes,
# definition codes, assist codes, the item flag and the owner-SC 0x24 flag, feeds
# each scenario to pso_ab_cli and compares.
#
#   python tools/abcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import itertools
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

LIVE = [[], [0x24], [0x27], [0x24, 0x27]]
REC = [[], [0x24], [0x27], [0x15]]
ASSIST = [[], [0x15]]


def find_cli():
    for cand in ('pso_ab_cli.exe', 'pso_ab_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class SlotDef:
    def __init__(self, eff):
        self.eff = eff


class FakeRecord:
    def __init__(self, rtype, opcodes):
        self.id = 0x50
        self.type = rtype
        self.species = 0x01
        self.cost = 1
        self.slots = [SlotDef(o) for o in opcodes]
        self.raw = bytes(0x128)

    def stat(self, name):
        return (0, 1)


def scenarios():
    for live, rec, assist, is_item, owner24 in itertools.product(
            LIVE, REC, ASSIST, (0, 1), (0, 1)):
        yield live, rec, assist, is_item, owner24


def scenario_line(s):
    live, rec, assist, is_item, owner24 = s
    toks = [str(len(live))] + [str(x) for x in live]
    toks += [str(len(rec))] + [str(x) for x in rec]
    toks += [str(len(assist))] + [str(x) for x in assist]
    toks += [str(is_item), str(owner24)]
    return ' '.join(toks)


def expected(s):
    live, rec, assist, is_item, owner24 = s
    b = rules.Battle()
    card = rules.LiveCard(b, FakeRecord(2 if is_item else 3, rec), 0, 0, hp=1, ap=0, tp=0)
    card.cur_hp = 1
    for e in live:
        card.status.append(rules.StatusSlot(e))
    b.players[0].assist_codes = list(assist)
    b.players[0].sc = card
    if is_item:
        sc = rules.LiveCard(b, FakeRecord(3, [0x24] if owner24 else []), 0, 0, hp=1, ap=0, tp=0)
        sc.cur_hp = 1
        b.players[0].sc = sc
    return (1 if rules.has_pass_through(b, card) else 0,
            1 if rules.can_enter_occupied(b, card) else 0)


def main():
    cli = find_cli()
    if not cli:
        print('abcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_ab_cli)')
        return 0
    scs = list(scenarios())
    text = '\n'.join(scenario_line(s) for s in scs) + '\n'
    proc = subprocess.run([cli], input=text, capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [tuple(int(x) for x in l.split()) for l in proc.stdout.strip().splitlines() if l.strip()]
    bad = 0
    for i, s in enumerate(scs):
        exp = expected(s)
        if i >= len(got) or got[i] != exp:
            if bad < 10:
                print('  mismatch %s: C=%s py=%s' % (s, got[i] if i < len(got) else None, exp))
            bad += 1
    if bad:
        print('abcross: FAIL - %d/%d ability cases differ' % (bad, len(scs)))
        return 1
    print('abcross: PASS - %d movement ability cases agree with rules.py' % len(scs))
    return 0


if __name__ == '__main__':
    sys.exit(main())
