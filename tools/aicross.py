# aicross.py - cross-check pso_ai.h against tools/aiprm.py.
#
# caelum/core/pso_ai.h ports the pure AI-planner helpers documented (and
# verified) in tools/aiprm.py. This tool feeds identical scenarios to the C CLI
# (caelum/core/ai_cli.c) and to aiprm.py and compares the results.
#
#   python tools/aicross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import aiprm  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def W(code):
    return (code * 7 + 3) % 11


LABELS = {'': 0, 'escape': 1, 'approch': 2, 'attack': 3, 'guard': 4}


def plan_scenario(ne, commit, ci, cc, sc, faction, scp, phase, br, ar, br2, astep, events):
    steps = [dict(action_type=0) for _ in range(8)]
    counts = dict(begin=0, apply=0, refresh=0, append=0, repeat=0, reset=0, reset_alt=0)

    def apply_step(step):
        counts['apply'] += 1

    def refresh():
        counts['refresh'] += 1

    def append_step(step):
        counts['append'] += 1

    def repeat_penalty():
        counts['repeat'] += 1

    def reset_state():
        counts['reset'] += 1

    def reset_state_alt():
        counts['reset_alt'] += 1

    def begin():
        counts['begin'] += 1
        return bool(br)

    def plan_step_a(step):
        step['action_type'] = astep
        return ar

    def plan_step_b(step, cand):
        return br2

    st = dict(commit=commit, cand_index=ci, cand_count=cc, step_count=sc, faction=faction,
              sc_present=bool(scp), phase=phase, steps=steps, candidates=list(range(8)),
              apply_step=apply_step, refresh=refresh, append_step=append_step,
              repeat_penalty=repeat_penalty, reset_state=reset_state,
              reset_state_alt=reset_state_alt, plan_step_a=plan_step_a,
              plan_step_b=plan_step_b, begin=begin)
    for ev in events:
        aiprm.plan_driver(st, ev)
    parts = [st['phase'], st['commit'], st['cand_index'], st['cand_count'], st['step_count'],
             counts['begin'], counts['apply'], counts['refresh'], counts['append'],
             counts['repeat'], counts['reset'], counts['reset_alt']]
    return ' '.join(str(int(x)) for x in parts)


def fmt_step(s):
    parts = [s['action_type'], s['actor'], s['source_field'], s['source_instance'],
             s['target_id'], s['kind'], s['move_cost'], s['owner'], s['is_assist'],
             s['target_x'], s['target_y'], s['best_slot'], s['in_place_flag'],
             LABELS.get(s.get('label', ''), 0), len(s['target_ids'])]
    parts += list(s['target_ids'])
    parts += [len(s['combo_ids'])] + list(s['combo_ids'])
    return ' '.join(str(x) for x in parts)


class FakeRecord:
    pass


def find_cli():
    for cand in ('pso_ai_cli.exe', 'pso_ai_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def scenarios():
    """Yield (cli_line, expected_string)."""
    # behaviour_flag
    for f, g, h in [(0, 1, 2), (3, 2, 1), (5, 5, 5), (1, 0, 0)]:
        yield ('B %d %d %d' % (f, g, h), str(aiprm.ai_behaviour_flag(f, g, h)))
    # effective_move_range
    for cap, mv in [(3, 5), (7, 2), (0, 0), (4, 4)]:
        yield ('M %d %d' % (cap, mv), str(aiprm.ai_effective_move_range(cap, mv)))
    # apply_plan_continuity_bonus
    for step_id, weight, steps in [(7, 0x54, [(7, 0), (7, 3), (8, 1)]),
                                   (5, 3, [(5, 2), (6, 0)]),
                                   (1, 0x5B, [(1, 4), (1, 3)])]:
        sc = aiprm.apply_plan_continuity_bonus([0] * 5, steps, step_id, weight)
        line = 'N %d %d %d %s' % (step_id, weight, len(steps),
                                  ' '.join('%d %d' % s for s in steps))
        yield (line, ' '.join(str(x) for x in sc))
    # choose_escape_square
    for own, rows in [(100, [(10, 3, 1), (11, 2, 5), (12, 2, 2)]),
                      (10, [(10, 0, 0), (11, 1, 4)]),
                      (5, [])]:
        reach = [r[0] for r in rows]
        tm = {r[0]: r[1] for r in rows}
        cm = {r[0]: r[2] for r in rows}
        exp = aiprm.choose_escape_square(reach, own, lambda s: tm[s], lambda s: cm[s])
        exp = -1 if exp is None else exp
        line = 'S %d %d %s' % (own, len(rows), ' '.join('%d %d %d' % r for r in rows))
        yield (line, str(exp))
    # choose_guard_square
    for rows in [[(20, 1, 4, 9), (21, 1, 3, 8), (22, 0, 1, 1), (23, 1, 3, 7)],
                 [(30, 1, 2, 5)], [(40, 0, 0, 0)]]:
        lines_ = [r[0] for r in rows]
        rm = {r[0]: r[1] for r in rows}
        em = {r[0]: r[2] for r in rows}
        om = {r[0]: r[3] for r in rows}
        best, own = aiprm.choose_guard_square(lines_, lambda s: rm[s] != 0,
                                              lambda s: em[s], lambda s: om[s])
        exp = (-1 if best is None else best, 0 if own is None else own)
        line = 'G %d %s' % (len(rows), ' '.join('%d %d %d %d' % r for r in rows))
        yield (line, '%d %d' % exp)
    # choose_approach_card
    for tx, ty, rand_ok, cards in [(0, 0, 0, [(0, 5, 1), (1, 2, 2), (0, 9, 9)]),
                                   (0, 0, 1, [(0, 5, 1), (1, 2, 2), (0, 9, 9)]),
                                   (3, 3, 0, [(0, 0, 0), (0, 10, 10)])]:
        pcards = [{'field1': c[0], 'pos': (c[1], c[2])} for c in cards]
        manh = lambda a, b: abs(a[0] - b[0]) + abs(a[1] - b[1])
        exp = aiprm.choose_approach_card(pcards, (tx, ty), bool(rand_ok), manh)
        line = 'A %d %d %d %d %s' % (tx, ty, rand_ok, len(cards),
                                     ' '.join('%d %d %d' % c for c in cards))
        yield (line, str(exp))
    # select_plan_mode
    for own, param, c37, c3e, c46 in [(1, 0, 7, 8, 9), (0, 0, 7, 8, 9), (0, 2, 7, 8, 9),
                                      (0, 1, 7, 8, 9), (0, 3, 7, 8, 9), (0, 5, 7, 8, 9),
                                      (0, -1, 7, 8, 9)]:
        exp = aiprm.select_plan_mode(bool(own), param, lambda: c37, lambda: c3e, lambda: c46)
        yield ('P %d %d %d %d %d' % (own, param, c37, c3e, c46), str(exp))
    # choose_strategy_37 / 3a
    for hp, self_, act, opt, area, ctx2, steps in [
            (1, 1, 3, 0, 1, 1, [(9, 0), (9, 3)]),
            (0, 1, 0, 1, 0, 0, []),
            (1, 0, 3, 1, 1, 1, [(4, 1)]),
            (0, 0, 0, 3, 0, 0, [(2, 3)])]:
        sid = 9
        exp = aiprm.ai_choose_strategy_37(bool(hp), bool(self_), act, opt, bool(area),
                                          bool(ctx2), steps, sid, W)
        line = 'H %d %d %d %d %d %d %d %d %s' % (hp, self_, act, opt, area, ctx2,
                                                 len(steps), sid,
                                                 ' '.join('%d %d' % s for s in steps))
        yield (line, str(exp))
        exp3a = aiprm.ai_choose_strategy_3a(bool(hp), bool(self_), act, opt, bool(area),
                                            bool(ctx2), False, steps, sid, W)
        line3a = 'K %d %d %d %d %d %d %d %d %d %s' % (hp, self_, act, opt, area, ctx2, 0,
                                                      len(steps), sid,
                                                      ' '.join('%d %d' % s for s in steps))
        yield (line3a, str(exp3a))
    # plan_executor_for_mode
    for mode in [-1, 0, 1, 2, 3, 4]:
        name = aiprm.plan_executor_for_mode(mode)
        exp = {'set_card': 1, 'escape': 2, 'attack': 3}.get(name, 0)
        yield ('E %d' % mode, str(exp))
    # ai_target_hunter / _arkz
    for lc, osc, tsc, mxhp, mxdist, off in [
            (1, (5, 0, 0), (4, 1, 0), 9, 10, 0),
            (2, (5, 2, 2), (7, 6, 6), 9, 3, 0),
            (3, (5, 2, 2), (7, 3, 4), 7, 2, 0),
            (5, (5, 2, 2), (5, 2, 2), 4, 0, 0),
            (1, (5, 0, 0), (4, 1, 0), 9, 10, 3)]:
        exp = aiprm.ai_target_hunter(lc, osc, tsc, mxhp, mxdist, W, off)
        line = 'T %d %d %d %d %d %d %d %d %d %d' % (lc, osc[0], osc[1], osc[2],
                                                     tsc[0], tsc[1], tsc[2], mxhp,
                                                     mxdist, off)
        yield (line, str(exp))
    # enumerate_action_combos
    for base_card, max_size, capacity, budget, cands in [
            (0, 2, 10, 100, [0, 1, 2]),
            (0, 3, 10, 5, [0, 1, 2, 3]),
            (0, 1, 10, 100, [0, 1]),
            (0, 3, 3, 100, [0, 1, 2, 3, 4])]:
        out = []
        combo = aiprm.make_combo()
        aiprm.enumerate_action_combos(
            base_card, cands, budget, max_size, out, capacity, combo, 0,
            lambda c: c + 6, lambda c: c + 8, lambda cid: cid,
            lambda c: 1 << (c % 3), lambda cid: (cid % 2) == 0,
            lambda a, b: True, lambda ids: sum(1 + (s % 3) for s in ids),
            lambda ids: sum(s % 5 for s in ids), lambda ids: 0)
        parts = [str(len(out))]
        for cb in out:
            cards = [(-1 if c is None else c) for c in cb['cards']]
            parts.append('| %d %d %d %d %d %d %d %s %s' % (
                cb['count'], cb['action_cost'], cb['sum_stat'], cb['flags'], cb['special'],
                cb['valid'], cb['tag'], ' '.join(str(x) for x in cards),
                ' '.join(str(x) for x in cb['stats'])))
        line = 'f %d %d %d %d %d %s' % (base_card, max_size, capacity, budget, len(cands),
                                        ' '.join(str(c) for c in cands))
        yield (line, ' '.join(parts))
    # enumerate_attack_combos
    REC = {0: [0x13], 1: [0x10, 0x11], 2: [0x10, 0x13], 3: [0x15], 4: [0x12],
           5: [0x10, 0x11, 0x12], 6: [0x14], 7: [0x11, 0x12], 8: [0x10],
           9: [0x11], 10: [0x12, 0x13]}
    DECK_TYPE = {0x10: 4, 0x11: 2, 0x12: 2, 0x13: 2, 0x14: 2, 0x15: 2, 0x16: 4}

    def recipe_of(v):
        return ([len(REC[v])] + REC[v]) if v in REC and REC[v] else None

    for faction, base_id, cands, budget, guard in [
            (0, 0x30, [(0x10, 1, 2, 1, 0), (0x11, 2, 3, 2, 1), (0x12, 3, 4, 4, 0)], 10, 5),
            (0, 0x30, [(0x11, 1, 2, 1, 0), (0x12, 2, 3, 2, 1)], 10, 5),
            (1, 0x30, [(0x10, 1, 2, 1, 0), (0x11, 2, 3, 2, 1), (0x12, 3, 4, 4, 0)], 10, 5),
            (0, 0x30, [(0x10, 1, 2, 1, 0), (0x11, 2, 3, 2, 1)], 2, 5),
            (0, 0x30, [(0x10, 1, 2, 1, 0)], 10, 0)]:
        deck_id = [c[0] for c in cands]
        cost = [c[1] for c in cands]
        stat = [c[2] for c in cands]
        flags = [c[3] for c in cands]
        rec2 = [c[4] for c in cands]
        candidates = list(range(len(cands)))
        combos = aiprm.enumerate_attack_combos(
            faction, base_id, candidates, budget, guard, W, recipe_of,
            lambda b, r: True, lambda c: deck_id[c], lambda i: DECK_TYPE.get(i, 0),
            lambda cs: sum(cost[c] for c in cs), lambda cs: sum(stat[c] for c in cs),
            lambda cs: 0, lambda s, c: rec2[c], lambda c: flags[c])
        parts = [str(len(combos))]
        for cb in combos:
            cards = list(cb['cards']) + [-1] * (6 - len(cb['cards']))
            parts.append('| %d %d %d %d %d %d %s' % (
                cb['count'], cb['action_cost'], cb['sum_stat'], cb['flags'],
                cb['special'], cb['tag'], ' '.join(str(x) for x in cards)))
        exp = ' '.join(parts)
        line = 'e %d %d %d %s %d %d' % (
            faction, base_id, len(cands),
            ' '.join('%d %d %d %d %d' % c for c in cands), budget, guard)
        yield (line, exp)
    # sim entries + combo record
    for cid, entries in [(5, [[1, 2, 3], [5], []]), (9, [[1, 2], [3, 4]]),
                         (0, [[], []])]:
        exp = aiprm.sim_scan_entries([{'ids': e} for e in entries], cid)
        line = 'g %d %d %s' % (cid, len(entries),
                               ' '.join('%d %s' % (len(e), ' '.join(str(x) for x in e))
                                        for e in entries))
        yield (line, '1' if exp else '0')
    for init, add in [(0, [1, 2, 3]), (35, [7, 8]), (36, [9]), (34, [1, 2, 3, 4])]:
        entry = {'ids': [0] * init}
        ret = aiprm.sim_append_values(entry, add)
        yield ('h %d %d %s' % (init, len(add), ' '.join(str(x) for x in add)),
               '%d %d' % (1 if ret else 0, len(entry['ids'])))
    for counts in [[3, 0, 2, 5], [1, 1, 1, 1], [0, 0, 0, 0]]:
        entries = [{'ids': [1] * c} for c in counts]
        aiprm.sim_reset_entries(entries)
        yield ('i %d %s' % (len(counts), ' '.join(str(c) for c in counts)),
               ' '.join(str(len(e['ids'])) for e in entries))
    for vals in [(10, 3, 4, 5, 6, 1, 0x19, [1, 2, 3, -1, -1, -1], [0, 1, 2, 0, 0, 0])]:
        (ss, cn, ac, fl, sp, vd, tg, cards, stats) = vals
        c = aiprm.make_combo()
        c['sum_stat'] = ss
        c['count'] = cn
        c['action_cost'] = ac
        c['flags'] = fl
        c['special'] = sp
        c['valid'] = vd
        c['tag'] = tg
        c['cards'] = list(cards)
        c['stats'] = list(stats)
        d = aiprm.copy_combo(c)
        exp = ' '.join(str(x) for x in [d['sum_stat'], d['count'], d['action_cost'],
                                        d['flags'], d['special'], d['valid'], d['tag']]
                       + d['cards'] + d['stats'])
        line = 'c %d %d %d %d %d %d %d %s %s' % (ss, cn, ac, fl, sp, vd, tg,
                                                 ' '.join(str(x) for x in cards),
                                                 ' '.join(str(x) for x in stats))
        yield (line, exp)
    # plan state machine / driver
    for args in [
            (3, 0, 0, 3, 0, 0, 1, 0, 1, 1, 0, 3, [1, 1, 1]),
            (4, 0, 0, 3, 0, 0, 1, 0, 1, 1, 0, 6, [1, 1, 1, 1]),
            (4, 0, 0, 3, 0, 1, 1, 0, 1, 1, 1, 0, [1, 1, 1, 1]),
            (2, 0, 0, 3, 0, 0, 0, 0, 1, 1, 0, 3, [1, 1]),
            (8, 0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 3, [1, 1, 1, 1, 1, 1, 1, 1]),
            (3, 0, 0, 3, 0, 2, 1, 0, 1, 1, 0, 3, [1, 1, 1]),
            (4, 0, 0, 3, 0, 0, 1, 0, 0, 1, 0, 3, [0, 1, 1, 1])]:
        ne = args[0]
        events = args[-1]
        yield ('q %d %d %d %d %d %d %d %d %d %d %d %d %s'
               % (ne, args[1], args[2], args[3], args[4], args[5], args[6], args[7],
                  args[8], args[9], args[10], args[11],
                  ' '.join(str(e) for e in events)),
               plan_scenario(*args))
    # plan-step builders
    for owner, sf, si, cid, cost, ia, slot, tx, ty in [
            (0, 3, 0x101, 0x22, 4, 0, 0, 0, 0),
            (1, 0, 0x200, 0x23, 2, 1, 7, 5, 6)]:
        s = aiprm.build_set_card_step(owner, sf, si, cid, cost, bool(ia), slot, tx, ty)
        yield ('j %d %d %d %d %d %d %d %d %d' % (owner, sf, si, cid, cost, ia, slot, tx, ty),
               fmt_step(s))
    for owner, sf, si, tid, x, y, mc in [(0, 1, 0x10, 9, 3, 4, 2), (1, 2, 0x20, 8, 0, 0, 5)]:
        yield ('k %d %d %d %d %d %d %d' % (owner, sf, si, tid, x, y, mc),
               fmt_step(aiprm.build_escape_step(owner, sf, si, tid, x, y, mc)))
        yield ('l %d %d %d %d %d %d %d' % (owner, sf, si, tid, x, y, mc),
               fmt_step(aiprm.build_approach_step(owner, sf, si, tid, x, y, mc)))
        yield ('n %d %d %d %d %d %d %d' % (owner, sf, si, tid, x, y, mc),
               fmt_step(aiprm.build_guard_step(owner, sf, si, tid, x, y, mc)))
    for owner, moved, sf, si, tid, bx, by, mc, ac, tids, cids, bs in [
            (0, 1, 0, 0x10, 7, 2, 3, 4, 0, (), (), 0),
            (1, 0, 5, 0x20, 6, 0, 0, 0, 3, (6, 9), (2, 3), 4)]:
        s = aiprm.build_attack_step(owner, bool(moved), sf, si, tid, bx, by, mc, ac,
                                    tids, cids, bs)
        line = 'm %d %d %d %d %d %d %d %d %d %d %s %d %s %d' % (
            owner, moved, sf, si, tid, bx, by, mc, ac, len(tids),
            ' '.join(str(x) for x in tids), len(cids),
            ' '.join(str(x) for x in cids), bs)
        yield (line, fmt_step(s))
    # ai_choose_strategy / _area
    for act, opt, dist, pp, steps, sid, base, cw in [
            (3, 1, 1, 0x30, [(9, 0)], 9, 0x46, 0x54),
            (0, 0, 5, 0x3C, [], 1, 0x46, 0x54),
            (2, 0, 0, 0x3B, [(4, 3)], 4, 0x4C, 0x5B),
            (1, 2, 2, 0x40, [(7, 1), (7, 3)], 7, 0x46, 0x54)]:
        exp = aiprm.ai_choose_strategy(act, opt, dist, pp, steps, sid, W, base, cw)
        yield ('F %d %d %d %d %d %d %d %d %s' % (act, opt, dist, pp, len(steps), sid,
                                                 base, cw,
                                                 ' '.join('%d %d' % s for s in steps)),
               str(exp))
    for act, opt, area, pp, steps, sid, base, cw in [
            (3, 0, 1, 0x40, [(2, 0)], 2, 0x3E, 0x54),
            (0, 0, 0, 0x50, [], 1, 0x3E, 0x54),
            (2, 1, 1, 0x4F, [(5, 3)], 5, 0x44, 0x5B)]:
        exp = aiprm.ai_choose_strategy_area(act, opt, bool(area), pp, steps, sid, W, base, cw)
        yield ('O %d %d %d %d %d %d %d %d %s' % (act, opt, area, pp, len(steps), sid,
                                                 base, cw,
                                                 ' '.join('%d %d' % s for s in steps)),
               str(exp))
    # ai_weight_for_card_entry
    for slot, cnt, lim, bc, fac in [(1, 2, 3, 2, 0), (0, 0, 1, 3, 0),
                                    (1, 4, 4, 5, 1), (0, 1, 0, 0, 0)]:
        yield ('W %d %d %d %d %d' % (slot, cnt, lim, bc, fac),
               str(aiprm.ai_weight_for_card_entry(bool(slot), cnt, lim, bc, W, fac)))
    # ai_picker_weights_arkz
    for present, oa, ea, oc, cr in [([1, 1, 1, 1], 0, 1, 1, 0),
                                    ([0, 1, 0, 1], 2, 0, 2, 1),
                                    ([0, 0, 0, 0], 1, 1, 3, 2)]:
        exp = aiprm.ai_picker_weights_arkz([bool(x) for x in present], oa, ea, oc, cr, W)
        yield ('U %s %d %d %d %d' % (' '.join(str(x) for x in present), oa, ea, oc, cr),
               ' '.join(str(x) for x in exp))
    # ai_picker_weights_hunter
    for present, ns, sub, oc, cr in [([1, 1, 1, 1, 1], 1, 1, 1, 0),
                                     ([0, 1, 0, 1, 0], 0, 0, 2, 1),
                                     ([1, 0, 1, 0, 1], 1, 0, 3, 2)]:
        exp = aiprm.ai_picker_weights_hunter([bool(x) for x in present], bool(ns),
                                             bool(sub), oc, cr, W)
        yield ('V %s %d %d %d %d' % (' '.join(str(x) for x in present), ns, sub, oc, cr),
               ' '.join(str(x) for x in exp))
    # ai_self_state_hunter / _arkz
    for lc, hp, mhp in [(1, 20, 100), (2, 40, 100), (4, 60, 100), (5, 90, 100),
                        (0, 10, 100)]:
        yield ('Y %d %d %d' % (lc, hp, mhp),
               str(aiprm.ai_self_state_hunter(lc, hp, mhp, W)))
    for opt, hp, mhp, area, c2 in [(1, 20, 100, 1, 0), (2, 50, 100, 3, 1),
                                   (4, 85, 100, 2, 0), (0, 0, 0, 0, 0)]:
        yield ('Z %d %d %d %d %d' % (opt, hp, mhp, area, c2),
               str(aiprm.ai_self_state_arkz(opt, hp, mhp, area, bool(c2), W)))
    # ai_score_candidates / ai_self_state_candidates
    for faction, osc, live, sc, cards, mxhp, mxdist, mind in [
            (0, (5, 0, 0), 2, (4, 3, 3), [(2, 4, 1, 0, 4, 4), (6, 6, 2, 2, 1, 1)], 9, 10, 3),
            (1, (5, 2, 2), 3, (7, 1, 0), [(3, 5, 0, 1, 0, 0)], 7, 2, 5),
            (0, (5, 0, 0), 1, (4, 1, 0), [], 9, 10, 0)]:
        tp = {'sc': sc, 'cards': cards}
        res = aiprm.ai_score_candidates(osc, live, tp, mxhp, mxdist, mind, W, faction)
        parts = [str(len(res))]
        for r in res:
            parts.append('| %d %d' % (r['kind'], r['score']))
        flat = [x for c in cards for x in c]
        line = 'y %d %d %d %d %d %d %d %d %d %d %d %s %d' % (
            faction, osc[0], osc[1], osc[2], live, sc[0], sc[1], sc[2], mxhp, mxdist,
            len(cards), ' '.join(str(x) for x in flat), mind)
        yield (line, ' '.join(parts))
    for base, cs in [(10, [1, 2, 3]), (0, []), (5, [0])]:
        res = aiprm.ai_self_state_candidates(base, cs)
        parts = [str(len(res))]
        for r in res:
            parts.append('| %d %d' % (r['kind'], r['score']))
        yield ('z %d %d %s' % (base, len(cs), ' '.join(str(x) for x in cs)),
               ' '.join(parts))
    # ai_priority_hunter_12_1e / _arkz
    for ap, hp, sub, tp, csc, off in [
            (0, 2, 1, 0, 1, 0), (2, 4, 2, 2, 0, 0), (4, 6, 0, 1, 1, 0),
            (7, 8, 1, 0, 0, 0), (3, 5, 0, 1, 1, 3)]:
        exp = aiprm.ai_priority_hunter_12_1e(ap, hp, sub, tp, bool(csc), W, off)
        yield ('x %d %d %d %d %d %d' % (ap, hp, sub, tp, csc, off), str(exp))
    # alternate-offset target scorers (0a_11 / 0d_14)
    for lc, osc, tsc, mxhp, mxdist, off in [
            (1, (5, 0, 0), (4, 1, 0), 9, 10, -0x15),
            (3, (5, 2, 2), (7, 3, 4), 7, 2, -0x15),
            (2, (5, 0, 0), (4, 1, 0), 9, 10, -0x12)]:
        exp = aiprm.ai_target_hunter(lc, osc, tsc, mxhp, mxdist, W, off)
        yield ('T %d %d %d %d %d %d %d %d %d %d' % (lc, osc[0], osc[1], osc[2], tsc[0],
                                                    tsc[1], tsc[2], mxhp, mxdist, off),
               str(exp))
    # ai_target_priority_hunter / _arkz
    for ap, hp, sub, tp, osc, tpos, mind, off in [
            (2, 4, 1, 0, (5, 0, 0), (1, 0), 3, 0),
            (4, 6, 2, 2, (5, 2, 2), (6, 5), 10, 0),
            (8, 10, 0, 1, (5, 2, 2), (2, 2), 0, 0),
            (9, 9, 1, 0, (0, 0, 0), (3, 4), 5, 0),
            (2, 4, 1, 0, (5, 0, 0), (1, 0), 3, 3)]:
        exp = aiprm.ai_target_priority_hunter(ap, hp, sub, tp, osc, tpos, mind, W, off)
        line = 'X %d %d %d %d %d %d %d %d %d %d' % (ap, hp, sub, tp, osc[1], osc[2],
                                                     tpos[0], tpos[1], mind, off)
        yield (line, str(exp))
    # apply_repeat_target_penalty
    for weight, cands, steps in [
            (0x53, [(1, 40, 0), (2, 50, 1), (3, 60, 0)], [(1, 0), (2, 2)]),
            (0x5A, [(5, 33, 2)], [(5, 1)]),
            (10, [(7, 100, 0)], [(8, 0)])]:
        pl = [dict(id=c[0], score=c[1], count=c[2]) for c in cands]
        res = aiprm.apply_repeat_target_penalty(pl, steps, weight)
        exp = ' '.join('%d %d %d' % (r['id'], r['score'], r['count']) for r in res)
        line = 'R %d %d %s %d %s' % (weight, len(cands),
                                     ' '.join('%d %d %d' % c for c in cands),
                                     len(steps),
                                     ' '.join('%d %d' % s for s in steps))
        yield (line, exp)


def main():
    cli = find_cli()
    if not cli:
        print('aicross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_ai_cli)')
        return 0
    cases = list(scenarios())
    text = '\n'.join(c[0] for c in cases) + '\n'
    proc = subprocess.run([cli], input=text, capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    bad = 0
    for i, (line, exp) in enumerate(cases):
        g = got[i] if i < len(got) else '<missing>'
        if g != exp:
            if bad < 12:
                print('  mismatch %r:\n    C  =%s\n    py =%s' % (line, g, exp))
            bad += 1
    if bad:
        print('aicross: FAIL - %d/%d AI helper cases differ' % (bad, len(cases)))
        return 1
    print('aicross: PASS - %d AI-planner helper cases agree with aiprm.py' % len(cases))
    return 0


if __name__ == '__main__':
    sys.exit(main())
