# condcross.py - cross-check pso_cond_eval.h against rules.py eval_condition.
#
# caelum/core/pso_cond_eval.h is the C port of PSO3_CardCond_Evaluate
# (0x80248968). This tool feeds an identical mock battle dataset to the C CLI
# (caelum/core/cond_cli.c) and to a matching mock object graph used with the
# real tools/rules.py eval_condition, then compares the 0/1 result of every
# shipped condition plus edge cases.
#
#   python tools/condcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import rules  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

G = dict(plan_valid=1, plan_handle=0, dice=5, arg=2, mode=0, suppressed=0,
         missing=0, subject=0, source=1, other=2)

RECORDS = [
    (0, 0x0b, 0, 3, ['c3']),
    (1, 0x0c, 2, 1, ['C8']),
    (2, 0x20, 0, 5, []),
    (20, 0x20, 0, 1, []),
    (21, 0x24, 0, 1, []),
]

# handle, valid, hp, power, turn, combo, def, pass, ap, flags, owner, record, status
CARDS = [
    (0, 1, 5, 7, 4, 0, 0, 1, 2, 0x1e032, 0, 0, [(0x0b, 1, 0), (0x43, 1, 0), (0x78, 1, 1)]),
    (1, 1, 2, 9, 4, 1, 1, 0, 3, 0x2, 0, 1, []),
    (2, 1, 8, 3, 0, 0, 0, 0, 2, 0x1e00, 1, 2, [(0x78, 1, 1)]),
]

PLAYERS = [(0, [0, 1]), (1, [2])]
PLAN = dict(targets=[1, 2], slots=[20, 21])

CONDS = [
    'C78', 'C87', 'c12', 'c21', 'c34', 'c43', 'c56', 'c65',
    'd03', 'd11', 'd13', 'd14', 'd15', 'd23', 'd24', 'd29',
    'd33', 'd39', 'd44', 'd45', 'd49', 'd55', 'd59', 'd66', 'd69',
    'h04', 'h08', 'h10', 'i02', 'i03', 'i05',
    'n00', 'n01', 'n02', 'n03', 'n04', 'n05', 'n06', 'n07', 'n08', 'n09',
    'n10', 'n11', 'n12', 'n13', 'n14', 'n15', 'n16', 'n17', 'n18', 'n19', 'n20',
    'n21', 'n22', 'n23', 'n24', 'b9', 'b3', 'm9', 'm3',
    'o01', 'o11', 'r25', 'r30', 'r35', 'r40', 'r50', 'r60', 'r70',
    's12', 's13', 's49', 't06', 't08', 't10',
]


def dataset_text():
    lines = []
    lines.append('G %d %d %d %d %d %d %d %d %d %d' % (
        G['plan_valid'], G['plan_handle'], G['dice'], G['arg'], G['mode'],
        G['suppressed'], G['missing'], G['subject'], G['source'], G['other']))
    for rid, sp, ty, cost, slots in RECORDS:
        lines.append('R %d %d %d %d %d %s' % (rid, sp, ty, cost, len(slots), ' '.join(slots)))
    for c in CARDS:
        h, valid, hp, pw, tn, cb, df, ps, ap, fl, ow, rc, st = c
        parts = ['C', str(h), str(valid), str(hp), str(pw), str(tn), str(cb), str(df),
                 str(ps), str(ap), hex(fl), str(ow), str(rc), str(len(st))]
        for eff, src, ex in st:
            parts += [str(eff), str(src), str(ex)]
        lines.append(' '.join(parts))
    for idx, board in PLAYERS:
        lines.append('P %d %d %s' % (idx, len(board), ' '.join(str(h) for h in board)))
    lines.append('L %d %s %d %s' % (len(PLAN['targets']),
                                    ' '.join(str(h) for h in PLAN['targets']),
                                    len(PLAN['slots']),
                                    ' '.join(str(r) for r in PLAN['slots'])))
    for c in CONDS:
        lines.append('Q ' + c)
    return '\n'.join(lines) + '\n'


# --- rules.py mock object graph (fed the same dataset) ---------------------
class Slot:
    def __init__(self, cond):
        self.cond = cond


class Record:
    def __init__(self, rid, species, ty, cost, slots):
        self.id, self.species, self.type, self.cost = rid, species, ty, cost
        self.slots = [Slot(c) for c in slots]


class Status:
    def __init__(self, eff, src, extra):
        self.eff, self.src_card, self.extra = eff, src, extra


class Card:
    def __init__(self, handle, valid, hp, power, turn, combo, defc, passthru, ap,
                 flags, owner, record, status):
        self.handle, self.instance_id = handle, handle
        self.valid, self.cur_hp, self.power, self.turn_counter = valid, hp, power, turn
        self.combo_depth, self.defence_count, self.pass_through = combo, defc, passthru
        self.cur_ap, self.flags, self.owner, self.record = ap, flags, owner, record
        self.status = [Status(*s) for s in status]

    def flag_test(self, mask):
        return (self.flags & mask) != 0

    def find_status(self, code, source=None, extra=None):
        for s in self.status:
            if s.eff == code or code == 0x78:
                if source is not None and s.src_card != source.instance_id:
                    continue
                if extra is not None and s.extra != extra:
                    continue
                return s
        return None


class Player:
    def __init__(self, index, board):
        self.index, self.board = index, board


class Battle:
    def __init__(self, cards, records, players, dice_missing):
        self._cards, self._records = cards, records
        self.players, self.dice_ctx_missing = players, dice_missing

    def card_of(self, h):
        return self._cards.get(h)

    def player_of(self, card):
        return self.players[card.owner] if card is not None else None

    def record_of_id(self, cid):
        return self._records.get(cid)

    def player_mask(self, which, index):
        return 1 << (index + (0 if which == 0x15 else 4))


class Plan:
    def __init__(self, handle, targets, slots):
        self.handle, self.targets, self.slots = handle, targets, slots


class Ctx:
    def __init__(self, battle, subject, source, other, plan, dice, arg, mode, suppressed):
        self.battle, self.subject, self.source, self.other = battle, subject, source, other
        self.plan, self.dice, self.arg, self.mode = plan, dice, arg, mode
        self.suppressed, self.dice_consulted = suppressed, False


def build_ctx():
    records = {rid: Record(rid, sp, ty, cost, slots) for rid, sp, ty, cost, slots in RECORDS}
    cards = {}
    for c in CARDS:
        cards[c[0]] = Card(c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8],
                           c[9], c[10], records[c[11]], c[12])
    players = [Player(i, [cards[h] for h in b]) for i, b in PLAYERS]
    while len(players) < 4:
        players.append(Player(len(players), []))
    battle = Battle(cards, records, players, bool(G['missing']))
    plan = Plan(G['plan_handle'], PLAN['targets'], PLAN['slots'])
    return Ctx(battle, cards[G['subject']], cards[G['source']], cards[G['other']],
               plan, G['dice'], G['arg'], G['mode'], bool(G['suppressed']))


def find_cli():
    for cand in ('pso_cond_cli.exe', 'pso_cond_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def main():
    cli = find_cli()
    if not cli:
        print('condcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_cond_cli)')
        return 0
    proc = subprocess.run([cli], input=dataset_text(), capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [int(l) for l in proc.stdout.strip().splitlines() if l.strip()]
    ctx = build_ctx()
    bad = 0
    for i, c in enumerate(CONDS):
        exp = 1 if rules.eval_condition(c, ctx) else 0
        if i >= len(got) or got[i] != exp:
            if bad < 12:
                print('  mismatch %-4s: C=%s py=%s' % (c, got[i] if i < len(got) else None, exp))
            bad += 1
    if bad:
        print('condcross: FAIL - %d/%d conditions differ' % (bad, len(CONDS)))
        return 1
    print('condcross: PASS - %d condition cases agree with rules.py' % len(CONDS))
    return 0


if __name__ == '__main__':
    sys.exit(main())
