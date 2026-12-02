# pfcross.py - cross-check the readable movement flood against rules.py.
#
# caelum/core/pso_pathfind.h ports rules.py's pathfind_flood
# (PSO3_Pathfind_FloodStep 0x80278D10 / PSO3_Pathfind_ReachAndCost 0x80273FC0).
# This tool rebuilds the same boards in rules.py, feeds the scenario to
# pso_pf_cli and compares the reached grid.
#
#   python tools/pfcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# W H sx sy allow budget enter pass  tiles(rows)  occupied
SCENARIOS = [
    (9, 9, 4, 4, 2, 2, 0, 0, ["111111111"] * 9, []),
    (9, 9, 4, 4, 3, 3, 0, 0, ["111111111"] * 9, [(4, 5)]),
    (9, 9, 4, 4, 3, 5, 1, 0, ["111111111"] * 9, [(4, 5)]),
    (9, 9, 4, 4, 3, 6, 1, 1, ["111111111"] * 9, [(4, 5)]),
]


def find_cli():
    for cand in ('pso_pf_cli.exe', 'pso_pf_cli'):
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

    def stat(self, name):
        return (0, 1)


def scenario_text(s):
    W, H, sx, sy, allow, budget, enter, pass_, tiles, occ = s
    lines = ['%d %d %d %d %d %d %d %d' % (W, H, sx, sy, allow, budget, enter, pass_)]
    lines += list(tiles)
    lines.append(str(len(occ)))
    lines += ['%d %d' % (x, y) for (x, y) in occ]
    return '\n'.join(lines) + '\n'


def expected_grid(s):
    W, H, sx, sy, allow, budget, enter, pass_, tiles, occ = s
    b = rules.Battle(width=W, height=H, tiles=lambda x, y: int(tiles[y][x]))
    mover = rules.LiveCard(b, FakeRecord(0x01), 0, 0, hp=1, ap=0, tp=0, x=sx, y=sy)
    mover.cur_hp = 1
    b.players[0].sc = mover
    slot = 1
    for (x, y) in occ:
        c = rules.LiveCard(b, FakeRecord(0x10 + slot), 0, slot, hp=1, ap=0, tp=0, x=x, y=y)
        c.cur_hp = 1
        b.players[0].board[slot - 1] = c
        slot += 1
    rr = rules.pathfind_flood(b, mover, allow=allow, budget=budget,
                              enter_occupied=bool(enter), pass_through=bool(pass_))
    rg = rules.movement_range(b, mover, allow=allow, pass_through=bool(pass_))
    grid = [''.join('1' if (x, y) in rr else '0' for x in range(W)) for y in range(H)]
    rgrid = [''.join('1' if (x, y) in rg else '0' for x in range(W)) for y in range(H)]
    return ['count %d' % len(rr)] + grid + ['range %d' % len(rg)] + rgrid


def main():
    cli = find_cli()
    if not cli:
        print('pfcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_pf_cli)')
        return 0
    bad = total = 0
    for si, s in enumerate(SCENARIOS):
        proc = subprocess.run([cli], input=scenario_text(s), capture_output=True,
                              text=True, encoding='utf-8', errors='replace')
        got = [l for l in proc.stdout.strip().splitlines() if l != '']
        exp = expected_grid(s)
        total += 1
        if got != exp:
            if bad < 6:
                print('  mismatch scenario %d\n    C  =%s\n    py =%s' % (si, got, exp))
            bad += 1
    if bad:
        print('pfcross: FAIL - %d/%d floods differ' % (bad, total))
        return 1
    print('pfcross: PASS - %d movement floods + range BFS agree with rules.py' % total)
    return 0


if __name__ == '__main__':
    sys.exit(main())
