"""AIPrm.dat loader/validator - the AI weight tables (Phase-2 port artifact).

    python tools/aiprm.py [path]

`PSO3_AI_GetWeight` (0x8026B030) is `*(s16*)(tbl[+4] + id*2 + 0x18)` - a flat
s16 array indexed by literal IDs, where `tbl` is the AI context's weight-table
pointer. `PSO3_AI_LoadAIPrmFile` (0x8026B2BC) loads the disc file **AIPrm.dat**
into `r13[-0x42E8]` as a chain of variable-length records walked as
`next = cur + payload_size + 0x18`; `PSO3_AI_GetWeightRecordN` (0x8026B044)
returns the n-th record of that chain (n < 1 = the first):

    +0x00 u32  payload_size
    +0x04 s16  table_type   (0 = Hunters, 1 = Arkz)   \
    +0x06 s16  has_next     (0 terminates the chain)   /  = one u32 "flags":
                                                          flags = (table_type<<16)|has_next
    +0x08 char name[0x10]
    +0x18 s16  weights[payload_size / 2]

Payload is 0xF2 bytes (121 weights, ids 0x00-0x78) for type 0, or 0x100 bytes
(128 weights, ids 0x00-0x7F) for type 1; `table_type` must match the AI context's
faction (`ai_ctx[+0x20]`). See `aiprm_weights_dump.txt` for the decoded values and
ANALYSIS_PROGRESS.md ("COM / AI Opponent System") for the weight-ID meanings.

This tool is read-only: it parses the file, validates the chain, and exposes the
weights. It is validated by `tools/validate_all.py`.
"""
import os
import sys
import struct

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
DEFAULT = os.path.join(ROOT, 'pso_ep3_extracted', 'aiprm.dat')
HEADER = 0x18
PAYLOAD = {0: 0xF2, 1: 0x100}
TYPE_NAME = {0: 'Hunters', 1: 'Arkz'}


class Record:
    __slots__ = ('offset', 'size', 'table_type', 'has_next', 'name', 'weights')

    def __init__(self, offset, size, table_type, has_next, name, weights):
        self.offset, self.size = offset, size
        self.table_type, self.has_next = table_type, has_next
        self.name, self.weights = name, weights

    def weight(self, idx):
        """PSO3_AI_GetWeight: the s16 at weights[id]; -1 out of range."""
        return self.weights[idx] if 0 <= idx < len(self.weights) else -1

    def get_weight(self, idx):
        """Signed read matching the engine (weights are s16)."""
        return self.weight(idx)


def load(path=DEFAULT):
    """Parse the record chain. Returns (records, errors)."""
    b = open(path, 'rb').read()
    recs, errors = [], []
    off = 0
    while off + HEADER <= len(b):
        size = struct.unpack_from('>I', b, off)[0]
        ttype, has_next = struct.unpack_from('>hh', b, off + 4)
        name = b[off + 8:off + 8 + 0x10].split(b'\0')[0].decode('latin-1', 'replace')
        if ttype not in PAYLOAD:
            errors.append('record @0x%X: bad table_type %d' % (off, ttype))
            break
        if size != PAYLOAD[ttype]:
            errors.append('record @0x%X (%s): size 0x%X, expected 0x%X'
                          % (off, name, size, PAYLOAD[ttype]))
        end = off + HEADER + size
        if end > len(b):
            errors.append('record @0x%X: payload runs past EOF' % off)
            break
        w = list(struct.unpack_from('>%dh' % (size // 2), b, off + HEADER))
        recs.append(Record(off, size, ttype, has_next, name, w))
        if has_next == 0:
            off = end
            break
        off = end
    if off != len(b):
        errors.append('chain consumed 0x%X bytes, file is 0x%X' % (off, len(b)))
    return recs, errors


def record_at(records, n):
    """`PSO3_AI_GetWeightRecordN` (0x8026B044): the n-th record in the chain
    (n < 1 returns the first), walking `next = cur + payload_size + 0x18` and
    stopping at a record whose has_next is 0. Returns None past the end."""
    if n < 1:
        return records[0] if records else None
    i = 0
    while i < len(records):
        if records[i].has_next == 0:
            return None
        i += 1
        n -= 1
        if n == 0:
            return records[i] if i < len(records) else None
    return None


def find_weight_record(records, faction):
    """`PSO3_AI_FindWeightRecord` (0x8026B090): the FIRST record whose table_type
    equals `faction` (the default table for that side). Returns None if none."""
    for r in records:
        if r.table_type == faction:
            return r
    return None


def find(records, name):
    for r in records:
        if r.name == name:
            return r
    return None


def _f32(x):
    return struct.unpack('>f', struct.pack('>f', float(x)))[0]


AI_HP_TIERS = (0.2, 0.4, 0.6, 0.8)      # DOL floats @0x80583640..0x8058364C


def ai_self_state_hunter(live_count, cur_hp, max_hp, get_weight):
    """`PSO3_AI_ScoreHunter_SelfState_00_09` (0x8026F54C): the Hunters self-state
    scorer. The live-card count picks weight ids 0..4 (count 1, 2, 3, 4, >4) and
    the story character's HP ratio picks ids 5..9 (<=0.2, <=0.4, <=0.6, <=0.8,
    >0.8; thresholds read from the DOL). Returns the summed weight.
    `get_weight(id)` reads the chosen faction's AIPrm record."""
    n = live_count - 1
    if live_count == 1:
        score = get_weight(0)
    elif 1 <= n <= 3:
        score = get_weight(n)
    elif n > 3:
        score = get_weight(4)
    else:
        score = 0
    ratio = _f32(_f32(cur_hp) / _f32(max_hp)) if max_hp else 0.0
    if ratio <= AI_HP_TIERS[0]:
        score += get_weight(5)
    elif ratio <= AI_HP_TIERS[1]:
        score += get_weight(6)
    elif ratio <= AI_HP_TIERS[2]:
        score += get_weight(7)
    elif ratio <= AI_HP_TIERS[3]:
        score += get_weight(8)
    else:
        score += get_weight(9)
    return score


def ai_target_hunter(live_count, own_sc, target_sc, team_max_sc_hp, team_max_dist,
                     get_weight, id_offset=0):
    """`PSO3_AI_ScoreHunter_Target_1f_26` (0x8026EDC4): the Hunters target
    scorer. `own_sc`/`target_sc` are `(hp, x, y)` for the two story characters.
    Terms: live-count tier (ids 0x20..0x23 for count 1/2/3/>3); target inside
    Chebyshev radius 1 of the own SC (id 0x26, `GridRegion_BuildRadius` makes a
    square region); target SC HP < 6 (id 0x24); target SC HP <= the team's max SC
    HP (id 0x1F); Manhattan `GridDistance` to the target <= the team's max SC
    distance (id 0x25). Returns the sum.

    `id_offset` shifts every weight id; the Arkz counterpart
    `PSO3_AI_ScoreArkz_Target_22_29` (0x8026FA44) is term-for-term identical with
    `id_offset=3` (verified in code), so `ai_target_arkz` below reuses this."""
    w = (lambda i: get_weight(i + id_offset))
    n = live_count - 1
    if live_count == 1:
        score = w(0x20)
    elif n == 1:
        score = w(0x21)
    elif n == 2:
        score = w(0x22)
    elif n > 2:
        score = w(0x23)
    else:
        score = 0
    ohp, ox, oy = own_sc
    thp, tx, ty = target_sc
    if max(abs(tx - ox), abs(ty - oy)) <= 1:
        score += w(0x26)
    if thp < 6:
        score += w(0x24)
    if thp <= team_max_sc_hp:
        score += w(0x1F)
    if abs(tx - ox) + abs(ty - oy) <= team_max_dist:
        score += w(0x25)
    return score


def ai_target_arkz(live_count, own_sc, target_sc, team_max_sc_hp, team_max_dist,
                   get_weight):
    """`PSO3_AI_ScoreArkz_Target_22_29` (0x8026FA44) = `ai_target_hunter` with
    every weight id +3 (verified term-for-term in code)."""
    return ai_target_hunter(live_count, own_sc, target_sc, team_max_sc_hp,
                            team_max_dist, get_weight, id_offset=3)


def ai_self_state_arkz(option_count, cur_hp, max_hp, area_overlap_count, ctx_flag2,
                       get_weight):
    """`PSO3_AI_ScoreArkz_SelfState_00_0c` (0x802701CC): the Arkz self-state
    scorer. `option_count` is the AI ctx field at +0x50 (an option/creature count
    - FLAGGED; the engine reads `ctx[+0x50]`, not `CountLiveCards`). Terms:
    option-count tier (ids 0..3 for 1/2/3/>3); SC HP-ratio tier (ids 4..8, same
    0.2/0.4/0.6/0.8 thresholds); team area-overlap count minus 1 (ids 0x0A..0x0C
    for 2/3/>3); the ctx flag bit 2 (id 9). Returns the sum."""
    n = option_count - 1
    if option_count == 1:
        score = get_weight(0)
    elif n == 1:
        score = get_weight(1)
    elif n == 2:
        score = get_weight(2)
    elif n > 2:
        score = get_weight(3)
    else:
        score = 0
    ratio = _f32(_f32(cur_hp) / _f32(max_hp)) if max_hp else 0.0
    if ratio <= AI_HP_TIERS[0]:
        score += get_weight(4)
    elif ratio <= AI_HP_TIERS[1]:
        score += get_weight(5)
    elif ratio <= AI_HP_TIERS[2]:
        score += get_weight(6)
    elif ratio <= AI_HP_TIERS[3]:
        score += get_weight(7)
    else:
        score += get_weight(8)
    m = area_overlap_count - 1
    if m == 1:
        score += get_weight(0x0A)
    elif m == 2:
        score += get_weight(0x0B)
    elif m > 2:
        score += get_weight(0x0C)
    if ctx_flag2:
        score += get_weight(9)
    return score


def ai_target_priority_hunter(target_ap, target_hp, target_subcat, target_tp, own_sc,
                              target_pos, team_min_dist, get_weight, id_offset=0):
    """`PSO3_AI_ScoreHunter_TargetPriority_27_36` (0x8026EA9C): the Hunters
    per-card target-priority scorer. Terms: target AP (record+0x4F) tiers
    0x27..0x2B (<3/<5/<7/<9/>=9); target HP tiers 0x2C..0x2F (<3/<5/<7/<9) plus
    0x30 when HP > 8; target inside Chebyshev radius 1 of the own SC (0x36);
    target sub-category record[+0x8C] 1 -> 0x31 / 2 -> 0x32; target TP
    (record+0x53) < 1 -> 0x34 else 0x33; Manhattan distance to the target <= the
    same team's min distance to a board card (0x35). Returns the sum.

    `id_offset` shifts every weight id; the Arkz counterpart
    `PSO3_AI_ScoreArkz_TargetPriority_2a_39` (0x8026F71C) is term-for-term
    identical with `id_offset=3` (verified in code), so `ai_target_priority_arkz`
    below reuses this."""
    w = (lambda i: get_weight(i + id_offset))
    score = 0
    if target_ap < 3:
        score += w(0x27)
    elif target_ap < 5:
        score += w(0x28)
    elif target_ap < 7:
        score += w(0x29)
    elif target_ap < 9:
        score += w(0x2A)
    else:
        score += w(0x2B)
    if target_hp < 3:
        score += w(0x2C)
    elif target_hp < 5:
        score += w(0x2D)
    elif target_hp < 7:
        score += w(0x2E)
    elif target_hp < 9:
        score += w(0x2F)
    if target_hp > 8:
        score += w(0x30)
    _, ox, oy = own_sc
    tx, ty = target_pos
    if max(abs(tx - ox), abs(ty - oy)) <= 1:
        score += w(0x36)
    if target_subcat == 1:
        score += w(0x31)
    elif target_subcat == 2:
        score += w(0x32)
    if target_tp < 1:
        score += w(0x34)
    else:
        score += w(0x33)
    if abs(tx - ox) + abs(ty - oy) <= team_min_dist:
        score += w(0x35)
    return score


def ai_target_priority_arkz(target_ap, target_hp, target_subcat, target_tp, own_sc,
                            target_pos, team_min_dist, get_weight):
    """`PSO3_AI_ScoreArkz_TargetPriority_2a_39` (0x8026F71C) = the Hunter
    per-card priority scorer with every weight id +3 (verified term-for-term)."""
    return ai_target_priority_hunter(target_ap, target_hp, target_subcat, target_tp,
                                     own_sc, target_pos, team_min_dist, get_weight,
                                     id_offset=3)


def ai_target_hunter_0a11(live_count, own_sc, target_sc, team_max_sc_hp,
                          team_max_dist, get_weight):
    """`PSO3_AI_ScoreHunter_0a_11` (0x8026F314) = `ai_target_hunter` with every
    weight id -0x15 (verified term-for-term: ids 0xB/0xC/0xD/0xE/0xF/0xA/0x10/0x11).
    This is the second Hunters target-scorer category (the id map pairs ids
    0x0A..0x11 with this function, 0x1F..0x26 with `ai_target_hunter`)."""
    return ai_target_hunter(live_count, own_sc, target_sc, team_max_sc_hp,
                            team_max_dist, get_weight, id_offset=-0x15)


def ai_priority_hunter_12_1e(target_ap, target_hp, target_subcat, target_tp,
                             closest_teammate_sc, get_weight, id_offset=0):
    """`PSO3_AI_ScoreHunter_12_1e` (0x8026EFFC): the second Hunters per-card
    priority scorer. Terms: target AP (record+0x4F) == 0 -> 0x12, 1-2 -> 0x13,
    3-4 -> 0x14, 5-6 -> 0x15, >=7 -> 0x16; target HP <3 -> 0x17, 3-4 -> 0x18,
    5-6 -> 0x19, >=7 -> 0x1A; sub-category 1 -> 0x1B / 2 -> 0x1C; TP <1 -> 0x1E
    else 0x1D; and 0x10 when the target's owning SC is the closest same-team SC
    (`closest_teammate_sc`, which must already fold in the engine's "some same-team
    player has field28 == 0" guard). Returns the sum.

    `id_offset` shifts every id; the Arkz counterpart
    `PSO3_AI_ScoreArkz_CardStats_15_21` (0x8026FC7C) is term-for-term identical
    with `id_offset=3` (verified in code)."""
    w = (lambda i: get_weight(i + id_offset))
    score = 0
    if target_ap == 0:
        score += w(0x12)
    elif target_ap < 3:
        score += w(0x13)
    elif target_ap < 5:
        score += w(0x14)
    elif target_ap < 7:
        score += w(0x15)
    elif target_ap > 6:
        score += w(0x16)
    if target_hp < 3:
        score += w(0x17)
    elif target_hp < 5:
        score += w(0x18)
    elif target_hp < 7:
        score += w(0x19)
    elif target_hp > 6:
        score += w(0x1A)
    if target_subcat == 1:
        score += w(0x1B)
    elif target_subcat == 2:
        score += w(0x1C)
    if target_tp < 1:
        score += w(0x1E)
    else:
        score += w(0x1D)
    if closest_teammate_sc:
        score += w(0x10)
    return score


def ai_target_arkz_0d14(live_count, own_sc, target_sc, team_max_sc_hp,
                        team_max_dist, get_weight):
    """`PSO3_AI_ScoreArkz_Target_0d_14` (0x8026FF94) = `ai_target_hunter` with
    every id -0x12 (the Arkz counterpart of the 0a_11 category)."""
    return ai_target_hunter(live_count, own_sc, target_sc, team_max_sc_hp,
                            team_max_dist, get_weight, id_offset=-0x12)


def ai_priority_arkz_15_21(target_ap, target_hp, target_subcat, target_tp,
                           closest_teammate_sc, get_weight):
    """`PSO3_AI_ScoreArkz_CardStats_15_21` (0x8026FC7C) = the 12_1e Hunter
    priority scorer with every id +3 (verified term-for-term)."""
    return ai_priority_hunter_12_1e(target_ap, target_hp, target_subcat, target_tp,
                                    closest_teammate_sc, get_weight, id_offset=3)


def ai_score_candidates(own_sc, live_count, target_player, team_max_sc_hp,
                        team_max_dist, team_min_dist, get_weight, faction=0):
    """Mirrors `PSO3_AI_ScoreHunter_Dispatch` (0x802602BC) / the Arkz dispatch:
    build one target player's candidate list `[{kind, score}]` - the SC (kind 1,
    the target scorer) then each board card (kind 3, the priority scorer). The
    engine also stores the card instance id at candidate `+0`; that belongs to the
    sim board and is not modelled here.

    `target_player` = `{'sc': (hp, x, y), 'cards': [(ap, hp, subcat, tp, x, y),
    ...]}`. `faction` 0 = Hunters, 1 = Arkz (the Arkz scorers are the Hunter ones
    with every weight id +3)."""
    target_scorer = ai_target_arkz if faction else ai_target_hunter
    prio_scorer = ai_target_priority_arkz if faction else ai_target_priority_hunter
    out = [{'kind': 1,
            'score': target_scorer(live_count, own_sc, target_player['sc'],
                                   team_max_sc_hp, team_max_dist, get_weight)}]
    for (ap, hp, subcat, tp, x, y) in target_player['cards']:
        out.append({'kind': 3,
                    'score': prio_scorer(ap, hp, subcat, tp, own_sc, (x, y),
                                         team_min_dist, get_weight)})
    return out


def ai_self_state_candidates(base_score, card_scores):
    """Mirrors `PSO3_AI_ScoreHunter_SelfStateCombined` (0x80260398) / the Arkz
    counterpart: the story-character candidate (kind 0) scores `base_score`, and
    each OWN board card (kind 2) scores `base_score + its per-card stat score`.
    `base_score` is the 0a_11 / Target_0d_14 self-state score and `card_scores`
    the 12_1e / CardStats_15_21 scores. Returns `[{kind, score}]`."""
    out = [{'kind': 0, 'score': base_score}]
    for cs in card_scores:
        out.append({'kind': 2, 'score': base_score + cs})
    return out


def apply_plan_continuity_bonus(candidate_scores, plan_steps, step_id, weight):
    """`PSO3_AI_ApplyPlanContinuityBonus_54_5b` (0x802705A0): for every existing
    plan step whose id matches `step_id`, add `weight` (0x54 Hunters / 0x5B Arkz)
    to `candidate_scores[the step's kind]`. `plan_steps` = `[(id, kind), ...]`
    (each existing step's `+0x8A` id and `+0x8C` kind 0..4). Returns the list."""
    for sid, kind in plan_steps:
        if sid == step_id and 0 <= kind < len(candidate_scores):
            candidate_scores[kind] += weight
    return candidate_scores


def apply_repeat_target_penalty(candidates, plan_steps, weight):
    """`PSO3_AI_ApplyRepeatTargetPenalty_53_5a` (0x8027041C): a candidate whose
    card id is already targeted by a plan step (excluding steps whose kind is 2)
    has its score scaled by `(100 - weight)/100` (weight 0x53 Hunters / 0x5A
    Arkz) and its counter incremented. `candidates` = `[{'id','score','count'}]`;
    `plan_steps` = `[(id, kind), ...]`."""
    plan_ids = {sid for sid, kind in plan_steps if kind != 2}
    for c in candidates:
        if c.get('id') in plan_ids:
            c['score'] = int(c['score'] * (100 - weight) / 100.0)
            c['count'] = c.get('count', 0) + 1
    return candidates


def ai_weight_for_card_entry(in_team_slot, count, card_limit, board_count,
                             get_weight, faction=0):
    """`PSO3_AI_WeightForCardEntry` 0x8026D764 (faction-SHARED; the memory's older
    label was `AltImpl_ScoreTarget_61_6c`). Terms (Hunters ids; Arkz = +6):
    base 0x61 if the card id is in a team slot else 0x62; `score = count*5 + base`;
    `+0x63` when the card entry's `+2` field <= count; and board-count tiers
    `==2 -> 0x64`, `==3 -> 0x65`, `>3 -> 0x66`. `faction` picks the +6 Arkz bank
    (0x67..0x6C) - this is the +6 sharing, NOT the +3 duplicated-family rule."""
    off = 6 if faction else 0
    base = get_weight(0x61 + off) if in_team_slot else get_weight(0x62 + off)
    score = count * 5 + base
    if card_limit <= count:
        score += get_weight(0x63 + off)
    if board_count == 2:
        score += get_weight(0x64 + off)
    elif board_count == 3:
        score += get_weight(0x65 + off)
    elif board_count > 3:
        score += get_weight(0x66 + off)
    return score


def ai_picker_weights_arkz(cand_present, own_area, enemy_area, option_count,
                           choose_result, get_weight):
    """The four candidate weights of the Arkz card picker
    `PSO3_AI_ScoreArkz_5c_65` (0x8025F288) - the assist (card_type 3) picker:
    candidates are [0] highest-COST assist, [1] lowest-COST assist, [2] computed
    (`ChooseActionCard`), [3] random. Weights (ids 0x5C..0x5F) with sub-terms
    0x60/0x61 (the own area was empty / the enemy area was non-empty), 0x62 + 99 +
    0x100 (option count) and 0x65 (the `ChooseActionCard` result kind). The chosen
    index is `weighted_pick(weights, rand01)` (`tools/rules.py`). `cand_present` =
    4 booleans. NOTE: the candidates rank by COST (`record+0x45`), not rarity."""
    w0 = get_weight(0x5C) if cand_present[0] else 0
    w1 = get_weight(0x5D)
    if own_area < 1:
        w1 += get_weight(0x60)
    if enemy_area > 0:
        w1 += get_weight(0x61)
    w2 = get_weight(0x5E)
    if option_count == 1:
        w2 += get_weight(0x62)
    elif option_count == 2:
        w2 += get_weight(99)
    if choose_result == 1:
        w2 += get_weight(100)
    elif choose_result > 1:
        w2 += get_weight(0x65)
    w3 = get_weight(0x5F) if cand_present[3] else 0
    return [max(0, w0), (0 if not cand_present[1] else max(0, w1)),
            (0 if not cand_present[2] else max(0, w2)), max(0, w3)]


def ai_picker_weights_hunter(cand_present, has_nonsubclass, has_subclass,
                             option_count, choose_result, get_weight):
    """The five candidate weights of the Hunters card picker
    `PSO3_AI_ScoreHunter_55_5f` (0x80261F08) - the action (card_type 2) picker:
    candidates are [0] highest-cost action, [1] lowest-cost action, [2] highest-cost
    action from the other sub-class (`record+0x8F != 0`), [3] computed
    (`ChooseActionCard`), [4] random action. Weights (0x55..0x59) with sub-terms
    0x5A/0x5B (own board has NO non-subclass / NO subclass action), 0x5C/0x5D
    (option count) and 0x5E/0x5F (the `ChooseActionCard` kind). `has_nonsubclass`
    / `has_subclass` = whether the own board holds a type-2 card with
    `record+0x8F` 0 / non-0. The pick is `weighted_pick(weights, rand01)`.
    Candidates rank by COST (`record+0x45`)."""
    w0 = get_weight(0x55) if cand_present[0] else 0
    w1 = get_weight(0x56) if cand_present[1] else 0
    w2 = get_weight(0x57)
    if not has_nonsubclass:
        w2 += get_weight(0x5A)
    if not has_subclass:
        w2 += get_weight(0x5B)
    if not cand_present[2]:
        w2 = 0
    w3 = get_weight(0x58)
    if option_count == 1:
        w3 += get_weight(0x5C)
    elif option_count == 2:
        w3 += get_weight(0x5D)
    if choose_result == 1:
        w3 += get_weight(0x5E)
    elif choose_result > 1:
        w3 += get_weight(0x5F)
    if not cand_present[3]:
        w3 = 0
    w4 = get_weight(0x59) if cand_present[4] else 0
    return [max(0, w0), max(0, w1), max(0, w2), max(0, w3), max(0, w4)]


def ai_choose_strategy(active_count, option_count, dist_to_target, plan_param,
                       plan_steps, step_id, get_weight, base_id=0x46,
                       continuity_weight=0x54):
    """`PSO3_AI_ScoreHunter_46_4b` (0x802605D0) / `PSO3_AI_ScoreArkz_4c_51`
    (0x8025C914) - the strategy chooser. Seeds three scores: `A = w(base)`,
    `B = w(base+1)`, `C = w(base+2)`, then `A += w(base+3)` when the board is
    non-empty and the option count is < 2, `B += w(base+5)` when the target is
    within Manhattan distance 2, and `B += w(base+4)` when `plan_param > 0x3B`.
    `apply_plan_continuity_bonus` then adds `continuity_weight` to the score whose
    index equals a matching plan step's kind (A is kind 0, B is kind 3). Returns
    the chosen plan-step kind: 0 when B <= A and C <= A (board non-empty), else 3
    when A <= B and C <= B, else 5. Hunters `base_id` 0x46 / Arkz 0x4C; the Arkz
    ids are all +6."""
    scores = [0, 0, 0, 0, 0]
    scores[0] = get_weight(base_id)
    scores[3] = get_weight(base_id + 1)
    c = get_weight(base_id + 2)
    if active_count > 0 and option_count < 2:
        scores[0] += get_weight(base_id + 3)
    if dist_to_target < 2:
        scores[3] += get_weight(base_id + 5)
    if plan_param > 0x3B:
        scores[3] += get_weight(base_id + 4)
    apply_plan_continuity_bonus(scores, plan_steps, step_id, continuity_weight)
    if active_count > 0 and scores[3] <= scores[0] and c <= scores[0]:
        return 0
    if scores[0] <= scores[3] and c <= scores[3]:
        return 3
    return 5


def ai_choose_strategy_area(active_count, option_count, area_overlap_positive,
                            plan_param, plan_steps, step_id, get_weight,
                            base_id=0x3E, continuity_weight=0x54):
    """`PSO3_AI_ChooseStrategyHunter_3e_43` (0x80260770) / Arkz `_44_49`
    (0x8025CAB4, ids +6) - the AREA variant of `ai_choose_strategy`: the same
    A/B/C seed (base 0x3E..0x40) and returns 0/3/5, but `B += w(base+5)` when the
    own SC's radius-1 region intersects the enemy region (`area_overlap_positive`)
    and `B += w(base+4)` when `plan_param > 0x4F`."""
    scores = [0, 0, 0, 0, 0]
    scores[0] = get_weight(base_id)
    scores[3] = get_weight(base_id + 1)
    c = get_weight(base_id + 2)
    if active_count > 0 and option_count < 2:
        scores[0] += get_weight(base_id + 3)
    if area_overlap_positive:
        scores[3] += get_weight(base_id + 5)
    if plan_param > 0x4F:
        scores[3] += get_weight(base_id + 4)
    apply_plan_continuity_bonus(scores, plan_steps, step_id, continuity_weight)
    if active_count > 0 and scores[3] <= scores[0] and c <= scores[0]:
        return 0
    if scores[0] <= scores[3] and c <= scores[3]:
        return 3
    return 5


def ai_behaviour_flag(f, g, h):
    """`PSO3_AI_ScoreWeighted_FGH` 0x8025C4F4: the aggregate behaviour flag is
    `max(F, G, H)`, stored at `ai_ctx+0xCB4` (F at +0xCAC, G at +0xC94, H's max at
    +0xCA8). Each of F/G/H is a 0/1/2 result produced by `weighted_roll` gates."""
    return max(f, g, h)


def ai_choose_strategy_37(hp_diff_gt9, plan_actor_is_self, active_count, option_count,
                          area_overlap_gt1, ctx_flag2, plan_steps, step_id, get_weight):
    """`PSO3_AI_ChooseStrategyHunter_37_3d` (0x8026094C) / Arkz `_3a_43`
    (0x8025CC90, ids +3) - the self/low-HP strategy chooser. Seeds A = w(0x37),
    B = w(0x38), C = w(0x39); `A += w(0x3A)` when the board is non-empty and the
    option count is < 2; when the plan step's actor is the own SC
    (`plan_actor_is_self`), `B += w(0x3C)` when the own area overlap is > 1 and
    `B += w(0x3B)` when the ctx flag bit 2 is set; `C += w(0x3D)` when the SC HP
    exceeds the team's lowest SC HP by more than 9. Returns plan-step kind 0 (B<=A
    and C<=A, board non-empty), else 1 (A<=B and C<=B, and actor is self), else 5.
    The return is 0/1/5, not 0/3/5."""
    scores = [0, 0, 0, 0, 0]
    scores[0] = get_weight(0x37)
    scores[3] = get_weight(0x38)
    c = get_weight(0x39)
    if active_count > 0 and option_count < 2:
        scores[0] += get_weight(0x3A)
    if plan_actor_is_self:
        if area_overlap_gt1:
            scores[3] += get_weight(0x3C)
        if ctx_flag2:
            scores[3] += get_weight(0x3B)
    if hp_diff_gt9:
        c += get_weight(0x3D)
    apply_plan_continuity_bonus(scores, plan_steps, step_id, 0x54)
    if active_count > 0 and scores[3] <= scores[0] and c <= scores[0]:
        return 0
    if plan_actor_is_self and scores[0] <= scores[3] and c <= scores[3]:
        return 1
    return 5


def ai_choose_strategy_3a(hp_diff_gt9, plan_actor_is_self, active_count, option_count,
                          area_overlap_positive, ctx_flag2, ctx_flag8, plan_steps,
                          step_id, get_weight):
    """`PSO3_AI_ChooseStrategyArkz_3a_43` (0x8025CC90) - the Arkz self/low-HP
    chooser. It is **NOT a uniform offset** of the Hunter 37_3d: A = w(0x3A),
    B = w(0x3B), C = w(0x3C); `A += w(0x3D)` when the board is non-empty and the
    option count < 2; when the actor is the own SC -> `B += w(0x3F)` when the area
    overlap is >= 1, `B += w(0x3E)` when the ctx flag bit 2 is set, and
    `B += w(0x43)` when the ctx flag bit 8 is set (an Arkz-only term); `C +=
    w(0x42)` when the SC HP exceeds the team's lowest by > 9. (The engine also has
    a dead `overlap < 1 && overlap > 1` branch using w(0x40).) Returns 0/1/5."""
    scores = [0, 0, 0, 0, 0]
    scores[0] = get_weight(0x3A)
    scores[3] = get_weight(0x3B)
    c = get_weight(0x3C)
    if active_count > 0 and option_count < 2:
        scores[0] += get_weight(0x3D)
    if plan_actor_is_self:
        if area_overlap_positive:
            scores[3] += get_weight(0x3F)
        if ctx_flag2:
            scores[3] += get_weight(0x3E)
        if ctx_flag8:
            scores[3] += get_weight(0x43)
    if hp_diff_gt9:
        c += get_weight(0x42)
    apply_plan_continuity_bonus(scores, plan_steps, step_id, 0x5B)
    if active_count > 0 and scores[3] <= scores[0] and c <= scores[0]:
        return 0
    if plan_actor_is_self and scores[0] <= scores[3] and c <= scores[3]:
        return 1
    return 5


def ai_effective_move_range(player_move_cap, card_move_points):
    """`PSO3_AI_GetEffectiveMoveRange` (0x8025A084):
    `min(PSO3_Battle_GetPlayerMoveCap(player), PSO3_Card_GetMovePoints(card))` -
    the move allowance the AI plans with (a player-level cap on the card's MV)."""
    return min(card_move_points, player_move_cap)


def choose_escape_square(reachable, own_pos, threat_of, cost_of):
    """The square scan in `PSO3_AI_PlanEscapeHunter` (0x80261C88) /
    `PlanApproachHunter`: among `reachable` squares (iterated in order) pick the
    one with the lowest `threat_of(sq)`, tie-broken by the lowest `cost_of(sq)`
    (the engine's test is `threat < best or (threat == best and cost <= best)`).
    Returns the chosen square, or None when it is `own_pos` (no move) or empty."""
    best = None
    bt = bc = None
    for sq in reachable:
        t, c = threat_of(sq), cost_of(sq)
        if best is None or t < bt or (t == bt and c <= bc):
            best, bt, bc = sq, t, c
    return None if best is None or best == own_pos else best


def select_plan_mode(step_is_own_sc, step_param, choose_37, choose_3e, choose_46):
    """`PSO3_AI_SelectPlanModeHunter` (0x80260B88) / `PSO3_AI_SelectPlanModeArkz`
    (0x8025CF0C): the plan-mode selector that decides which strategy chooser runs
    for a plan step. If the step's id is the own SC -> the self chooser (Hunter
    37_3d / Arkz 3a_43); else the step's `+4` param selects: 0 or 2 -> the area
    chooser (3e_43 / 44_49), 1 or 3 -> the distance chooser (46_4b / 4c_51), <0 or
    >3 -> 5 (stop). `choose_*` are zero-arg callables returning the kind; the two
    functions differ only in the choosers passed."""
    if step_is_own_sc:
        return choose_37()
    if step_param in (0, 2):
        return choose_3e()
    if step_param < 0 or step_param > 3:
        return 5
    return choose_46()


def make_plan_step(action_type, actor, source_field, source_instance, target_id,
                   kind, move_cost=0, target_x=0, target_y=0, owner=0,
                   is_assist=0, label='', target_ids=(), combo_ids=(),
                   best_slot=0, in_place_flag=0):
    """Assemble a plan-step record mirroring the 0xB4-byte layout in
    `pso_ep3_ai_scorers.md` section 7. The keys/offsets are exactly the bytes the
    four executors write, so the `build_*_step` helpers below can be read against
    the decompiler output field for field."""
    return {
        'action_type': action_type,          # +0x00
        'actor': actor,                      # +0x08 (owner; assist slot on an assist set)
        'source_field': source_field,        # +0x0C (the actor's `card[+1]`)
        'source_instance': source_instance,  # +0x10 (u16)
        'target_x': target_x,                # +0x74
        'target_y': target_y,                # +0x78
        'move_cost': move_cost,              # +0x84
        'owner': owner,                      # +0x88 (u16)
        'target_id': target_id,              # +0x8A (u16)
        'kind': kind,                        # +0x8C
        'is_assist': is_assist,              # +0x90
        'label': label,                      # +0x94
        'target_ids': list(target_ids),      # +0x26 (u16 list)
        'combo_ids': list(combo_ids),        # +0x16 (u16 list)
        'best_slot': best_slot,              # +0x70
        'in_place_flag': in_place_flag,      # +0x7C
    }


def build_set_card_step(owner, source_field, source_instance, chosen_card_id,
                        set_cost, is_assist=False, assist_slot=0,
                        target_x=0, target_y=0):
    """`PSO3_AI_PlanSetCardHunter` (0x8026235C): action type 2, step kind 0.
    `+0x08` = owner, or the assist slot `ctx[+0xC04]` when the card is an assist
    (`record[+0x44] == 5`), which also sets `+0x90 = 1`. `+0x84 = ComputeSetCost`,
    `+0x0C = the chosen card's card[+1]`, `+0x10 = its instance`, `+0x8A = the
    chosen card id`. The Arkz counterpart `PSO3_AI_PlanSetCardArkz` (0x8025F6F4)
    additionally writes the placement square at `+0x74`/`+0x78` when the picked
    card is a monster (`record[+0x44] == 3`), via `ScoreArkz_7a`; pass `target_x`/
    `target_y` for that case (0/0 = the Hunter shape)."""
    return make_plan_step(
        action_type=2, actor=(assist_slot if is_assist else owner),
        source_field=source_field, source_instance=source_instance,
        target_id=chosen_card_id, kind=0, move_cost=set_cost, owner=owner,
        is_assist=1 if is_assist else 0, target_x=target_x, target_y=target_y)


def build_escape_step(owner, source_field, source_instance, target_id,
                      x, y, move_cost):
    """`PSO3_AI_PlanEscapeHunter` (0x80261C88): action type 3, step kind 1, label
    "escape". `+0x74`/`+0x78` = the chosen square, `+0x84` = its move cost (from
    the move-cost map), `+0x0C`/`+0x10` = the actor's card field/instance."""
    return make_plan_step(
        action_type=3, actor=owner, source_field=source_field,
        source_instance=source_instance, target_id=target_id, kind=1,
        move_cost=move_cost, target_x=x, target_y=y, owner=owner, label='escape')


def build_approach_step(owner, source_field, source_instance, target_id,
                        x, y, move_cost):
    """`PSO3_AI_PlanApproachHunter` (0x80260D34, the attack planner's fallback):
    action type 3, step kind 3, label "approch". Same field shape as the escape
    step - the only differences are the step kind and the label."""
    return make_plan_step(
        action_type=3, actor=owner, source_field=source_field,
        source_instance=source_instance, target_id=target_id, kind=3,
        move_cost=move_cost, target_x=x, target_y=y, owner=owner, label='approch')


def build_attack_step(owner, moved, source_field, source_instance, target_id,
                      best_x, best_y, move_cost=0, action_cost=0,
                      target_ids=(), combo_ids=(), best_slot=0):
    """`PSO3_AI_PlanAttackHunter` (0x80261450). When the best square differs from
    the actor's it writes an attack-**move** step (action type 3, step kind 2,
    label "attack", `+0x84` = move cost, `+0x0C` = 0); otherwise an
    attack-**in-place** step (action type 4, step kind 3, `+0x84` = action cost,
    `+0x0C` = the best card's `card[+1]`, `+0x26` = the target id list, `+0x16` =
    the combo instance ids, `+0x70` = the best slot, `+0x7C` = 1)."""
    if moved:
        return make_plan_step(
            action_type=3, actor=owner, source_field=0,
            source_instance=source_instance, target_id=target_id, kind=2,
            move_cost=move_cost, target_x=best_x, target_y=best_y, owner=owner,
            label='attack')
    return make_plan_step(
        action_type=4, actor=owner, source_field=source_field,
        source_instance=source_instance, target_id=target_id, kind=3,
        move_cost=action_cost, owner=owner, target_ids=target_ids,
        combo_ids=combo_ids, best_slot=best_slot, in_place_flag=1)


def build_guard_step(owner, source_field, source_instance, target_id, x, y,
                     move_cost):
    """`PSO3_AI_PlanGuardArkz` (0x8025D3BC, an Arkz-only fallback run from
    `PlanApproachArkz` when `CheckAnyFlag` is set): action type 3, step kind 4,
    label "guard". `+0x74`/`+0x78` = the chosen square on the line from the nearest
    enemy card to the own SC, `+0x84` = the guard's own move cost."""
    return make_plan_step(
        action_type=3, actor=owner, source_field=source_field,
        source_instance=source_instance, target_id=target_id, kind=4,
        move_cost=move_cost, target_x=x, target_y=y, owner=owner, label='guard')


def choose_guard_square(line_squares, in_reachable, enemy_move_cost, own_move_cost):
    """The square scan in `PSO3_AI_PlanGuardArkz` (0x8025D3BC): over `line_squares`
    (the grid line from the chosen enemy card to the own SC) restricted to
    `in_reachable`, pick the one with the lowest `enemy_move_cost` - ties keep the
    LAST minimum (the engine's `<=` update), unlike the escape/approach scan which
    tie-breaks on cost. Returns `(square, own_move_cost)` or `(None, None)`; the
    own-side cost is only recorded (the engine stores it in `step[+0x84]`)."""
    best, best_c, best_own = None, None, None
    for sq in line_squares:
        if not in_reachable(sq):
            continue
        c = enemy_move_cost(sq)
        if best is None or c <= best_c:
            best, best_c, best_own = sq, c, own_move_cost(sq)
    return (best, best_own)


def choose_approach_card(cards, target_pos, rand_weight_ok, dist):
    """The own-card pre-pick in `PSO3_AI_PlanApproachArkz` (0x8025D89C): walk the own
    cards in REVERSE and keep the nearest to `target_pos` (strict `<`, so the first
    minimum wins). A card is eligible if its `card[+1]` is non-zero, OR it is the
    first card examined (before any pick) and the weight-0x59 `rand()` gate passed
    (`rand_weight_ok`). `cards` = `[{'field1': int, 'pos': (x, y)}, ...]` in slot
    order; returns the chosen index, or -1."""
    best, best_d = -1, None
    for i in range(len(cards) - 1, -1, -1):
        c = cards[i]
        eligible = c['field1'] != 0 or (best < 0 and rand_weight_ok)
        if eligible:
            d = dist(c['pos'], target_pos)
            if best < 0 or d < best_d:
                best, best_d = i, d
    return best


def plan_executor_for_mode(mode):
    """`PlanStep_ModeA` (0x80260C50) / `PlanStep_ModeB` dispatch: mode 0 ->
    `PlanSetCardHunter`, 1 -> `PlanEscapeHunter`, 3 -> `PlanAttackHunter`;
    anything else -> `None` (the step is done). Returns a step-kind name. NOTE the
    engine's ModeA returns 1 for modes 0/1 and hands back the attack planner's own
    return for mode 3; ModeA is itself two-stage on `ctx[+0x730]` - the first call
    runs `select_plan_mode` into `ctx[+0x734]`, the second dispatches it."""
    return {0: 'set_card', 1: 'escape', 3: 'attack'}.get(mode)


def plan_state_machine(state):
    """`PSO3_AI_PlanStateMachine` (0x8027066C): one tick of the plan state machine.
    `state` carries the `ai_ctx` fields the routine reads and the callbacks it
    invokes:

      commit (+0x72C), cand_index (+0x728), cand_count (+0x2D8),
      step_count (+0x720), faction (+0x20), sc_present (the actor sim block +8 >= 1)
      steps      - the working plan-step array (indexed by step_count)
      candidates - the candidate array (indexed by cand_index)
      apply_step, refresh, append_step, repeat_penalty, reset_state,
      reset_state_alt - callbacks matching `Sim_ApplyChosenAction`, `RefreshCounts`,
      the plan-array append, `ApplyRepeatTargetPenalty`, `ResetState`, `ResetStateAlt`
      plan_step_a(step) / plan_step_b(step, cand) - the Mode A / Mode B step builder,
      returning non-zero when a step was chosen

    Returns 1 when the plan is finished (candidate list exhausted, no SC, or 5
    steps done) or the faction is neither, else 0. Mutates the counters exactly as
    the engine does: on a commit the index advances BEFORE the append, a committed
    "stop" step (action type 6) is dropped, and the commit flag is always cleared."""
    commit = state.get('commit', 0)
    step_count = state.get('step_count', 0)
    if commit == 1:
        state['cand_index'] = state.get('cand_index', 0) + 1
        step = state['steps'][step_count]
        if step.get('action_type') != 6:
            state['apply_step'](step)
            state['refresh']()
            state['step_count'] = step_count + 1
            state['append_step'](step)
            state['repeat_penalty']()
            state['cand_index'] = 0
        if state.get('faction') == 0:
            state['reset_state']()
        elif state.get('faction') == 1:
            state['reset_state_alt']()
        state['commit'] = 0
        return 0
    if commit == 0:
        if (state.get('cand_count', 0) <= state.get('cand_index', 0)
                or not state.get('sc_present', True)
                or step_count > 5):
            return 1
        if state.get('faction') == 0:
            r = state['plan_step_a'](state['steps'][step_count])
        elif state.get('faction') == 1:
            r = state['plan_step_b'](state['steps'][step_count],
                                     state['candidates'][state['cand_index']])
        else:
            return 1
        if r != 0:
            state['commit'] = 1
    return 0


def plan_driver(state, event):
    """`PSO3_AI_PlanDriver` (0x80270860): the outer plan driver state machine on
    `ai_ctx[+0x724]` (0 = begin, 1 = step, 2 = done). `event == 0` restarts the
    driver (phase 0, returns 0). Otherwise: at phase 1 run `plan_state_machine`
    and, when it finishes, set phase 2 and return 1; at phase 0 run the `begin`
    callback and, if it succeeds, set phase 1. Mutates `state['phase']` and returns
    the driver's 0/1 result."""
    if event == 0:
        state['phase'] = 0
        return 0
    phase = state.get('phase', 0)
    if phase == 1:
        if plan_state_machine(state):
            state['phase'] = 2
            return 1
    elif phase == 0:
        if state['begin']():
            state['phase'] = 1
    return 0


def plan_begin(state):
    """`PSO3_AI_PlanBegin` (0x802707E0): reset the working plan step (the timer
    reset on `ctx+0x2E8`), clear the committed plan array (`ctx+0x7C0`), run
    `RefreshCounts` and `ApplyRepeatTargetPenalty`, clear the candidate index
    (`+0x728`) and the commit flag (`+0x72C`), then reset the faction state
    (`ctx[+0x20]` 0 Hunters / 1 Arkz). Returns 1. Callbacks: `reset_working`,
    `clear_plan`, `refresh`, `repeat_penalty`, `reset_state`, `reset_state_alt`."""
    state['reset_working']()
    state['clear_plan']()
    state['refresh']()
    state['repeat_penalty']()
    state['cand_index'] = 0
    state['commit'] = 0
    if state.get('faction') == 0:
        state['reset_state']()
    elif state.get('faction') == 1:
        state['reset_state_alt']()
    return 1


def refresh_counts(state, count_live, validate_set, can_move):
    """`PSO3_AI_RefreshCounts` (0x8026D58C): `+0x50` = the sim live-card count;
    `+0x6C` (the hand / set-candidate count) reset to 0 and set from the set
    validator when `ctx[+0x2C] < 3`; `+0x94` (the controlled-card flag) reset to 0
    and set from the move check when `ctx[+0x2C] < 4`. Mutates `state`
    ('live_count'/'hand_count'/'controlled') and returns it. `count_live`,
    `validate_set`, `can_move` are zero-arg callables; `state['phase_field']` is
    `ctx[+0x2C]`."""
    state['live_count'] = count_live()
    state['hand_count'] = 0
    if state.get('phase_field', 0) < 3:
        state['hand_count'] = validate_set()
    state['controlled'] = 0
    if state.get('phase_field', 0) < 4:
        state['controlled'] = can_move()
    return state


def reset_ai_state(state):
    """`PSO3_AI_ResetState` (0x80260CF4) / `PSO3_AI_ResetStateAlt` (0x8025D078) -
    two identical compiled copies. Clears the ModeA sub-state (`ctx+0x730`), then
    the best-choice scratch via `PSO3_AI_InitFields` (0x80261C60): the best flag
    (+0x738), best score (+0x740), move cost (+0x744), action cost (+0x748), total
    (+0x74C, set to `0x7F`), combo count (+0x76C) and target count (+0x7B8); then
    the best-card index (`ctx+0x7BC`). NOTE `InitFields` does NOT clear the best
    x/y/slot (+0x73C/+0x73D/+0x73E) or the best card (+0x750). Mutates and returns
    `state` ('mode_a'/'best_flag'/'best_score'/'move_cost'/'action_cost'/'total'/
    'combo_count'/'target_count'/'best_card_index')."""
    state['mode_a'] = 0
    state['best_flag'] = 0
    state['best_score'] = 0
    state['move_cost'] = 0
    state['action_cost'] = 0
    state['total'] = 0x7f
    state['combo_count'] = 0
    state['target_count'] = 0
    state['best_card_index'] = 0
    return state


class GridRegion:
    """`PSO3_GridRegion_*` (0x80259308..0x8025995c): a 16x16 bit region stored as 16
    u32 rows (row index = y), the bit for x = `0x80000000 >> x` (MSB-first, x=0 is
    bit 31). Tests out of range read false; writes out of range are ignored. Mirrors
    Clear/Init/SetBit/ClearBit/TestBit/Intersect/TestAnyBit/PopCount/DrawLine/
    BuildRadius (0x802597c0/0x802597e8/0x80259780/0x80259740/0x802596f8/0x80259674/
    0x802596c8/0x80259308/0x80259388/0x80259478)."""

    def __init__(self, rows=None):
        self.rows = list(rows) if rows is not None else [0] * 16

    def clear(self):
        self.rows = [0] * 16
        return self

    def set(self, x, y):
        if 0 <= x < 16 and 0 <= y < 16:
            self.rows[y] |= (0x80000000 >> x)
        return self

    def clear_bit(self, x, y):
        if 0 <= x < 16 and 0 <= y < 16:
            self.rows[y] &= (~(0x80000000 >> x)) & 0xFFFFFFFF
        return self

    def test(self, x, y):
        return 0 <= x < 16 and 0 <= y < 16 and bool(self.rows[y] & (0x80000000 >> x))

    def any_bit(self, y):
        return 0 <= y < 16 and self.rows[y] != 0

    def intersect(self, a, b):
        self.rows = [a.rows[i] & b.rows[i] for i in range(16)]
        return self

    def union(self, other):
        for i in range(16):
            self.rows[i] |= other.rows[i]
        return self

    def pop_count(self):
        return sum(bin(r).count('1') for r in self.rows)

    def draw_line(self, x0, y0, x1, y1):
        """`PSO3_GridRegion_DrawLine` (0x80259388): clear then plot a Bresenham line
        from (x0,y0) to (x1,y1). `PSO3_Gx_Flush2` is the `abs` idiom."""
        self.clear()
        dx = abs(x0 - x1)
        dy = abs(y1 - y0)
        sx = 1 if x0 < x1 else -1
        sy = 1 if y0 < y1 else -1
        if dx < dy:
            err = -dy
            while True:
                self.set(x0, y0)
                if y0 == y1:
                    break
                err += dx * 2
                y0 += sy
                if err >= 0:
                    err -= dy * 2
                    x0 += sx
        else:
            err = -dx
            while True:
                self.set(x0, y0)
                if x0 == x1:
                    break
                err += dy * 2
                x0 += sx
                if err >= 0:
                    err -= dx * 2
                    y0 += sy
        return self

    def build_radius(self, x0, y0, radius, passable):
        """`PSO3_GridRegion_BuildRadius` (0x80259478): a Chebyshev square of half-size
        `radius` centred on (x0,y0); each ROW `y` is written only if `passable(x0, y)`
        (the column at the centre x). The row mask is `((1<<(2r+1))-1) << (16-r)`
        shifted left by `(15-x0)`, i.e. bits for x in `[x0-r, x0+r]`. NOTE the engine
        does NOT bounds-check `y`, so near an edge it writes outside the 0x40 region -
        the port drops out-of-range rows (they are never tested in range)."""
        self.clear()
        mask = ((1 << (2 * radius + 1)) - 1) << (16 - radius)
        for y in range(y0 - radius, y0 + radius + 1):
            if 0 <= y < 16 and passable(x0, y):
                self.rows[y] = (mask << (15 - x0)) & 0xFFFFFFFF
        return self


class CostMap:
    """`PSO3_CostMap_*` (0x80258de4..0x802592cc): a 16x16 signed-byte map at index
    `[x*0x10 + y]` (TRANSPOSED vs GridRegion), 0x7F = unreachable. Mirrors Fill/Init/
    Set/Get/ThresholdToRegion (0x802592a4/0x802592cc/0x80258de4/0x80258e18/
    0x80258d18)."""

    def __init__(self, data=None):
        self.data = list(data) if data is not None else [0] * 256

    def fill(self, v):
        self.data = [v & 0xFF] * 256
        return self

    def set(self, x, y, v):
        if 0 <= x < 16 and 0 <= y < 16:
            self.data[x * 0x10 + y] = v & 0xFF
        return self

    def get(self, x, y):
        if 0 <= x < 16 and 0 <= y < 16:
            v = self.data[x * 0x10 + y]
            return v - 256 if v >= 128 else v
        return 0x7F

    def threshold_to_region(self, region, threshold, mode, w=16, h=16):
        """`PSO3_CostMap_ThresholdToRegion` (0x80258d18): clear `region`, then set
        each in-board (x,y) whose value is `<= threshold` when `mode == 1`, else
        `>= threshold`; the engine uses the board dims (width/height)."""
        region.clear()
        for y in range(h):
            for x in range(w):
                v = self.get(x, y)
                if (v <= threshold) if mode == 1 else (threshold <= v):
                    region.set(x, y)
        return region


def build_threat_map(costmap, region, neighborhood, passable):
    """`PSO3_AI_BuildThreatMap` (0x80258bb4): fill `costmap` with 0, then for every
    set cell of `region` add each neighbourhood entry's weight to every in-board
    passable target. The engine's `neighborhood` is the radius-band direction table
    at `0x8041b5a0` (the same list the escape/approach scan walks), with weights
    `3 - band` (so the nearest band threatens most); pass it as `[(dx, dy, weight)]`."""
    costmap.fill(0)
    for y in range(16):
        if not region.any_bit(y):
            continue
        for x in range(16):
            if not region.test(x, y):
                continue
            for dx, dy, w in neighborhood:
                tx, ty = x + dx, y + dy
                if 0 <= tx < 16 and 0 <= ty < 16 and passable(tx, ty):
                    costmap.set(tx, ty, (costmap.get(tx, ty) + w) & 0xFF)
    return costmap


def build_move_cost_map(reachable, own_pos, cost_of):
    """`PSO3_BuildMoveCostMap` (0x802590b8): fill every square with 0x7F
    (unreachable), store `cost_of(square)` for each square the first reach pass
    found, then force the card's own square to 0. `reachable` is the set
    `PSO3_Pathfind_ReachAndCost` returns (rules.py's `pathfind_flood`); `cost_of` is
    the per-square cost from a second reach pass. Returns a `CostMap`. The sim-board
    flood variant `PSO3_AI_BuildCostMap` (0x80258e54) / `Sim_EvaluateMoveWrapper`
    (0x80259224) - the mode-1/2/3 flood with the line-segment pass - is documented
    but not ported (its mode-3 branch needs a disassembly check)."""
    cm = CostMap().fill(0x7f)
    for sq in reachable:
        cm.set(sq[0], sq[1], cost_of(sq))
    cm.set(own_pos[0], own_pos[1], 0)
    return cm


def build_ai_cost_map(x0, y0, budget=0x7f, region=None, mode=0,
                      board_valid=None, board_type=None, warp=None,
                      directions=((0, -1), (0, 1), (-1, 0), (1, 0)),
                      capacity=100):
    """`PSO3_AI_BuildCostMap` (0x80258e54) - the AI-sim move-cost flood behind
    `Sim_EvaluateMoveWrapper` (0x80259224, a thin zero-scratch + optional
    `BuildLineSegments` wrapper). Fills the map with 0x7F, seeds (x0,y0) at 0, and
    runs a bounded-RING BFS over `directions` (the engine's order, read from the
    table at 0x8041b5a0 + `DAT_8041b56c`*4 with `DAT_8041b56c` = 1, is
    `(0,-1),(0,1),(-1,0),(1,0)` - preserved because the order affects intermediate
    costs and the ring): a free square (terrain 1) costs 1; a
    square inside `region` or with terrain != 1 is SKIPPED in mode 0 and mode 3
    (mode 3's `cost = 2` is dead - the disassembled flow immediately `goto`s past
    the update - confirmed), costs 2 in mode 1 (pass-through) and 1 in mode 2
    (enter-occupied). A square is written only if the new cost <= `budget` and
    strictly beats the stored cost. The engine's queue holds 100 entries and ABORTS
    the whole flood when the writer catches the reader. `warp` (if given) is
    `ResolveWarpTile(board, pos, warpmode)` with warpmode 0 for mode 3 else 1.
    `board_valid`/`board_type` default to a fully-free 16x16 board. Returns the
    `CostMap`."""
    if not (0 <= x0 < 16 and 0 <= y0 < 16):
        return CostMap().fill(0x7f)
    if board_valid is None:
        board_valid = lambda x, y: 0 <= x < 16 and 0 <= y < 16
    if board_type is None:
        board_type = lambda x, y: 1
    cm = CostMap().fill(0x7f)
    cm.set(x0, y0, 0)
    ring = [None] * capacity
    ring[0] = (x0, y0)
    reader, writer = 0, 1
    while reader != writer:
        rx, ry = ring[reader]
        base = cm.get(rx, ry)
        for dx, dy in directions:
            tx, ty = rx + dx, ry + dy
            if not board_valid(tx, ty):
                continue
            if not (board_type(tx, ty) == 1 or mode in (1, 2)):
                continue
            if warp is not None:
                tx, ty = warp(tx, ty, 0 if mode == 3 else 1)
            step = 1
            if (region is not None and region.test(tx, ty)) or board_type(tx, ty) != 1:
                if mode == 3:
                    step = 2
                if mode == 1:
                    step += 1
                elif mode != 2:
                    continue
            c = base + step
            if c <= budget and c < cm.get(tx, ty):
                cm.set(tx, ty, c)
                ring[writer] = (tx, ty)
                writer = (writer + 1) % capacity
                if reader == writer:
                    return cm
        reader = (reader + 1) % capacity
    return cm


def build_line_segments(width, height, tile_at, blocked):
    """`PSO3_AI_BuildLineSegments` (0x80259898) + `PSO3_GridRegion_TestBitAt`
    (0x8025995c): build the sim board's WARP line-segment table from up to 5
    warp-tile groups. A map tile byte `b` belongs to group `k` when
    `(b & 0xF0) == 0x30` and `(b & 0xF) == k`. For each group 0..4 scan the map
    ROW-MAJOR (y outer, x inner): the first matching tile is the entry `src`, the
    second its `dst`; the group is emitted ONLY when both exist (the engine returns
    1 on the second match). `blocked(x, y)` tests the sim region at `+0x98`; if any
    matching tile of the group is blocked the entry `flag` is 0 (that warp is then
    dead in `resolve_warp_tile` when mode != 0). Each emitted group produces TWO
    0xC-byte entries - `(src, dst, flag)` and `(dst, src, flag)` - so the warp is
    bidirectional; the engine's table at `sim+0xE0` holds 10 such entries (0x78
    bytes), count at `sim+0xDC`. Returns a list of `(src, dst, flag)` tuples with
    `src`/`dst` as `(x, y)`."""
    segments = []
    for k in range(5):
        first = second = None
        flag = 1
        for y in range(height):
            for x in range(width):
                b = tile_at(x, y)
                if (b & 0xF0) == 0x30 and (b & 0xF) == k:
                    if blocked(x, y):
                        flag = 0
                    if first is None:
                        first = (x, y)
                    else:
                        second = (x, y)
                        break
            if second is not None:
                break
        if second is None:
            continue
        segments.append((first, second, flag))
        segments.append((second, first, flag))
    return segments


def resolve_warp_tile(segments, x, y, mode=1):
    """`PSO3_AI_Sim_ResolveWarpTile` (0x80259820): if `(x, y)` is the `src` of a
    segment, return that segment's `dst` and True. A segment whose flag is 0 is
    skipped when `mode != 0` (the engine's `param_3` gate), leaving the position
    unchanged. Otherwise returns `((x, y), False)`."""
    for src, dst, flag in segments:
        if src == (x, y):
            if mode != 0 and flag == 0:
                return (x, y), False
            return dst, True
    return (x, y), False


def sim_find_card_slot_by_id(sim, card_id):
    """`PSO3_AI_Sim_FindCardSlotById` (0x8025a1b0): scan the sim board's 4 player
    blocks x 16 card slots (the `player + 0x30 + i*0x4C` array) for the slot whose
    id (`slot+8`) equals `card_id`. `-1` returns None (the engine returns 0), as
    does a miss. `sim['players'][p]['slots'][i]` is a dict with an `'id'` key."""
    if card_id == -1:
        return None
    for p in sim['players']:
        for s in p['slots']:
            if s.get('id') == card_id:
                return s
    return None


def sim_build_line_segments_and_resolve_warp(sim, slot, x, y,
                                             width, height, tile_at, blocked,
                                             notify=None):
    """`PSO3_AI_BuildLineSegmentsAndResolveWarp` (0x8025A2F4): rebuild the warp
    table (5 groups), resolve `(x, y)` through it (mode 1), write the resulting
    square into the card slot's grid position (`slot+0x19`/`+0x1a`), set the slot
    flag `0x80` (`slot+0x24`), then notify the live player via
    `CardHandle_GetLivePlayerIndex(sim+0xD8, old_id, gx, gy)` (passed as `notify`).
    Returns the slot's new `(gx, gy)`."""
    segs = build_line_segments(width, height, tile_at, blocked)
    (nx, ny), _ = resolve_warp_tile(segs, x, y, 1)
    slot['gx'] = nx
    slot['gy'] = ny
    slot['flags'] = slot.get('flags', 0) | 0x80
    if notify is not None:
        notify(sim, slot.get('id'), nx, ny)
    return (nx, ny)


def sim_apply_chosen_action(sim, step, get_d8=None, player_slot_live=None,
                            build_line_segments_and_resolve_warp=None,
                            place_card_via_thunk=None,
                            place_card_assist_thunk=None,
                            find_or_init_player_card_slot=None,
                            find_card_slot=None):
    """`PSO3_AI_Sim_ApplyChosenAction` (0x8025F85C) - the sim-board mutation for a
    committed plan step (the `apply_step` callback of `plan_state_machine`).
    Gated on `step['move_cost']` (`[0x84] != 0`). Charges the actor's PLAYER block
    at `sim player_base + owner*0x175C` (here `sim['players'][owner]`): BOTH the move
    budget (`+0x08`) and the action budget (`+0x0C`) are reduced by the move cost,
    then `IsPlayerSlotLive(owner, cost)` is notified. The actor card slot is
    `player + 0x30 + source_field*0x4C` (`sim['players'][owner]['slots'][source_field]`).
    By action type:
      3 (move)  -> `build_line_segments_and_resolve_warp(sim, slot, target_x, target_y)`
      2 (set)   -> `is_assist`: `place_card_assist_thunk(sim, slot, step['actor'])`;
                   otherwise `place_card_via_thunk(sim, slot, target_x, target_y)`
      4 (attack-in-place) -> `find_card_slot(sim, source_instance)` then each non-`-1`
                   combo id (`step['combo_ids']`, up to 8, breaking on `-1`) resolved
                   by id; then `find_or_init_player_card_slot(sim, slot_list, count)`
    Any other action type does nothing. `get_d8(sim)` is
    `PSO3_Obj_GetD8(sim_board)`; `find_card_slot` defaults to
    `sim_find_card_slot_by_id`. Returns `sim`."""
    if not step.get('move_cost'):
        return sim
    owner = step['owner']
    block = sim['players'][owner]
    cost = step['move_cost']
    block['move_budget'] = block.get('move_budget', 0) - cost
    block['action_budget'] = block.get('action_budget', 0) - cost
    slot = block['slots'][step['source_field']]
    if get_d8 is not None and player_slot_live is not None:
        player_slot_live(get_d8(sim), owner, cost)
    at = step['action_type']
    if at == 3:
        if build_line_segments_and_resolve_warp is not None:
            build_line_segments_and_resolve_warp(sim, slot, step['target_x'],
                                                 step['target_y'])
    elif at == 2:
        if step.get('is_assist'):
            if place_card_assist_thunk is not None:
                place_card_assist_thunk(sim, slot, step['actor'])
        elif place_card_via_thunk is not None:
            place_card_via_thunk(sim, slot, step['target_x'], step['target_y'])
    elif at == 4:
        find = find_card_slot or sim_find_card_slot_by_id
        slots = [find(sim, step['source_instance'])]
        for cid in list(step.get('combo_ids', []))[:8]:
            if cid == -1:
                break
            slots.append(find(sim, cid))
        if find_or_init_player_card_slot is not None:
            find_or_init_player_card_slot(sim, slots, len(slots))
    return sim


SIM_PLAYER_STRIDE = 0x175C
SIM_TARGET_STRIDE = 0x50
SIM_MAX_TARGETS = 0x24


def sim_grid_distance(x1, y1, x2, y2):
    """`PSO3_AI_GridDistance` (0x80258b70): Manhattan distance
    `|x1-x2| + |y1-y2|` (`PSO3_Gx_Flush2` is abs)."""
    return abs(x1 - x2) + abs(y1 - y2)


def sim_player_field28(players, p):
    """`PSO3_AI_Sim_GetPlayerField28` (0x8025a8f4): the sim player block's `+0x28`
    field (the self/target selector), or `-1` for an invalid player index
    (`PSO3_AI_Sim_IsValidPlayerIndex`). The player block stride is 0x175C."""
    if not (0 <= p < len(players)):
        return -1
    return players[p].get('field28', 0)


def sim_card_slot(players, p, slot):
    """`PSO3_AI_Sim_GetCardSlot` (0x8025a750): slot 0 is the SC at `player+0x30`;
    slot n (1..8) is at `player + 0x30 + (n+6)*0x4C`, so the creature slots begin at
    `+0x244` (matching the documented sim layout). Returns None out of range. The
    stand-in `players[p]['slots']` is a 15-entry list: index 0 = SC, indices 7..14 =
    the 8 creature slots."""
    if not (0 <= p < len(players)):
        return None
    slots = players[p].get('slots', [])
    idx = 0 if slot == 0 else slot + 6
    return slots[idx] if 0 <= idx < len(slots) else None


def sim_scan_entries(entries, card_id):
    """`PSO3_AI_ScanSimEntries` (0x80259ef0) + `PSO3_List_ContainsShort7`
    (0x80259fac): scan the sim target-entry array (stride 0x50) for an entry whose
    id list contains `card_id`. Each entry's ids are a short list with its count at
    `+0x48`. Returns True on any hit."""
    for e in entries:
        for v in e.get('ids', []):
            if v == card_id:
                return True
    return False


def sim_append_values(entry, ids):
    """`PSO3_AI_AppendSimValues` (0x80259fe8): append `ids` to the entry's id list
    while its count is <= 0x23 (so the cap is 0x24 = 36 ids). Returns False when the
    cap is hit before finishing (the engine returns 0 mid-loop), else True."""
    for v in ids:
        if len(entry['ids']) > 0x23:
            return False
        entry['ids'].append(v)
    return True


def sim_reset_entries(entries):
    """`PSO3_AI_Sim_ResetFour` (0x80259f5c): clear 4 target entries (0x50 bytes
    each) and the array count. Here it clears the first 4 entries' id lists."""
    for i in range(4):
        if i < len(entries):
            entries[i]['ids'] = []
    return entries


def enumerate_attack_combos(faction, base_id, candidates, budget, guard,
                            get_weight, get_recipe, recipe_satisfied,
                            deck_card_id, card_type, action_cost, sum_stat,
                            cond_special, record_second, card_flags):
    """`PSO3_AI_EnumerateAttackCombos` (0x8025D0B8): walk the 5 combo RECIPES of a
    faction (weight ids 0x74..0x78 Hunters / 0x7B..0x7F Arkz, picked by
    `faction` 0/1) and emit a 0x4C-byte combo record for every recipe whose card-id
    list is FULLY matched by `candidates`.

    `get_recipe(get_weight(base + i))` returns the engine's `recipe+0x10` table
    `[count, id0, id1, ...]` (or None). `card_type(id0) != 4` (not an action card)
    drops `id0` and decrements the count, so the base card is not re-matched.
    Candidate matching mirrors the engine exactly: recipe slots outer, candidates
    inner, first-fit over UNUSED candidates and with NO early break (two candidates
    with the same deck id can both match one slot, which then fails the
    `matched == count` test). When all match, the action source card is the LAST
    combo card whose `record_second(prev, card)` is non-zero (otherwise `base_id`);
    `action_cost(cards)` must be `<= budget`. Each emitted record is
    `{'cards', 'count', 'action_cost' (+0x38), 'sum_stat' (+0x30), 'flags' (+0x3c,
    OR of `card_flags`), 'special' (+0x40), 'valid' (+0x44) = 1, 'tag' (+0x48) =
    0x19}`.

    QUIRK (verified in disassembly): the engine's `param_8` room guard is tested at
    the top of EVERY loop iteration but is NEVER decremented, so it is a one-shot
    "is there any room" flag; `PlanAttackHunter` (the only caller) passes `5`, the
    number of recipes, so it is effectively always satisfied. Pass `guard < 1` to
    reproduce the immediate return, else any positive value. Returns the list of
    combo records."""
    combos = []
    if guard < 1:
        return combos
    base = 0x74 if faction == 0 else 0x7b
    for i in range(5):
        recipe = get_recipe(get_weight(base + i))
        if recipe is None:
            continue
        if not recipe_satisfied(base_id, recipe):
            continue
        count = recipe[0]
        ids = list(recipe[1:])
        if card_type(ids[0]) != 4:
            ids = ids[1:]
            count -= 1
        if count < 0 or len(ids) < count:
            continue
        used = [False] * len(candidates)
        cards = []
        for slot in range(count):
            for ci, card in enumerate(candidates):
                if not used[ci] and deck_card_id(card) == ids[slot]:
                    used[ci] = True
                    cards.append(card)
        if len(cards) != count:
            continue
        src = base_id
        for c in cards:
            if record_second(src, c):
                src = c
        cost = action_cost(cards)
        if cost > budget:
            continue
        flags = 0
        for c in cards:
            flags |= card_flags(c)
        combos.append({'cards': cards, 'count': count, 'action_cost': cost,
                       'sum_stat': sum_stat(cards), 'flags': flags,
                       'special': cond_special(cards), 'valid': 1, 'tag': 0x19})
    return combos


def make_combo():
    """A blank `0x4C`-byte action-combo record (`PSO3_Object_InitFields18`): up to 6
    card pointers (`+0x00`), 6 CUMULATIVE sum-stats (`+0x18`), then `+0x30` sum stat,
    `+0x34` count, `+0x38` action cost, `+0x3C` flags, `+0x40` special, `+0x44`
    valid, `+0x48` tag."""
    return {'cards': [None] * 6, 'stats': [0] * 6, 'sum_stat': 0, 'count': 0,
            'action_cost': 0, 'flags': 0, 'special': 0, 'valid': 0, 'tag': 0}


def copy_combo(src):
    """`PSO3_Struct4c_Copy` (0x80269f20) - copy a combo record. NOTE the engine's
    byte-wise copy skips `+0x2C` (the 6th cumulative-stat slot); this dict copy is
    whole-record, a difference that can only show on a full 6-card combo."""
    return {'cards': list(src['cards']), 'stats': list(src['stats']),
            'sum_stat': src['sum_stat'], 'count': src['count'],
            'action_cost': src['action_cost'], 'flags': src['flags'],
            'special': src['special'], 'valid': src['valid'], 'tag': src['tag']}


def enumerate_action_combos(base_card, candidates, budget, max_size, out, capacity,
                            combo, bitmask,
                            card_id, slot_id, record_species, card_flags,
                            in_special_list, share_ability,
                            action_cost, sum_stat, cond_special):
    """`PSO3_AiPlan_EnumerateActionCombos` (0x80269934) - the depth-limited RECURSIVE
    action-combo builder. `PSO3_AiPlan_EnumerateActionCombos_Thunk` (0x802698A8)
    zeroes the record (`Object_InitFields18`), clears the out count and starts with
    an empty bitmask; `PlanAttackHunter` calls the thunk with `max_size` = the rand
    gate's 0/1/6 and `capacity` = 10.

    Each call first COPIES the current combo out when it is valid and non-empty.
    Then, while the combo is shorter than `max_size`, the out array has room and the
    running `action_cost` is still under `budget`, it tries each candidate whose
    bitmask bit is clear: build the slot-id list from the combo's cards plus the
    candidate (`slot_id`), cost it, and - when the cost fits AND
    `share_ability(last_card, candidate)` holds - append the candidate, update the
    cost/sum/special/flags, set `valid`, bump `tag` to 1 on the first special card,
    recurse with that bit set, then restore every field and drop the card.

    Callbacks: `card_id(card)` = `card+6`; `slot_id(card)` = `card+8`;
    `record_species(card_id)` = `record+0x96`; `card_flags(card)` = `card+0x28`;
    `in_special_list(card_id)` = `PSO3_List_ContainsShort5` (0x80269C5C, the static
    table at `DAT_8047DEE0`); `share_ability(a, b)` =
    `PSO3_CardTable_GetRecordById_Thunk2` (0x80269D38 - record+0x60 of `a` and
    record+0x58 of `b` share a bit); `action_cost`/`sum_stat`/`cond_special` take the
    slot-id list (`Plan_ComputeActionCost` / `Action_SumCardStat` /
    `AbilityCtx_CondKindIsSpecial`).

    NOTE the `valid` field: the engine's formula
    `(A - ((A==0) + (0x21 - species))) & 0xFF` with `A = 0x22 - species` reduces to
    **1 unless `species == 0x22`** (34). Returns the appended-to `out`."""
    if combo['valid'] != 0 and combo['count'] > 0 and len(out) < capacity:
        out.append(copy_combo(combo))
    count = combo['count']
    if count >= max_size or len(out) >= capacity or combo['action_cost'] >= budget:
        return out
    last = base_card if count == 0 else combo['cards'][count - 1]
    mask = 1
    for card in candidates:
        if bitmask & mask:
            mask <<= 1
            continue
        cid = card_id(card)
        is_special = in_special_list(cid)
        ids = [slot_id(combo['cards'][i]) for i in range(count)] + [slot_id(card)]
        cost = action_cost(ids)
        if cost <= budget and share_ability(last, card):
            special = cond_special(ids)
            stat = sum_stat(ids)
            saved = (combo['action_cost'], combo['sum_stat'], combo['flags'],
                     combo['special'], combo['valid'], combo['tag'])
            combo['action_cost'] = cost
            combo['sum_stat'] = stat
            combo['flags'] |= card_flags(card)
            combo['special'] = special
            s = record_species(cid)
            a = 0x22 - s
            combo['valid'] = (a - ((1 if a == 0 else 0) + (0x21 - s))) & 0xFF
            if combo['tag'] == 0 and is_special:
                combo['tag'] = 1
            combo['cards'][count] = card
            combo['stats'][count] = stat
            combo['count'] = count + 1
            enumerate_action_combos(
                base_card, candidates, budget, max_size, out, capacity, combo,
                bitmask | mask, card_id, slot_id, record_species, card_flags,
                in_special_list, share_ability, action_cost, sum_stat, cond_special)
            (combo['action_cost'], combo['sum_stat'], combo['flags'],
             combo['special'], combo['valid'], combo['tag']) = saved
            combo['count'] = count
            combo['cards'][count] = None
            if len(out) >= capacity:
                return out
        mask <<= 1
    return out


def cross_check(records, txtpath):
    """Cross-check the parsed records against pso_ep3_ai_personalities.txt (the
    decoded listing). Returns a list of mismatches."""
    import re
    errors = []
    if not os.path.exists(txtpath):
        return errors
    rows = []
    for line in open(txtpath, encoding='utf-8', errors='replace'):
        m = re.match(r'\s*@0x([0-9A-Fa-f]+)\s+(\S+)\s+(\d+)\s+weights\s+flags\s+0x([0-9A-Fa-f]+)', line)
        if m:
            rows.append((int(m.group(1), 16), m.group(2), int(m.group(3)), int(m.group(4), 16)))
    if len(rows) != len(records):
        errors.append('listing has %d records, file has %d' % (len(rows), len(records)))
        return errors
    for (off, name, nw, flags), r in zip(rows, records):
        want_flags = (r.table_type << 16) | r.has_next
        if (off, name, nw, flags) != (r.offset, r.name, len(r.weights), want_flags):
            errors.append('listing @0x%04X %s != file @0x%04X %s' % (off, name, r.offset, r.name))
    return errors


def main():
    try:
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    except Exception:
        pass
    path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT
    if not os.path.exists(path):
        print('SKIP: %s not found (extract aiprm.dat from the GCM first).' % path)
        return 0
    recs, errors = load(path)
    hunters = [r for r in recs if r.table_type == 0]
    arkz = [r for r in recs if r.table_type == 1]
    print('AIPrm.dat: %d records (%d Hunters / %d Arkz)'
          % (len(recs), len(hunters), len(arkz)))
    for r in recs[:3]:
        print('  @0x%04X %-16s type %d  %d weights' % (r.offset, r.name, r.table_type, len(r.weights)))
    # spot-check known decoded values from aiprm_weights_dump.txt
    sh = find(recs, 'Sample_Hunter')
    if sh is not None:
        for idx, want in ((0, 200), (1, 150), (4, -50), (0x60, 55)):
            if sh.weight(idx) != want:
                errors.append('Sample_Hunter weight[0x%X] = %d, expected %d'
                              % (idx, sh.weight(idx), want))
    gk = find(recs, 'Guykild')
    if gk is not None and sh is not None and gk.weight(0x60) == sh.weight(0x60):
        errors.append('Guykild/Sample_Hunter weight[0x60] should differ (personality)')
    # PSO3_AI_GetWeightRecordN chain walk
    if recs and (record_at(recs, 0) is not recs[0] or record_at(recs, 2) is not recs[2]
                 or record_at(recs, len(recs)) is not None):
        errors.append('GetWeightRecordN walk mismatch')
    # PSO3_AI_FindWeightRecord: first record of each faction
    hdef, adef = find_weight_record(recs, 0), find_weight_record(recs, 1)
    if (hdef is None or hdef.name != 'Sample_Hunter') or (adef is None or adef.name != 'Sample_Dark'):
        errors.append('faction default record mismatch: %s / %s'
                      % (hdef.name if hdef else None, adef.name if adef else None))
    xerr = cross_check(recs, os.path.join(ROOT, 'pso_ep3_ai_personalities.txt'))
    print('  cross-check vs pso_ep3_ai_personalities.txt: %s'
          % ('OK' if not xerr else 'MISMATCH'))
    errors += xerr
    # scorer port check: Hunters self-state (count tier + HP-ratio tier)
    w = {i: i + 1 for i in range(10)}.__getitem__
    if ai_self_state_hunter(2, 5, 10, w) != 2 + 8:      # w1 + w7 (hp 0.5)
        errors.append('ai_self_state_hunter count/HP mismatch')
    if ai_self_state_hunter(5, 1, 10, w) != 5 + 6:      # w4 + w5 (hp 0.1)
        errors.append('ai_self_state_hunter low-HP mismatch')
    one = lambda i: 1
    if ai_target_hunter(1, (5, 3, 3), (3, 4, 3), 10, 5, one) != 5:
        errors.append('ai_target_hunter all-terms mismatch')
    if ai_target_hunter(1, (5, 3, 3), (10, 3, 9), 8, 2, one) != 1:
        errors.append('ai_target_hunter no-terms mismatch')
    if ai_self_state_arkz(1, 5, 10, 2, True, one) != 4:
        errors.append('ai_self_state_arkz tier mismatch')
    if ai_self_state_arkz(4, 9, 10, 5, False, one) != 3:
        errors.append('ai_self_state_arkz high mismatch')
    if ai_target_priority_hunter(1, 5, 1, 0, (0, 0, 0), (0, 1), 2, one) != 6:
        errors.append('ai_target_priority_hunter all-terms mismatch')
    if ai_target_priority_hunter(10, 9, 3, 5, (0, 0, 0), (5, 5), 0, one) != 3:
        errors.append('ai_target_priority_hunter sparse mismatch')
    ids = lambda i: i
    h = ai_target_hunter(1, (5, 3, 3), (3, 4, 3), 10, 5, ids)
    a = ai_target_arkz(1, (5, 3, 3), (3, 4, 3), 10, 5, ids)
    if a != h + 15:                     # 5 triggered terms, each id +3
        errors.append('ai_target_arkz offset mismatch')
    hp = ai_target_priority_hunter(1, 5, 1, 0, (0, 0, 0), (0, 1), 2, ids)
    ap = ai_target_priority_arkz(1, 5, 1, 0, (0, 0, 0), (0, 1), 2, ids)
    if ap != hp + 18:                   # 6 triggered terms, each id +3
        errors.append('ai_target_priority_arkz offset mismatch')
    cand = ai_score_candidates((5, 0, 0), 1,
                               {'sc': (3, 4, 3), 'cards': [(1, 5, 1, 0, 0, 1)]},
                               10, 5, 2, one)
    if [c['kind'] for c in cand] != [1, 3] or [c['score'] for c in cand] != [3, 6]:
        errors.append('ai_score_candidates mismatch: %r' % (cand,))
    h0 = ai_target_hunter_0a11(1, (5, 3, 3), (3, 4, 3), 10, 5, ids)
    if h0 != h - 0x15 * 5:              # same 5 terms, ids -0x15
        errors.append('ai_target_hunter_0a11 offset mismatch')
    if ai_priority_hunter_12_1e(0, 5, 1, 0, True, one) != 5:
        errors.append('ai_priority_hunter_12_1e term mismatch')
    if ai_target_arkz_0d14(1, (5, 3, 3), (3, 4, 3), 10, 5, ids) != h0 + 15:
        errors.append('ai_target_arkz_0d14 offset mismatch')
    p12 = ai_priority_hunter_12_1e(0, 5, 1, 0, True, ids)
    pa = ai_priority_arkz_15_21(0, 5, 1, 0, True, ids)
    if pa != p12 + 15:
        errors.append('ai_priority_arkz_15_21 offset mismatch')
    sc_cand = ai_self_state_candidates(10, [1, 2])
    if [c['kind'] for c in sc_cand] != [0, 2, 2] or \
            [c['score'] for c in sc_cand] != [10, 11, 12]:
        errors.append('ai_self_state_candidates mismatch: %r' % (sc_cand,))
    cs = apply_plan_continuity_bonus([0, 0, 0, 0, 0, 0],
                                     [('A', 3), ('B', 0), ('A', 1)], 'A', 10)
    if cs != [0, 10, 0, 10, 0, 0]:
        errors.append('apply_plan_continuity_bonus mismatch: %r' % (cs,))
    cands = apply_repeat_target_penalty([{'id': 'A', 'score': 100},
                                         {'id': 'C', 'score': 100}],
                                        [('A', 1), ('C', 2)], 20)
    if cands[0]['score'] != 80 or cands[0]['count'] != 1 or cands[1]['score'] != 100:
        errors.append('apply_repeat_target_penalty mismatch: %r' % (cands,))
    if ai_weight_for_card_entry(True, 2, 5, 2, one) != 12:
        errors.append('ai_weight_for_card_entry base mismatch')
    if ai_weight_for_card_entry(False, 3, 2, 4, one) != 18:
        errors.append('ai_weight_for_card_entry tier mismatch')
    wh = ai_weight_for_card_entry(True, 1, 1, 2, ids, 0)
    wa = ai_weight_for_card_entry(True, 1, 1, 2, ids, 1)
    if wa != wh + 18:                   # 3 id terms, each +6 (shared +6 pairing)
        errors.append('ai_weight_for_card_entry +6 mismatch')
    pw = ai_picker_weights_arkz([True, True, True, True], 0, 1, 1, 2, one)
    if pw != [1, 3, 3, 1]:
        errors.append('ai_picker_weights_arkz mismatch: %r' % (pw,))
    if ai_picker_weights_arkz([False, False, False, False], 5, 0, 0, 0, one) != [0, 0, 0, 0]:
        errors.append('ai_picker_weights_arkz empty mismatch')
    hw = ai_picker_weights_hunter([True, True, True, True, True], False, False, 1, 2, one)
    if hw != [1, 1, 3, 3, 1]:
        errors.append('ai_picker_weights_hunter mismatch: %r' % (hw,))
    if ai_picker_weights_hunter([False] * 5, True, True, 0, 0, one) != [0, 0, 0, 0, 0]:
        errors.append('ai_picker_weights_hunter empty mismatch')
    if ai_choose_strategy(1, 5, 2, 0, [], 0, one) != 0:
        errors.append('ai_choose_strategy kind-0 mismatch')
    if ai_choose_strategy(0, 5, 2, 0, [], 0, one) != 3:
        errors.append('ai_choose_strategy kind-3 mismatch')
    if ai_choose_strategy(1, 5, 2, 0, [], 0, ids) != 5:
        errors.append('ai_choose_strategy kind-5 mismatch')
    if ai_choose_strategy_area(1, 1, True, 0x50, [], 0, one) != 3:
        errors.append('ai_choose_strategy_area mismatch')
    if ai_choose_strategy_37(False, True, 1, 1, True, True, [], 0, one) != 1:
        errors.append('ai_choose_strategy_37 kind-1 mismatch')
    if ai_choose_strategy_37(False, False, 1, 5, True, True, [], 0, one) != 0:
        errors.append('ai_choose_strategy_37 kind-0 mismatch')
    if ai_behaviour_flag(0, 1, 2) != 2:
        errors.append('ai_behaviour_flag mismatch')
    c37, c3e, c46 = (lambda: 9), (lambda: 8), (lambda: 7)
    if (select_plan_mode(True, 0, c37, c3e, c46),
            select_plan_mode(False, 0, c37, c3e, c46),
            select_plan_mode(False, 3, c37, c3e, c46),
            select_plan_mode(False, 5, c37, c3e, c46)) != (9, 8, 7, 5):
        errors.append('select_plan_mode dispatch mismatch')
    threat = {(0, 0): 5, (1, 0): 2, (2, 0): 2}
    cost = {(0, 0): 0, (1, 0): 3, (2, 0): 1}
    if choose_escape_square([(0, 0), (1, 0), (2, 0)], (0, 0),
                            lambda s: threat[s], lambda s: cost[s]) != (2, 0):
        errors.append('choose_escape_square mismatch')
    if choose_escape_square([(0, 0)], (0, 0), lambda s: 5, lambda s: 0) is not None:
        errors.append('choose_escape_square no-move mismatch')
    if ai_choose_strategy_3a(False, True, 1, 1, True, True, True, [], 0, one) != 1:
        errors.append('ai_choose_strategy_3a kind-1 mismatch')
    if ai_choose_strategy_3a(False, False, 1, 1, False, False, False, [], 0, one) != 0:
        errors.append('ai_choose_strategy_3a kind-0 mismatch')
    if (ai_effective_move_range(5, 3), ai_effective_move_range(2, 4)) != (3, 2):
        errors.append('ai_effective_move_range mismatch')
    # the Arkz choosers are the Hunter ones +6, so the decision must be identical
    if ai_choose_strategy_area(1, 1, True, 0x50, [], 0, ids, base_id=0x3E) != \
            ai_choose_strategy_area(1, 1, True, 0x50, [], 0, ids, base_id=0x44):
        errors.append('ai_choose_strategy_area +6 consistency mismatch')
    # plan-step executors: the builders write the documented 0xB4 fields
    ss = build_set_card_step(2, 7, 100, 55, 3)
    if (ss['action_type'], ss['kind'], ss['move_cost'], ss['target_id'],
            ss['owner'], ss['actor'], ss['is_assist'], ss['label']) != \
            (2, 0, 3, 55, 2, 2, 0, ''):
        errors.append('build_set_card_step mismatch: %r' % (ss,))
    sa = build_set_card_step(2, 7, 100, 55, 3, is_assist=True, assist_slot=4)
    if (sa['actor'], sa['is_assist']) != (4, 1):
        errors.append('build_set_card_step assist mismatch: %r' % (sa,))
    sm = build_set_card_step(2, 7, 100, 55, 3, target_x=6, target_y=4)
    if (sm['target_x'], sm['target_y'], sm['actor']) != (6, 4, 2):
        errors.append('build_set_card_step monster-placement mismatch: %r' % (sm,))
    es = build_escape_step(1, 3, 9, 7, 5, 6, 2)
    if (es['action_type'], es['kind'], es['label'], es['target_x'],
            es['target_y'], es['move_cost'], es['target_id']) != \
            (3, 1, 'escape', 5, 6, 2, 7):
        errors.append('build_escape_step mismatch: %r' % (es,))
    ap = build_approach_step(1, 3, 9, 7, 5, 6, 2)
    if (ap['action_type'], ap['kind'], ap['label']) != (3, 3, 'approch'):
        errors.append('build_approach_step mismatch: %r' % (ap,))
    am = build_attack_step(1, True, 3, 9, 7, 5, 6, move_cost=2, action_cost=4)
    if (am['action_type'], am['kind'], am['label'], am['source_field'],
            am['move_cost'], am['target_x'], am['target_y']) != \
            (3, 2, 'attack', 0, 2, 5, 6):
        errors.append('build_attack_step move mismatch: %r' % (am,))
    ai_step = build_attack_step(1, False, 3, 9, 7, 5, 6, move_cost=2, action_cost=4,
                                target_ids=[11, 12], combo_ids=[21], best_slot=5)
    if (ai_step['action_type'], ai_step['kind'], ai_step['source_field'],
            ai_step['move_cost'], ai_step['target_ids'], ai_step['combo_ids'],
            ai_step['best_slot'], ai_step['in_place_flag']) != \
            (4, 3, 3, 4, [11, 12], [21], 5, 1):
        errors.append('build_attack_step in-place mismatch: %r' % (ai_step,))
    if (plan_executor_for_mode(0), plan_executor_for_mode(1),
            plan_executor_for_mode(3), plan_executor_for_mode(5)) != \
            ('set_card', 'escape', 'attack', None):
        errors.append('plan_executor_for_mode dispatch mismatch')
    gs = build_guard_step(1, 3, 9, 7, 5, 6, 2)
    if (gs['action_type'], gs['kind'], gs['label'], gs['target_x'],
            gs['target_y'], gs['move_cost']) != (3, 4, 'guard', 5, 6, 2):
        errors.append('build_guard_step mismatch: %r' % (gs,))
    sq, own = choose_guard_square([(0, 0), (1, 0), (2, 0)], lambda s: s[0] != 2,
                                  lambda s: {0: 5, 1: 2}[s[0]], lambda s: 9)
    if sq != (1, 0) or own != 9:
        errors.append('choose_guard_square mismatch: %r %r' % (sq, own))
    if choose_guard_square([(9, 9)], lambda s: False, lambda s: 0, lambda s: 0) != (None, None):
        errors.append('choose_guard_square empty mismatch')
    md = lambda a, b: abs(a[0] - b[0]) + abs(a[1] - b[1])
    cards = [{'field1': 0, 'pos': (0, 0)}, {'field1': 1, 'pos': (5, 0)},
             {'field1': 1, 'pos': (2, 0)}]
    if choose_approach_card(cards, (0, 0), False, md) != 2:
        errors.append('choose_approach_card nearest mismatch')
    cards2 = [{'field1': 1, 'pos': (5, 0)}, {'field1': 0, 'pos': (0, 0)}]
    if choose_approach_card(cards2, (0, 0), True, md) != 1:
        errors.append('choose_approach_card gate-on mismatch')
    if choose_approach_card(cards2, (0, 0), False, md) != 0:
        errors.append('choose_approach_card gate-off mismatch')
    # GridRegion: MSB-first bit per x, row = y
    gr = GridRegion().set(0, 0).set(15, 3)
    if not (gr.test(0, 0) and gr.test(15, 3) and not gr.test(1, 0)
            and gr.rows[0] == 0x80000000 and gr.rows[3] == 0x10000):
        errors.append('GridRegion bit mismatch: %r' % (gr.rows,))
    if gr.any_bit(1) or not gr.any_bit(0) or gr.pop_count() != 2:
        errors.append('GridRegion any/pop mismatch')
    if GridRegion().test(99, 99):
        errors.append('GridRegion bounds mismatch')
    gi = GridRegion().intersect(GridRegion().set(0, 0), GridRegion().set(0, 0).set(15, 3))
    if gi.pop_count() != 1 or gi.rows[3] != 0:
        errors.append('GridRegion intersect mismatch')
    dl = GridRegion().draw_line(1, 1, 4, 1)
    if dl.pop_count() != 4 or not all(dl.test(x, 1) for x in range(1, 5)):
        errors.append('GridRegion draw_line h mismatch')
    dd = GridRegion().draw_line(0, 0, 3, 3)
    if dd.pop_count() != 4 or not (dd.test(0, 0) and dd.test(3, 3)):
        errors.append('GridRegion draw_line diag mismatch')
    br = GridRegion().build_radius(5, 5, 1, lambda x, y: True)
    if br.pop_count() != 9 or not (br.test(4, 5) and br.test(5, 4) and br.test(6, 6)):
        errors.append('GridRegion build_radius mismatch: %r' % (br.pop_count(),))
    brg = GridRegion().build_radius(5, 5, 1, lambda x, y: y != 4)
    if brg.test(5, 4) or not brg.test(5, 5):
        errors.append('GridRegion build_radius gate mismatch')
    # CostMap: index is [x*0x10 + y] (transposed), 0x7F unreachable
    cm = CostMap().set(2, 3, 5)
    if cm.get(2, 3) != 5 or cm.get(3, 2) != 0 or cm.get(99, 0) != 0x7F:
        errors.append('CostMap index mismatch')
    cm2 = CostMap().set(1, 1, 2).set(2, 2, 9)
    r_le = cm2.threshold_to_region(GridRegion(), 5, 1)
    if not (r_le.test(1, 1) and not r_le.test(2, 2)):
        errors.append('CostMap threshold mode1 mismatch')
    r_ge = cm2.threshold_to_region(GridRegion(), 5, 0)
    if r_ge.test(1, 1) or not r_ge.test(2, 2):
        errors.append('CostMap threshold mode0 mismatch')
    tm = build_threat_map(CostMap(), GridRegion().set(4, 4), [(1, 0, 3)],
                          lambda x, y: True)
    if tm.get(5, 4) != 3 or tm.get(4, 4) != 0 or tm.get(6, 4) != 0:
        errors.append('build_threat_map mismatch: %r' % (tm.get(5, 4),))
    costs = {(1, 1): 0, (2, 1): 1, (3, 1): 2}
    bmc = build_move_cost_map([(1, 1), (2, 1), (3, 1)], (1, 1), lambda s: costs[s])
    if (bmc.get(1, 1), bmc.get(2, 1), bmc.get(3, 1), bmc.get(4, 4)) != (0, 1, 2, 0x7f):
        errors.append('build_move_cost_map mismatch')
    bv = lambda x, y: 0 <= x < 16 and 0 <= y < 16
    bt = lambda x, y: 2 if (x, y) == (1, 0) else 1
    acm0 = build_ai_cost_map(0, 0, 0x7f, None, 0, bv, bt)
    acm1 = build_ai_cost_map(0, 0, 0x7f, None, 1, bv, bt)
    acm2 = build_ai_cost_map(0, 0, 0x7f, None, 2, bv, bt)
    acm3 = build_ai_cost_map(0, 0, 0x7f, None, 3, bv, bt)
    if (acm0.get(1, 0), acm1.get(1, 0), acm2.get(1, 0), acm3.get(1, 0)) != \
            (0x7f, 2, 1, 0x7f):
        errors.append('build_ai_cost_map mode mismatch: %r' % (
            acm0.get(1, 0), acm1.get(1, 0), acm2.get(1, 0), acm3.get(1, 0)))
    acmb = build_ai_cost_map(0, 0, 2, None, 0, bv, bt)
    if acmb.get(1, 1) != 2 or acmb.get(2, 0) != 0x7f:
        errors.append('build_ai_cost_map budget mismatch: %r %r' % (
            acmb.get(1, 1), acmb.get(2, 0)))
    # warp line segments: 5 groups, BOTH endpoints required, emitted bidirectionally
    tiles = {(2, 3): 0x31, (5, 6): 0x31}
    segs = build_line_segments(16, 16, lambda x, y: tiles.get((x, y), 0),
                               lambda x, y: False)
    if segs != [((2, 3), (5, 6), 1), ((5, 6), (2, 3), 1)]:
        errors.append('build_line_segments mismatch: %r' % (segs,))
    if resolve_warp_tile(segs, 2, 3, 1) != ((5, 6), True) or \
            resolve_warp_tile(segs, 0, 0, 1) != ((0, 0), False):
        errors.append('resolve_warp_tile mismatch')
    if build_line_segments(16, 16, lambda x, y: 0x32 if (x, y) == (1, 1) else 0,
                           lambda x, y: False):
        errors.append('build_line_segments single-tile mismatch')
    segs0 = build_line_segments(16, 16, lambda x, y: tiles.get((x, y), 0),
                                lambda x, y: (x, y) == (2, 3))
    if segs0 != [((2, 3), (5, 6), 0), ((5, 6), (2, 3), 0)] or \
            resolve_warp_tile(segs0, 2, 3, 1) != ((2, 3), False) or \
            resolve_warp_tile(segs0, 2, 3, 0) != ((5, 6), True):
        errors.append('resolve_warp_tile blocked mismatch: %r' % (segs0,))

    def _sim():
        return {'players': [{'move_budget': 10, 'action_budget': 10,
                             'slots': [{'id': i, 'flags': 0} for i in range(16)]}
                            for _ in range(4)]}

    # Sim_ApplyChosenAction: charge both budgets, then dispatch by action type
    calls = []
    sim_m = _sim()
    sim_apply_chosen_action(
        sim_m, make_plan_step(3, 0, 2, 2, 7, 2, move_cost=2, target_x=9,
                              target_y=9, owner=0),
        get_d8=lambda s: 0,
        player_slot_live=lambda d, o, c: calls.append(('live', o, c)),
        build_line_segments_and_resolve_warp=lambda s, sl, x, y: calls.append(
            ('warp', x, y)))
    if sim_m['players'][0]['move_budget'] != 8 \
            or sim_m['players'][0]['action_budget'] != 8 \
            or calls != [('live', 0, 2), ('warp', 9, 9)]:
        errors.append('sim_apply_chosen_action move mismatch: %r %r'
                      % (sim_m, calls))
    sim_z = _sim()
    sim_apply_chosen_action(sim_z, make_plan_step(3, 0, 2, 2, 7, 2, move_cost=0,
                                                  owner=0),
                            get_d8=lambda s: 0,
                            player_slot_live=lambda d, o, c:
                                errors.append('charged a zero-cost step'))
    if sim_z['players'][0]['move_budget'] != 10:
        errors.append('sim_apply_chosen_action zero-cost mismatch')
    set_calls = []
    sim_s = _sim()
    sim_apply_chosen_action(sim_s, make_plan_step(2, 3, 1, 100, 55, 0,
                                                  move_cost=1, owner=0),
                            place_card_via_thunk=lambda s, sl, x, y:
                                set_calls.append(('place', x, y)))
    sim_apply_chosen_action(sim_s, make_plan_step(2, 4, 1, 100, 55, 0,
                                                  move_cost=1, owner=0,
                                                  is_assist=1),
                            place_card_assist_thunk=lambda s, sl, a:
                                set_calls.append(('assist', a)))
    if set_calls != [('place', 0, 0), ('assist', 4)]:
        errors.append('sim_apply_chosen_action set mismatch: %r' % (set_calls,))
    fi_calls = []
    sim_a = _sim()
    sim_apply_chosen_action(sim_a, make_plan_step(4, 0, 1, 5, 9, 3, move_cost=1,
                                                  owner=0, combo_ids=[11, 12, -1],
                                                  target_ids=[9]),
                            find_or_init_player_card_slot=lambda s, slots, n:
                                fi_calls.append([sl['id'] for sl in slots]))
    if fi_calls != [[5, 11, 12]]:
        errors.append('sim_apply_chosen_action attack mismatch: %r' % (fi_calls,))
    if sim_find_card_slot_by_id(sim_a, -1) is not None \
            or sim_find_card_slot_by_id(sim_a, 99) is not None \
            or sim_find_card_slot_by_id(sim_a, 3)['id'] != 3:
        errors.append('sim_find_card_slot_by_id mismatch')
    # sim-board accessor layer
    if sim_grid_distance(2, 3, 5, 7) != 7 or sim_grid_distance(4, 4, 4, 4) != 0:
        errors.append('sim_grid_distance mismatch')
    if sim_player_field28([{'field28': 7}], 0) != 7 \
            or sim_player_field28([{'field28': 7}], 1) != -1:
        errors.append('sim_player_field28 mismatch')
    pslots = [{'id': 'SC'}] + [None] * 6 + [{'id': i} for i in range(8)]
    players0 = [{'slots': pslots}]
    if (sim_card_slot(players0, 0, 0)['id'] != 'SC'
            or sim_card_slot(players0, 0, 1) is not pslots[7]
            or sim_card_slot(players0, 0, 8) is not pslots[14]
            or sim_card_slot(players0, 5, 0) is not None):
        errors.append('sim_card_slot mismatch')
    ents = [{'ids': [1, 2, 3]}, {'ids': [4, 5]}]
    if not sim_scan_entries(ents, 4) or sim_scan_entries(ents, 9) \
            or not sim_scan_entries(ents, 3):
        errors.append('sim_scan_entries mismatch')
    e_full = {'ids': [0] * 36}
    if sim_append_values(e_full, [7]) or len(e_full['ids']) != 36:
        errors.append('sim_append_values cap mismatch')
    e_new = {'ids': []}
    if not sim_append_values(e_new, [1, 2]) or e_new['ids'] != [1, 2]:
        errors.append('sim_append_values mismatch')
    rst = sim_reset_entries([{'ids': [1]}, {'ids': [2]}, {'ids': [3]},
                             {'ids': [4]}, {'ids': [5]}])
    if [e['ids'] for e in rst] != [[], [], [], [], [5]]:
        errors.append('sim_reset_entries mismatch')
    # attack-combo enumerator: recipe matching + the skip-first-if-not-action rule
    cands = [{'id': 10, 'deck': 5, 'flags': 1},
             {'id': 11, 'deck': 6, 'flags': 2}]
    recipes = {0: [2, 5, 6], 1: [3, 9, 5, 6]}
    rtypes = {5: 4, 6: 4, 9: 0}

    def _eac(budget, guard):
        return enumerate_attack_combos(
            0, 100, cands, budget, guard,
            get_weight=lambda i: i - 0x74,
            get_recipe=lambda w: recipes.get(w),
            recipe_satisfied=lambda b, r: True,
            deck_card_id=lambda c: c['deck'],
            card_type=lambda cid: rtypes[cid],
            action_cost=lambda cs: sum(c['id'] for c in cs),
            sum_stat=lambda cs: 100,
            cond_special=lambda cs: 7,
            record_second=lambda s, c: 0,
            card_flags=lambda c: c['flags'])

    eac = _eac(99, 1)
    if len(eac) != 2 or eac[0]['count'] != 2 or eac[1]['count'] != 2 \
            or [c['deck'] for c in eac[0]['cards']] != [5, 6] \
            or eac[0]['flags'] != 3 or eac[0]['tag'] != 0x19 \
            or eac[0]['action_cost'] != 21 or eac[0]['special'] != 7:
        errors.append('enumerate_attack_combos mismatch: %r' % (eac,))
    if _eac(10, 1):
        errors.append('enumerate_attack_combos budget mismatch')
    if _eac(99, 0):
        errors.append('enumerate_attack_combos guard mismatch')
    # action-combo enumerator: recursive, bitmask, valid/tag rules
    A = {'id': 10, 'slot': 100, 'flags': 1}
    B = {'id': 11, 'slot': 101, 'flags': 2}

    def _eac_action(species, capacity=10, max_size=6, budget=100):
        out = []
        enumerate_action_combos(
            {'id': 1, 'slot': 99}, [A, B], budget, max_size, out, capacity,
            make_combo(), 0,
            card_id=lambda c: c['id'], slot_id=lambda c: c['slot'],
            record_species=lambda cid: species, card_flags=lambda c: c['flags'],
            in_special_list=lambda cid: cid == 10, share_ability=lambda a, b: True,
            action_cost=lambda ids: len(ids), sum_stat=lambda ids: len(ids) * 5,
            cond_special=lambda ids: 0)
        return out

    eac_a = _eac_action(0x20)
    if (len(eac_a) != 4 or [c['count'] for c in eac_a] != [1, 2, 1, 2]
            or eac_a[0]['cards'][0] is not A or eac_a[0]['tag'] != 1
            or eac_a[0]['valid'] != 1 or eac_a[0]['sum_stat'] != 5
            or eac_a[1]['cards'][1] is not B or eac_a[1]['flags'] != 3
            or eac_a[1]['sum_stat'] != 10
            or eac_a[2]['cards'][0] is not B or eac_a[2]['tag'] != 0
            or eac_a[3]['cards'][0] is not B or eac_a[3]['cards'][1] is not A):
        errors.append('enumerate_action_combos mismatch: %r' % (eac_a,))
    if _eac_action(0x22):
        errors.append('enumerate_action_combos valid-0 mismatch')
    if len(_eac_action(0x20, capacity=2)) != 2:
        errors.append('enumerate_action_combos capacity mismatch')
    if _eac_action(0x20, max_size=0) or _eac_action(0x20, budget=0):
        errors.append('enumerate_action_combos guard mismatch')
    # plan state machine: finished when the candidate list is spent / no SC / 5 steps
    fin = {'commit': 0, 'cand_count': 0, 'cand_index': 0, 'step_count': 0,
           'sc_present': True, 'faction': 0, 'steps': [], 'candidates': [],
           'plan_step_a': lambda s: 0, 'plan_step_b': lambda s, c: 0}
    if plan_state_machine(fin) != 1:
        errors.append('plan_state_machine exhausted mismatch')
    if plan_state_machine(dict(fin, cand_count=5, sc_present=False)) != 1:
        errors.append('plan_state_machine no-SC mismatch')
    if plan_state_machine(dict(fin, cand_count=5, step_count=6)) != 1:
        errors.append('plan_state_machine step-cap mismatch')
    if plan_state_machine(dict(fin, cand_count=5, faction=2)) != 1:
        errors.append('plan_state_machine faction mismatch')
    choose = dict(fin, cand_count=3, steps=[{'action_type': 3}],
                  plan_step_a=lambda s: 1)
    if plan_state_machine(choose) != 0 or choose['commit'] != 1:
        errors.append('plan_state_machine choose mismatch')
    # commit path: a non-stop step applies/refreshes/appends and advances the count
    log = []
    st = {'commit': 1, 'cand_index': 2, 'cand_count': 3, 'step_count': 0,
          'faction': 0, 'sc_present': True, 'steps': [{'action_type': 3}],
          'candidates': [{}, {}, {}],
          'apply_step': lambda s: log.append('apply'),
          'refresh': lambda: log.append('refresh'),
          'append_step': lambda s: log.append('append'),
          'repeat_penalty': lambda: log.append('penalty'),
          'reset_state': lambda: log.append('reset'),
          'reset_state_alt': lambda: log.append('reset_alt'),
          'plan_step_a': lambda s: 0, 'plan_step_b': lambda s, c: 0}
    if plan_state_machine(st) != 0 or st['step_count'] != 1 or st['commit'] != 0 \
            or st['cand_index'] != 0 or log != ['apply', 'refresh', 'append',
                                                'penalty', 'reset']:
        errors.append('plan_state_machine commit mismatch: %r %r' % (st, log))
    # a committed "stop" step is dropped (no apply/append, count unchanged)
    st_stop = dict(st, commit=1, cand_index=0, step_count=0,
                   steps=[{'action_type': 6}],
                   apply_step=lambda s: errors.append('stop applied'),
                   append_step=lambda s: errors.append('stop appended'),
                   reset_state=lambda: None, reset_state_alt=lambda: None)
    plan_state_machine(st_stop)
    if st_stop['step_count'] != 0 or st_stop['commit'] != 0:
        errors.append('plan_state_machine stop-step mismatch')
    # driver: begin -> step -> finished (phase 0/1/2)
    pst = {'phase': 1, 'commit': 0, 'cand_count': 0, 'cand_index': 0,
           'step_count': 0, 'sc_present': True, 'faction': 0, 'steps': [],
           'candidates': [], 'plan_step_a': lambda s: 0,
           'plan_step_b': lambda s, c: 0}
    if plan_driver(pst, 1) != 1 or pst['phase'] != 2:
        errors.append('plan_driver finish mismatch')
    pst2 = {'phase': 0, 'begin': lambda: True}
    if plan_driver(pst2, 1) != 0 or pst2['phase'] != 1:
        errors.append('plan_driver begin mismatch')
    pst3 = {'phase': 1}
    if plan_driver(pst3, 0) != 0 or pst3['phase'] != 0:
        errors.append('plan_driver reset mismatch')
    # PlanBegin resets the counters/plan and runs the callbacks in order
    blog = []
    bst = {'faction': 0,
           'reset_working': lambda: blog.append('rw'),
           'clear_plan': lambda: blog.append('cp'),
           'refresh': lambda: blog.append('rf'),
           'repeat_penalty': lambda: blog.append('rp'),
           'reset_state': lambda: blog.append('rs'),
           'reset_state_alt': lambda: blog.append('rsa'),
           'cand_index': 7, 'commit': 1}
    if plan_begin(bst) != 1 or bst['cand_index'] != 0 or bst['commit'] != 0 \
            or blog != ['rw', 'cp', 'rf', 'rp', 'rs']:
        errors.append('plan_begin mismatch: %r' % (blog,))
    # RefreshCounts: the set/move checks gate on ctx+0x2C (< 3 / < 4)
    rc = refresh_counts({'phase_field': 0}, lambda: 4, lambda: 2, lambda: 1)
    if (rc['live_count'], rc['hand_count'], rc['controlled']) != (4, 2, 1):
        errors.append('refresh_counts low mismatch: %r' % (rc,))
    rc = refresh_counts({'phase_field': 4}, lambda: 4, lambda: 2, lambda: 1)
    if (rc['live_count'], rc['hand_count'], rc['controlled']) != (4, 0, 0):
        errors.append('refresh_counts high mismatch: %r' % (rc,))
    rc = refresh_counts({'phase_field': 3}, lambda: 4, lambda: 2, lambda: 1)
    if (rc['hand_count'], rc['controlled']) != (0, 1):
        errors.append('refresh_counts boundary mismatch: %r' % (rc,))
    rst = reset_ai_state({'mode_a': 1, 'best_flag': 1, 'total': 0, 'combo_count': 5,
                          'target_count': 3, 'best_card_index': 7, 'best_x': 4})
    if (rst['mode_a'], rst['best_flag'], rst['total'], rst['combo_count'],
            rst['target_count'], rst['best_card_index'], rst['best_x']) != \
            (0, 0, 0x7f, 0, 0, 0, 4):
        errors.append('reset_ai_state mismatch: %r' % (rst,))
    if ai_choose_strategy(1, 1, 1, 0x40, [], 0, ids, base_id=0x46) != \
            ai_choose_strategy(1, 1, 1, 0x40, [], 0, ids, base_id=0x4C):
        errors.append('ai_choose_strategy +6 consistency mismatch')
    # every record's id space must cover its documented range
    for r in recs:
        want = 121 if r.table_type == 0 else 128
        if len(r.weights) != want:
            errors.append('%s: %d weights, expected %d' % (r.name, len(r.weights), want))
    if errors:
        print('RESULT: FAIL')
        for e in errors:
            print('  - ' + e)
        return 1
    print('RESULT: PASS - chain consumed the file exactly; all payload sizes match')
    return 0


if __name__ == '__main__':
    sys.exit(main())
