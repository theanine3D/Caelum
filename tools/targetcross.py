# targetcross.py - cross-check the readable-core target resolver against rules.py.
#
# caelum/core/pso_target.h is a C port of tools/rules.py's resolve_targets()
# and its Battle.Select* helpers. This tool rebuilds the same mock battle in
# rules.py, runs the C build's pso_target_cli over every mode (0..0x32) x three
# fixed input configs, and compares the resolved target sets (as instance
# handles). This pins the C port to the reference across all 49 modes.
#
#   python tools/targetcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_target_cli.exe', 'pso_target_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    """The record fields the resolver reads. `sel` is the range selector stored
    in bits 8-11 of record+0x80 (the inline grid row 4)."""

    def __init__(self, rid, rtype, species, cost, sel=0):
        self.id = rid
        self.type = rtype
        self.species = species
        self.cost = cost
        raw = bytearray(0x128)
        raw[0x80:0x84] = (sel << 8).to_bytes(4, 'big')
        self.raw = bytes(raw)


def build_battle():
    b = rules.Battle()
    b.players[3].valid = False
    recs = [FakeRecord(0x10, 0, 0x00, 0, sel=2),   # card0, horizontal-3 range
            FakeRecord(0x11, 3, 0x0A, 5),
            FakeRecord(0x12, 2, 0x00, 0, sel=6),   # card2, whole-field range
            FakeRecord(0x20, 0, 0x00, 0),
            FakeRecord(0x21, 3, 0x0B, 1),
            FakeRecord(0x30, 0, 0x01, 0),
            FakeRecord(0x31, 3, 0x0A, 4),
            FakeRecord(0x32, 2, 0x00, 0)]
    specs = [(0, 0, 20, 20, 2, 2), (0, 1, 10, 12, 3, 3), (0, 2, 5, 5, 2, 3),
             (1, 0, 15, 15, 8, 8), (1, 1, 4, 4, 9, 8),
             (2, 0, 18, 18, 12, 12), (2, 1, 8, 8, 11, 12), (2, 2, 6, 6, 12, 11)]
    cards = []
    for i, (owner, slot, hp, mhp, x, y) in enumerate(specs):
        c = rules.LiveCard(b, recs[i], owner, slot, hp=mhp, ap=0, tp=0, x=x, y=y)
        c.cur_hp = hp
        if i == 1:
            c.pass_through = True
        if i == 6:
            c.status.append(rules.StatusSlot(0x0B))
        if i == 7:
            c.pass_through = True
        cards.append(c)
    b.players[0].sc = cards[0]
    b.players[0].board[0] = cards[1]
    b.players[0].board[1] = cards[2]
    b.players[1].sc = cards[3]
    b.players[1].board[0] = cards[4]
    b.players[2].sc = cards[5]
    b.players[2].board[0] = cards[6]
    b.players[2].board[1] = cards[7]
    return b, cards


def run_py(b, cards, mode, config):
    h = [c.instance_id for c in cards]
    if config == 0:
        source, subject, target = None, h[1], 0xFFFF
        plan = rules.Plan(handle=h[2])
    elif config == 1:
        source, subject, target = cards[2], h[0], h[4]
        plan = rules.Plan(handle=0xFFFF, targets=[h[1], h[3]])
    else:
        source, subject, target = cards[1], h[1], 0xFFFF
        plan = rules.Plan(handle=h[2], slots=[h[1], h[2], h[5]])
    out = rules.resolve_targets(b, source, subject, target, plan, mode, False)
    return [c.instance_id for c in out]


def main():
    cli = find_cli()
    if not cli:
        print('targetcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_target_cli)')
        return 0

    b, cards = build_battle()
    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    if proc.returncode != 0:
        print('targetcross: FAIL - C CLI exited %d' % proc.returncode)
        return 1

    bad = total = 0
    for line in proc.stdout.splitlines():
        parts = line.split()
        if len(parts) < 3:
            continue
        mode, cfg, n = int(parts[0]), int(parts[1]), int(parts[2])
        got = [int(x) for x in parts[3:]]
        if len(got) != n:
            print('targetcross: FAIL - malformed line %r' % line)
            return 1
        exp = run_py(b, cards, mode, cfg)
        total += 1
        if got != exp:
            if bad < 12:
                print('  mismatch mode=0x%02X cfg=%d C=%s py=%s'
                      % (mode, cfg, got, exp))
            bad += 1
    if bad:
        print('targetcross: FAIL - %d/%d resolver cases differ' % (bad, total))
        return 1
    print('targetcross: PASS - %d resolver cases (modes 0..0x32 x 3) agree with rules.py'
          % total)
    return 0


if __name__ == '__main__':
    sys.exit(main())
