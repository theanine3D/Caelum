# movecross.py - cross-check pso_move.h (move points + step cost) against rules.py.
#
# caelum/core/pso_move.h holds pso_move_points (PSO3_Card_GetMovePoints
# 0x8027469C) and pso_step_cost (PSO3_Pathfind_StepCost 0x8027350C). This tool
# enumerates status sets, base MV, assist codes and step bases, feeds each
# scenario to pso_move_cli and compares with rules.py's move_points /
# pathfind_step_cost.
#
#   python tools/movecross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import itertools
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (op, param, rank) status sets
STATUSES = [[], [(0x6A, 3, 1)], [(0x40, 2, 1)], [(0x6A, 3, 1), (0x40, 2, 1)],
            [(0x12, 0, 1)], [(0x15, 0, 1)], [(0x28, 2, 1)], [(0x15, 0, 1), (0x28, 2, 1)]]
ASSISTS = [[], [0x35], [0x1B]]


def find_cli():
    for cand in ('pso_move_cli.exe', 'pso_move_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


class FakeRecord:
    def __init__(self, mv):
        self.id = 0x50
        self.type = 3
        self.species = 0x01
        self.cost = 1
        self.mv = mv
        self.slots = []
        self.raw = bytes(0x128)

    def stat(self, name):
        return (0, self.mv)


def scenarios():
    for statuses, base_mv, assist, step_extra in itertools.product(
            STATUSES, (4, 20), ASSISTS, (0, 2)):
        yield base_mv, 3, step_extra, statuses, assist


def scenario_line(s):
    base_mv, step_base, step_extra, statuses, assist = s
    toks = [str(base_mv), str(step_base), str(step_extra), str(len(statuses))]
    for (op, pr, rk) in statuses:
        toks += [str(op), str(pr), str(rk)]
    toks.append(str(len(assist)))
    toks += [str(x) for x in assist]
    return ' '.join(toks)


def expected(s):
    base_mv, step_base, step_extra, statuses, assist = s
    b = rules.Battle()
    card = rules.LiveCard(b, FakeRecord(base_mv), 0, 0, hp=1, ap=0, tp=0)
    card.cur_hp = 1
    for (op, pr, rk) in statuses:
        card.status.append(rules.StatusSlot(op, mag=pr, rank=rk))
    b.players[0].assist_codes = list(assist)
    return (rules.move_points(b, card), rules.pathfind_step_cost(card, step_base, step_extra))


def main():
    cli = find_cli()
    if not cli:
        print('movecross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_move_cli)')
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
        print('movecross: FAIL - %d/%d move cases differ' % (bad, len(scs)))
        return 1
    print('movecross: PASS - %d move/step-cost cases agree with rules.py' % len(scs))
    return 0


if __name__ == '__main__':
    sys.exit(main())
