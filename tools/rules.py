"""PSO Episode III - headless card-rules engine (Phase-2 port artifact).

    python tools/rules.py              # run the self-test over the shipped card DB
    python tools/rules.py --demo       # set up a synthetic board and print a resolved play
    python tools/rules.py --mode N     # force one target mode in the self-test

This is the "headless asset + rules harness" from pso_ep3_port_plan.md section 10.
It implements the three interpreted languages the card data is written in, with
semantics taken directly from the shipped executable (verified by decompilation):

  * MAGNITUDE  - the ability-slot +0x02 expression (`PSO3_CardAbility_ParseMagnitude`
                 0x80249690 + `PSO3_MagnitudeExpr_NextToken` 0x802494BC). Operators
                 `+ - * / //` evaluated strictly left-to-right, no precedence.
                 `/`  = floor(a/b + 0.5)  (round half up; 0x8024510C adds the 0.5
                          constant then floors via 0x8034C2D0)
                 `//` = floor(a/b)         (0x802450E8 floors via 0x8034C2D0)
                 Division is float32; the operands are uint32.  `d`/`dc` set the
                 caller's "dice-dependent" flag.
  * CONDITION  - the ability-slot +0x16 ASCII DSL (`PSO3_CardCond_Evaluate`
                 0x80248968, 50-case table at 0x8047B6FC keyed on the first char;
                 the shipped set uses C c d h i n o r s t).
  * TARGET     - the ability-slot +0x1a decimal selector (`pNN`), resolved by the
                 50-entry table in `PSO3_CardAbility_ResolveTargets` 0x8024B608.

The record map itself is `pso_ep3_card_record_map.txt`; the three language
references are `pso_ep3_card_magnitude_vars.txt`, `pso_ep3_card_conditions.txt`
and `pso_ep3_card_targeting.txt`.

Port note: the rules engine needs only two data operations (handle -> card, id ->
record; see `pso_ep3_combat_technique.md` section 5 / Blocks 86-87), so this model
is deliberately plain Python with no engine dependency.
"""
import sys, os, struct, math

sys.path.insert(0, os.path.dirname(__file__))
import carddb

# ---------------------------------------------------------------------------
# record helpers (the card DB is big-endian, 0x128 bytes/record)
# ---------------------------------------------------------------------------

def f32(x):
    """Round a Python float to IEEE-754 single precision (the game divides in f32)."""
    return struct.unpack('>f', struct.pack('>f', float(x)))[0]

# Attack-range templates, DOL 0x8047AF80 (9 entries x 0x18 = 6 u32 rows, 5
# nibbles each, one nibble per cell). The loader expands template `sel` over the
# inline grid at record+0x70; `sel` is bits 8-11 of record+0x80. Row r / col c
# maps to dx = c-2, dy = 4-r, so the card sits at row 4 col 2 and row 0 is four
# squares ahead. Template 6 = 0xFFFFF everywhere = the whole-field marker.
RANGE_TEMPLATES = (
    (0, 0, 0, 0x100, 0, 0),                                    # 1 single cell (ahead)
    (0, 0, 0, 0x1110, 0, 0),                                   # 2 horizontal 3
    (0, 0x100, 0x100, 0x100, 0, 0),                            # 3 vertical 3
    (0, 0, 0, 0x1110, 0x1010, 0x1110),                         # 4 hollow 3x3
    (0, 0, 0x100, 0x100, 0, 0),                                # 5 vertical 2
    (0xFFFFF, 0xFFFFF, 0xFFFFF, 0xFFFFF, 0xFFFFF, 0xFFFFF),    # 6 whole field
    (0, 0, 0x100, 0x1110, 0x1010, 0x1110),                     # 7 (unused)
    (0, 0x1110, 0x1110, 0x1110, 0, 0),                         # 8 filled 3x3 (Dark Meteor)
    (0, 0, 0, 0, 0, 0),                                        # 9 empty (assists)
)

MAG_TOKENS = ['f', 'd', 'ap', 'tp', 'hp', 'mhp', 'dm', 'tdm', 'tf', 'ac', 'php',
              'dc', 'cs', 'a', 'kap', 'ktp', 'dn', 'hf', 'df', 'ff', 'ef',
              'bi', 'ab', 'mc', 'dk', 'sa', 'gn', 'wd', 'tt', 'lv', 'adm',
              'ddm', 'sat', 'edm', 'ldm', 'rdm', 'fdm', 'ndm', 'ehp']
MAG_INDEX = {t: i for i, t in enumerate(MAG_TOKENS)}
DICE_INDICES = (MAG_INDEX['d'], MAG_INDEX['dc'])


class Record:
    """A decoded 0x128-byte card definition record (big-endian)."""
    __slots__ = ('raw', 'id', 'type', 'cost', 'hp_packed', 'ap_packed',
                 'tp_packed', 'mv_packed', 'rarity', 'species', 'card_class',
                 'slots', 'range_sel', 'range_words', 'name', 'short_en')

    def __init__(self, raw):
        self.raw = raw
        self.id = u32(raw, 0)
        self.name = _sjis(_cbytes(raw, 0x04, 0x40))
        self.short_en = _sjis(_cbytes(raw, 0xBF, 0x0A))
        self.type = raw[0x44]
        self.cost = raw[0x45]
        self.hp_packed = u16(raw, 0x48)
        self.ap_packed = u16(raw, 0x4C)
        self.tp_packed = u16(raw, 0x50)
        self.mv_packed = u16(raw, 0x54)
        self.rarity = raw[0x93]
        self.species = u16(raw, 0x96)
        self.card_class = raw[0x92]
        # range selector = bits 8-11 of record[+0x80] (which is also grid row 4)
        self.range_sel = (u32(raw, 0x80) >> 8) & 0xF
        self.range_words = [u32(raw, 0x70 + r * 4) for r in range(6)]
        self.slots = []
        for n in range(3):
            so = 0xC7 + n * 0x20
            if raw[so] == 0 or raw[so + 1] == 0:
                continue
            self.slots.append(AbilitySlot(
                eff=raw[so + 1],
                mag=cstr(raw, so + 2, 0x0F),
                trig=raw[so + 0x11],
                dur=raw[so + 0x12],
                dur_arg=cstr(raw, so + 0x13, 2),
                cond=cstr(raw, so + 0x16, 4),
                tgt=cstr(raw, so + 0x1A, 4),
            ))

    def stat(self, which):
        """Unpack a packed stat: mode*1000 + value (Block 67), exactly as the game does at load."""
        v = {'hp': self.hp_packed, 'ap': self.ap_packed,
             'tp': self.tp_packed, 'mv': self.mv_packed}[which]
        return unpack_stat(v)


def unpack_stat(packed):
    """The game's stat unpack (the function at 8023D884, decoded 2026-10-01 from its code; the
    Hero card logs exposed the old `(v // 1000, v % 1000)` reading): packed = mode*1000 + value.
      value 999  -> the stat is VARIABLE (an ability supplies it): value 0, and the mode becomes
                    1 -> 5, 2 -> 6, 3 -> 7, 4 -> 8 (mode 0 stays 0);
      mode 0     -> value 0;   modes 1, 2, 4 -> value;   mode 3 -> MINUS value;
      modes >= 5 in the file (none on the disc) -> the value byte is left alone (0).
    Returns (mode, value) as stored in the record's two unpack bytes."""
    if packed >= 0x8000:
        packed -= 0x10000
    mode = int(packed / 1000)                   # divw truncates toward zero
    value = packed - mode * 1000
    if value == 999:
        return ({1: 5, 2: 6, 3: 7, 4: 8}.get(mode, mode), 0)
    if mode == 0:
        return (0, 0)
    if mode == 3:
        return (3, -value)
    if mode in (1, 2, 4):
        return (mode, value)
    return (mode, 0)


class AbilitySlot:
    """One 0x20-byte ability slot (record+0xC7 + n*0x20). All fields are parsed
    from real bytes; `tgt` is 'pNN', `cond` is e.g. 'n00', `dur` is a mode letter."""
    __slots__ = ('eff', 'mag', 'trig', 'dur', 'dur_arg', 'cond', 'tgt')

    def __init__(self, eff, mag, trig, dur, dur_arg, cond, tgt):
        self.eff, self.mag, self.trig = eff, mag, trig
        self.dur, self.dur_arg, self.cond, self.tgt = dur, dur_arg, cond, tgt

    @property
    def target_mode(self):
        s = self.tgt
        if not s or s[0] not in ('p', 'P'):
            return 0
        try:
            return int(s[1:])
        except ValueError:
            return 0


def load_records():
    """Load the card DB as {id: Record}. Shared by the harness and the battle
    driver so both see identical records."""
    raw = carddb.load(False)
    recs = {}
    for i in range(carddb.N):
        o = i * carddb.STRIDE
        if o + carddb.STRIDE > len(raw):
            break
        r = Record(raw[o:o + carddb.STRIDE])
        recs[r.id] = r
    return recs


def u16(b, o):
    return (b[o] << 8) | b[o + 1]


def u32(b, o):
    return (b[o] << 24) | (b[o + 1] << 16) | (b[o + 2] << 8) | b[o + 3]


def cstr(b, o, n):
    end = b.find(0, o)
    if end < 0 or end > o + n:
        end = o + n
    return b[o:end].decode('latin-1', 'replace')


def _cbytes(b, o, n):
    end = b.find(0, o)
    if end < 0 or end > o + n:
        end = o + n
    return b[o:end]


def _sjis(raw):
    try:
        return raw.decode('shift_jis', 'replace').strip()
    except Exception:
        return raw.decode('latin-1', 'replace').strip()


# ---------------------------------------------------------------------------
# 1. MAGNITUDE expressions
# ---------------------------------------------------------------------------

def eval_magnitude(expr, varfn):
    """Evaluate an ability-slot magnitude expression.

    `varfn(token)->int` supplies a variable's value (default 0). Returns
    (value, dice_dependent). Implements PSO3_CardAbility_ParseMagnitude exactly:
    a single left-to-right accumulator with a one-token operator delay.
    """
    toks = _mag_tokens(expr)
    acc = 0          # uVar3 (the running accumulator)
    cur = 0          # uVar4 (value of the token being read)
    op = 0           # iVar2 (pending operator)
    dice = False
    for kind, val in toks:
        if kind == 'num':
            cur = val
        elif kind == 'var':
            idx = val
            if idx in DICE_INDICES:
                dice = True
            cur = varfn(MAG_TOKENS[idx]) if 0 <= idx < len(MAG_TOKENS) else 0
        else:  # operator: fold (acc OP cur), then start a new one
            cur = _apply(acc, cur, op)
            acc = cur
            op = val
            cur = 0
    return _apply(acc, cur, op), dice


def _apply(acc, cur, op):
    if op == 3:
        return _i32(acc - cur)
    if op == 4:
        return _i32(acc + cur)
    if op == 5:                                   # '/'
        if cur == 0:
            return 0
        return int(math.floor(f32(f32(acc) / f32(cur)) + 0.5))
    if op == 6:                                   # '//'
        if cur == 0:
            return 0
        return int(math.floor(f32(f32(acc) / f32(cur))))
    if op == 7:
        return _i32(acc * cur)
    return cur


def _i32(x):
    x &= 0xFFFFFFFF
    return x - 0x100000000 if x & 0x80000000 else x


def _mag_tokens(expr):
    """Tokenizer mirroring PSO3_MagnitudeExpr_NextToken: returns (kind, value)
    with kind in {'num','var','op'}. Unknown identifiers are IGNORED (type 0)."""
    out = []
    i, n = 0, len(expr)
    while i < n:
        c = expr[i]
        if c == '+' :
            out.append(('op', 4)); i += 1
        elif c == '-':
            out.append(('op', 3)); i += 1
        elif c == '*':
            out.append(('op', 7)); i += 1
        elif c == '/':
            if i + 1 < n and expr[i + 1] == '/':
                out.append(('op', 6)); i += 2
            else:
                out.append(('op', 5)); i += 1
        elif c == ' ':
            i += 1
        elif c.isdigit():
            j = i
            while j < n and expr[j].isdigit():
                j += 1
            out.append(('num', int(expr[i:j])))
            i = j
        elif 'a' <= c <= 'z':
            j = i
            while j < n and 'a' <= expr[j] <= 'z':
                j += 1
            word = expr[i:j]
            if word in MAG_INDEX:
                out.append(('var', MAG_INDEX[word]))   # known -> variable
            # unknown word -> type 0 (skip) exactly as the engine does
            i = j
        else:
            i += 1
    return out


# ---------------------------------------------------------------------------
# 2. CONDITION DSL
# ---------------------------------------------------------------------------

class CondCtx:
    """Everything PSO3_CardCond_Evaluate reads. Field names map to the decompile:
    subject = the card the ability acts on (param_3), source = the ability's
    provider (param_6 handle), other = a second handle (param_7),
    plan = a descriptor with .handle/.targets/.slots, dice = value (+ consulted),
    arg = param_8, mode = param_9, suppressed = the 0x1b-silence pre-check."""
    def __init__(self, battle, subject=None, source=None, other=None, plan=None,
                 dice=0, arg=0, mode=0, suppressed=False):
        self.battle = battle
        self.subject = subject
        self.source = source
        self.other = other
        self.plan = plan
        self.dice = dice
        self.dice_consulted = False
        self.arg = arg
        self.mode = mode
        self.suppressed = suppressed


def eval_condition(cond, cx):
    """Evaluate an ability-slot condition string. Returns bool. Faithful port of
    PSO3_CardCond_Evaluate (0x80248968)."""
    if not cond:
        return False
    op = cond[0]
    subj = cx.subject
    if op == 'C':                                   # retarget to source/other, then 'c'
        tgt = cx.source or cx.other
        if tgt is None:
            return False
        subj = tgt
        op = 'c'
    if op == 'c':
        if len(cond) < 3:
            return False
        d1 = ord(cond[1]) - 0x30
        d2 = ord(cond[2]) - 0x30
        if not (0 <= d1 <= 9 and 0 <= d2 <= 9):
            return False
        if subj is None:
            return False
        p = cx.battle.player_of(subj)
        if p is None:
            return False
        for card in p.board:
            if card is None:
                continue
            rec = card.record
            for s in rec.slots:
                if s.cond and s.cond[0] in 'cC':
                    d = s.cond[1:2]
                    if d.isdigit() and int(d) == d2:
                        return True
        return False
    if op == 'b':
        if cx.plan is None:
            return False
        card = cx.battle.card_of(cx.plan.handle)
        if card is None:
            return False
        return card.power <= _dec(cond[1:])
    if op == 'd':
        if cx.battle.dice_ctx_missing or cx.suppressed:
            return False
        if len(cond) < 3:
            return False
        lo = ord(cond[1]) - 0x30
        hi = ord(cond[2]) - 0x30
        if not (0 <= lo <= 9 and 0 <= hi <= 9):
            return False
        if hi < lo:
            lo, hi = hi, lo
        cx.dice_consulted = True
        return lo <= cx.dice <= hi
    if op == 'h':
        if subj is None:
            return False
        return _dec(cond[1:]) <= subj.cur_hp
    if op == 'i':
        if subj is None:
            return False
        return subj.cur_hp <= _dec(cond[1:])
    if op == 'm':
        if cx.plan is None:
            return False
        card = cx.battle.card_of(cx.plan.handle)
        if card is None:
            return False
        return _dec(cond[1:]) <= card.power
    if op == 'n':
        return _cond_n(_dec(cond[1:]), cx)
    if op == 'o':
        if subj is None:
            return False
        n = _dec(cond[1:])
        if n // 10 == 1:
            tgt = cx.source or cx.other
            if tgt is not None:
                subj = tgt
        if n % 10 == 0:
            return subj.find_status(0x78, source=cx.source) is not None
        return subj.find_status(0x78, source=cx.source, extra=(n % 10)) is not None
    if op == 'r':
        if cx.suppressed:
            return False
        return cx.arg < _dec(cond[1:])
    if op == 's':
        if subj is None:
            return False
        if len(cond) < 3:
            return False
        lo = ord(cond[1]) - 0x30
        hi = ord(cond[2]) - 0x30
        return lo <= subj.record.cost <= hi
    if op == 't':
        n = _dec(cond[1:])
        card = cx.source
        if card is None:
            return False
        turns = card.turn_counter
        if cx.mode == 4:
            m = turns & ~1
            d = n & ~1
            return turns > 0 and d != 0 and m % d == 0
        return turns > 0 and turns % (n + 1) == 0
    return False


def _cond_n(n, cx):
    subj = cx.subject
    if n == 0:
        return True
    if n == 1:
        return subj is None or subj.record.type == 0
    if n == 2:
        if cx.plan is None:
            return False
        for h in cx.plan.targets:
            c = cx.battle.card_of(h)
            if c is not None and (c.flags & 2):
                return True
        return False
    if n == 3:
        if cx.plan is None:
            return False
        for sid in cx.plan.slots:
            if sid != -1:
                rec = cx.battle.record_of_id(sid)
                if rec is not None and rec.species in (0x20, 0x24, 0x21):
                    return True
        return False
    if n == 4:
        return subj is not None and subj.flag_test(0x1e000)
    if n == 5:
        return subj is not None and subj.flag_test(0x1e00)
    if 6 <= n <= 0xc:
        species = {6: 10, 7: 11, 8: 12, 9: 13, 10: 0x18, 11: 0x19, 12: 0x1a}[n]
        return subj is not None and subj.record.species == species
    if n == 0xd:
        if subj is None:
            return False
        if subj.record.species in (0x15, 0x17):
            return True
        return subj.find_status(0x43) is not None
    if n == 0xe:
        return subj is not None and subj.record.type in (0, 1)
    if n == 0xf:
        return subj is not None and subj.combo_depth == 0 and subj.defence_count == 0
    if n == 0x10:
        return subj is not None and subj.pass_through
    if n == 0x11:
        if subj is None or cx.other is None:
            return False
        return cx.other.cur_ap == subj.cur_ap
    if n == 0x12:
        if cx.plan is None:
            return False
        for h in cx.plan.targets:
            c = cx.battle.card_of(h)
            if c is not None and c.record.type in (0, 1):
                return True
        return False
    if n == 0x13:
        return subj is not None and subj.find_status(0x0b) is not None
    if n == 0x14:
        return subj is not None and subj.find_status(0x1c) is not None
    if n in (0x15, 0x16):
        p = cx.battle.player_of(cx.other)
        if p is None:
            return False
        return subj is not None and subj.flag_test(cx.battle.player_mask(n, p.index))
    return False


def _dec(s):
    if not s:
        return 0
    i, n = 0, len(s)
    while i < n and s[i].isdigit():
        i += 1
    return int(s[:i]) if i else 0


# ---------------------------------------------------------------------------
# 3. battle model
# ---------------------------------------------------------------------------

class LiveCard:
    """A live card: the parts of the 0x100-byte object the rules read."""
    __slots__ = ('battle', 'record', 'owner', 'slot', 'cur_hp', 'max_hp',
                 'cur_ap', 'cur_tp', 'x', 'y', 'facing', 'flags', 'status',
                 'turn_counter', 'power', 'combo_depth', 'defence_count',
                 'last_damage', 'pass_through', 'instance_id', 'linked',
                 'attack_mode', 'multiplier', 'ap_total', 'tp_total',
                 'ap_bonus', 'tp_bonus', 'hit_count', 'owner_flag',
                 'incoming_power', 'defence_value', 'defence_bonus',
                 'guard_flags', 'atk_flags', 'targets')

    def __init__(self, battle, record, owner, slot, hp=None, ap=None, tp=None,
                 x=0, y=0, facing=0):
        self.battle = battle
        self.record = record
        self.owner = owner
        self.slot = slot                       # 0 = SC, 1..8 = board
        self.instance_id = (owner << 8) | slot
        self.max_hp = hp if hp is not None else (record.stat('hp')[1] or 1)
        self.cur_hp = self.max_hp
        self.cur_ap = ap if ap is not None else record.stat('ap')[1]
        self.cur_tp = tp if tp is not None else record.stat('tp')[1]
        self.x, self.y, self.facing = x, y, facing
        self.flags = 0                         # +0x50
        self.status = []                       # list of StatusSlot
        self.turn_counter = 1                  # +0x1ec
        self.power = 0                         # +0x5f (computed attack power)
        self.combo_depth = 0                   # +0x74
        self.defence_count = 0                 # +0x15f
        self.last_damage = 0                   # +0x1f2
        self.pass_through = False
        # attack-power scratch (PSO3_Card_ComputeAttackPower)
        self.linked = []                       # +0x64 combo/attached cards
        self.attack_mode = 0                   # +0x75: 0 none, 1 physical, 2 technique
        self.multiplier = 1                    # +0x79
        self.ap_total = 0                      # +0x5c
        self.tp_total = 0                      # +0x5d
        self.ap_bonus = 0                      # +0x5e
        self.tp_bonus = 0                      # +0x7b
        self.hit_count = 1                     # +0x78
        self.owner_flag = 0                    # +0x38 (items: has an owning SC)
        self.incoming_power = 0                # +0x163 (damage-in channel)
        self.defence_value = 0                 # +0x161
        self.defence_bonus = 0                 # +0x162
        self.guard_flags = 0                   # +0x15C bit array (the word PSO3_BitSet_Test reads: +0x164)
        self.atk_flags = 0                     # +0x80 attack-record flags: 0x10/0x20 freeze AP/TP, 0x100 +5
        self.targets = []                      # +0x84 declared targets (LiveCards)

    def find_status(self, code, source=None, extra=None):
        for s in self.status:
            if s.eff == code or code == 0x78:
                if source is not None and s.src_card != source.instance_id:
                    continue
                if extra is not None and s.extra != extra:
                    continue
                return s
        return None

    def flag_test(self, mask):
        return (self.flags & mask) != 0


class StatusSlot:
    __slots__ = ('eff', 'dur', 'mode_val', 'mag', 'src_slot', 'src_card',
                 'related', 'extra', 'priority', 'rank', 'flags', 'mag_applied')

    def __init__(self, eff, dur=1, mag=0, src_card=0xFFFF, extra=0, rank=10):
        self.eff, self.dur, self.mag = eff, dur, mag
        self.src_slot, self.src_card, self.related = 0, src_card, 0
        self.extra, self.priority, self.rank = extra, 10, rank
        self.flags = 0                         # +0x04 (bit1 = delta recorded)
        self.mag_applied = 0                   # +0x0d (clamped mag1)


class Plan:
    """The ability's plan descriptor (param_5): a referenced card handle and its
    declared targets / subject slots. Mirrors the fields the engine reads
    (+0x04/+0x62 handle, +0x08 target list, +0x50 slot array)."""
    __slots__ = ('handle', 'targets', 'slots')

    def __init__(self, handle=0xFFFF, targets=None, slots=None):
        self.handle = handle
        self.targets = targets or []
        self.slots = slots if slots is not None else [-1] * 8


class PlayerSession:
    __slots__ = ('index', 'team', 'sc', 'board', 'valid', 'assist_code',
                 'assist_codes', 'pool1', 'pool2', 'hand', 'deck')

    def __init__(self, index, team, valid=True):
        self.index, self.team, self.valid = index, team, valid
        self.sc = None
        self.board = [None] * 8                # session slot i = board card i
        self.assist_code = 0
        self.assist_codes = []                 # active assist effect codes
        self.pool1 = 0                         # DEF points (+0x4E)
        self.pool2 = 0                         # ATK points (+0x4C)
        self.hand = []                         # hand card ids
        self.deck = []                         # remaining draw pile (ids)


ASSIST_SCOPE_SELF = 3        # record[+0x8c] = 3 -> the owner only
ASSIST_SCOPE_TEAM = 4        # 4 -> the owner's team
ASSIST_SCOPE_ALL = 5         # 5 -> every player
ASSIST_SUPPRESS_CODES = (9, 10)   # 9 Resistance / 0x0A Independent


class AssistCard:
    """One equipped assist card as the assist manager sees it.

    code     = the effect code (g_AssistCodeTable lookup, `PSO3_AssistCodeForCard`
               0x802691FC)
    scope    = record[+0x8c] (3 self / 4 team / 5 all)
    priority = the s16 at the live assist entry +0x4a, the sort key used when the
               manager builds the ordered effect-code list
    disabled = the entry's installer object (+0x74) carried record[+0x4f] >= 1
    """
    __slots__ = ('code', 'scope', 'priority', 'disabled')

    def __init__(self, code, scope, priority=0, disabled=False):
        self.code, self.scope, self.priority = code, scope, priority
        self.disabled = disabled


class AssistList:
    """Faithful port of the battle assist manager.

    Engine functions: `PSO3_AssistMgr_RefreshCodes` 0x802696F4,
    `PSO3_AssistList_Rebuild` 0x802695A4, `PSO3_AssistList_Update` 0x802694B8,
    `PSO3_Player_IsAssistImmune` 0x80269288, `PSO3_AssistList_BuildEffectCodes`
    0x80269354 and `PSO3_AssistList_GetEffectCodeAt` 0x8026925C.

    One manager per battle with one slot per player (4). `entries[i]` is player
    i's equipped assist (or None). `rebuild(player_index)` returns that player's
    in-scope effect codes in activation order; `update(team)` is the team-scoped
    variant (scope 4/5 only, no self-scope). Codes 9 (Resistance) and 10
    (Independent) suppress the WHOLE list - it vanishes rather than being
    filtered - so consumers that loop the contributing count read zeros.
    """
    __slots__ = ('battle', 'entries', 'contributing', 'codes', 'records')

    def __init__(self, battle=None):
        self.battle = battle
        self.entries = [None] * 4
        self.contributing = []      # mgr[+0x40]: contributing slot indices
        self.codes = []             # mgr[+0x50]: effect codes in order
        self.records = []           # mgr[+0x60]: the entries in order

    def set(self, player_index, code, scope, priority=0, disabled=False):
        self.entries[player_index] = (None if not code else
                                      AssistCard(code, scope, priority, disabled))

    def clear(self):
        self.entries = [None] * 4
        self.contributing = []
        self.codes = []
        self.records = []

    def _included_by_player(self, owner, player_index):
        e = self.entries[owner]
        if e is None or e.disabled:
            return False
        if e.scope == ASSIST_SCOPE_TEAM:
            base = self.battle.players[player_index]
            return base.valid and self.battle.players[owner].team == base.team
        if e.scope == ASSIST_SCOPE_SELF:
            return owner == player_index
        if e.scope == ASSIST_SCOPE_ALL:
            return True
        return False

    def _included_by_team(self, owner, team):
        e = self.entries[owner]
        if e is None or e.disabled:
            return False
        if e.scope == ASSIST_SCOPE_TEAM:
            return self.battle.players[owner].team == team
        if e.scope == ASSIST_SCOPE_ALL:
            return True
        return False

    def _build(self, slots):
        # slots = [(owner, AssistCard)] already filtered by scope
        self.contributing = [o for o, _ in slots]
        if any(e.code in ASSIST_SUPPRESS_CODES for _, e in slots):
            self.codes = []
            self.records = []
            return []
        items = sorted(slots, key=lambda oe: oe[1].priority)   # ascending, stable
        self.codes = [e.code for _, e in items]
        self.records = [e for _, e in items]
        return list(self.codes)

    def rebuild(self, player_index):
        slots = [(o, self.entries[o]) for o in range(4)
                 if self._included_by_player(o, player_index)]
        return self._build(slots)

    def update(self, team):
        slots = [(o, self.entries[o]) for o in range(4)
                 if self._included_by_team(o, team)]
        return self._build(slots)

    def immune(self, player_index):
        """PSO3_Player_IsAssistImmune: an in-scope code in 9..10 suppresses all."""
        for o in range(4):
            if not self._included_by_player(o, player_index):
                continue
            if self.entries[o].code in ASSIST_SUPPRESS_CODES:
                return True
        return False

    def effect_code_at(self, i):
        return self.codes[i] if 0 <= i < len(self.codes) else 0


class Battle:
    """Minimal battle state the target resolver and conditions need."""
    def __init__(self, width=16, height=16, tiles=None):
        self.width, self.height = width, height
        self.tiles = tiles                     # optional callable x,y -> square type
        self.players = [PlayerSession(i, i // 2, True) for i in range(4)]
        self.assist_list = AssistList(self)
        self._records = {}
        self.dice_ctx_missing = False
        self.team_loss_count = {0: 0, 1: 0}    # ctx[0x1B80 + team*4] (attrition)
        self.team_shield = {0: 0, 1: 0}        # ctx[0x1B68 + team*4] (shield pool)
        self.stats = {'damage': [0, 0], 'kills': [0, 0], 'sc_lost': [0, 0]}

    def assist_codes_of(self, index):
        """A player's effective assist effect codes (`AssistList_Rebuild`). An
        explicit `assist_codes` list on the session overrides the modelled
        manager (used by the tests/demo)."""
        p = self.players[index]
        if p.assist_codes:
            return list(p.assist_codes)
        return self.assist_list.rebuild(index)

    def assists_for(self, card):
        """The active assist effect codes for the card's owner (the engine
        rebuilds the list per player through the assist manager)."""
        return self.assist_codes_of(card.owner)

    # --- lookups -----------------------------------------------------------
    def card_by_handle(self, handle):
        if handle is None or handle == 0xFFFF or handle == -1:
            return None
        p = (handle >> 8) & 0xFF
        s = handle & 0xFF
        if p >= 4:
            return None
        pl = self.players[p]
        if s == 0:
            return pl.sc
        if 1 <= s <= 8:
            return pl.board[s - 1]
        return None

    card_of = card_by_handle

    def player_of(self, card):
        return self.players[card.owner] if card is not None else None

    def player_of_handle(self, handle):
        if handle is None or handle in (0xFFFF, -1):
            return None
        p = (handle >> 8) & 0xFF
        return self.players[p] if p < 4 and self.players[p].valid else None

    def record_of_id(self, cid):
        return self._records.get(cid)

    def record_of_handle(self, handle):
        c = self.card_of(handle)
        return c.record if c else None

    def load_records(self, records_by_id):
        self._records = records_by_id

    def player_mask(self, which, index):
        # DAT_8047B314 / DAT_8047B324 per-player masks (opaque; modelled as bits).
        return 1 << (index + (0 if which == 0x15 else 4))

    def side_of(self, card):
        return self.players[card.owner].team

    # --- range machinery ---------------------------------------------------
    def _range_pattern_raw(self, owner, range_id):
        """Resolve which card's `record+0x70` range pattern applies, per
        PSO3_Range_ResolveRangeId (0x8024376C) + PSO3_Card_ResolveRangeSource
        (0x80276C9C): the range id selects a card id; -2 (Heavy Fog, assist
        0x1d) hides the range; assist 0x2e (Simple) forces the card's own."""
        acodes = self.assist_codes_of(owner.owner)
        if 0x1d in acodes:
            return None
        if range_id == -2:
            return None
        src = owner.record
        if range_id not in (None, -1):
            r = self.record_of_id(range_id)
            if r is not None:
                src = r
        if 0x2e in acodes:
            src = owner.record
        return src.raw

    def build_range_mask(self, owner, range_id, centre=None):
        """9x9 in-range mask from the resolved range card's pattern, rotated by
        facing and clipped by the caller, per pso_ep3_board.md section 4.
        `range_id` is a card id (e.g. 0xd9 Gifoie, 0x9c Cross Slay, 0xed Earth
        Quake) or -2 for a hidden range. If the record's range selector (bits
        8-11 of +0x80) is non-zero, the pattern is the selected template from
        RANGE_TEMPLATES (the loader expands it over the inline grid); else the
        inline 6 x 5 nibble grid is used as-is."""
        rec = self._range_pattern_raw(owner, range_id)
        if not rec:
            return set()
        sel = (u32(rec, 0x80) >> 8) & 0xF
        rows = list(RANGE_TEMPLATES[sel - 1]) if 1 <= sel <= len(RANGE_TEMPLATES) \
            else [u32(rec, 0x70 + r * 4) for r in range(6)]
        if rows[0] == 0xFFFFF:
            return None                        # None = whole board
        cells = set()
        for r in range(6):
            for c in range(5):
                if (rows[r] >> ((4 - c) * 4)) & 0xF:
                    # pattern is 4 rows ahead / 1 behind, 2 cols each side
                    dx = c - 2
                    dy = 4 - r
                    dx, dy = _rotate(dx, dy, owner.facing)
                    cells.add((owner.x + dx, owner.y + dy))
        cx, cy = (centre or (owner.x, owner.y))
        return {(x - cx + 4, y - cy + 4) for (x, y) in cells}

    def cards_in_range(self, session, mask, centre, owner, side=-1):
        """Board cards of `session` whose square is inside the mask (side filter
        -1 = any). Mirrors Board_QueryCardsInRange / CollectPlayerCardsInRange."""
        if mask is None:
            return list(self._session_cards(session))
        out = []
        for card in self._session_cards(session):
            if side != -1 and self.side_of(card) != side:
                continue
            mx = card.x - centre[0] + 4
            my = card.y - centre[1] + 4
            if (mx, my) in mask:
                out.append(card)
        return out

    @staticmethod
    def _session_cards(session):
        out = []
        for c in session.board:
            if c is not None:
                out.append(c)
        return out

    # --- resolved target helpers (exact ports of the Select* functions) ----
    def select_by_species(self, species, side=-1, skip_destroyed=False):
        out = []
        for p in self.players:
            if not p.valid:
                continue
            sc = p.sc
            if sc is not None and (not skip_destroyed or not (sc.flags & 2)) \
                    and sc.record.species == species and (side == -1 or p.team == side):
                out.append(sc)
            for c in p.board:
                if c is not None and (not skip_destroyed or not (c.flags & 2)) \
                        and c.record.species == species and (side == -1 or p.team == side):
                    out.append(c)
        return out

    def select_scs_by_species(self, species):
        out = []
        for p in self.players:
            if p.valid and p.sc is not None and p.sc.record.species == species:
                out.append(p.sc)
        return out

    def select_by_hp_range(self, lo, hi):
        out = []
        for p in self.players:
            if not p.valid:
                continue
            if p.sc is not None and lo <= p.sc.cur_hp <= hi:
                out.append(p.sc)
            for c in p.board:
                if c is not None and lo <= c.cur_hp <= hi:
                    out.append(c)
        return out

    def select_by_cost_range(self, lo, hi):
        out = []
        for p in self.players:
            if not p.valid:
                continue
            for c in p.board:
                if c is not None and lo <= c.record.cost <= hi:
                    out.append(c)
        return out

    def select_by_status_effect(self, code, exclude, assist_code, exclude_assist):
        out = []
        for p in self.players:
            if not p.valid:
                continue
            for c in list(p.board) + ([p.sc] if p.sc else []):
                if c is None:
                    continue
                has = any(s.eff == code or code == -1 for s in c.status)
                has_ex = exclude and any(s.eff == exclude for s in c.status)
                eff = self.assist_codes_of(p.index)
                if exclude_assist and (assist_code == 0x4c or assist_code in eff):
                    has = True
                if exclude_assist and exclude_assist in eff:
                    has_ex = True
                if has and not has_ex:
                    out.append(c)
        return out

    def select_team_cards(self, player_index, same_team):
        base = self.players[player_index] if player_index < 4 else None
        if base is None or not base.valid:
            return []
        out = []
        for p in self.players:
            if not p.valid:
                continue
            if (p.team == base.team) == bool(same_team):
                if p.sc is not None:
                    out.append(p.sc)
                out.extend(c for c in p.board if c is not None)
        return out

    def select_allied_creatures(self, player_index):
        base = self.players[player_index] if player_index < 4 else None
        if base is None or not base.valid:
            return []
        out = []
        for p in self.players:
            if p.valid and p.team == base.team:
                out.extend(c for c in p.board if c is not None)
        return out

    def select_all_board_cards(self):
        out = []
        for p in self.players:
            if p.valid:
                out.extend(c for c in p.board if c is not None)
        return out

    def select_wounded_cards(self, margin):
        out = []
        for p in self.players:
            if not p.valid:
                continue
            for c in p.board:
                if c is not None and margin + c.cur_hp <= c.max_hp:
                    out.append(c)
            if p.sc is not None and margin + p.sc.cur_hp <= p.sc.max_hp:
                out.append(p.sc)
        return out

    def select_damaged_this_attack(self):
        out, total, count = [], 0, 0
        for p in self.players:
            if not p.valid:
                continue
            for c in ([p.sc] if p.sc else []) + list(p.board):
                if c is not None and c.last_damage > 0:
                    out.append(c)
                    total += c.last_damage
                    count += 1
        return out, total, count

    def select_pass_through(self, want):
        out = []
        for p in self.players:
            if not p.valid:
                continue
            for c in p.board:
                if c is not None and bool(c.pass_through) == want:
                    out.append(c)
            if p.sc is not None and bool(p.sc.pass_through) == want:
                out.append(p.sc)
        return out

    def select_player_sc(self, player_index):
        p = self.players[player_index] if 0 <= player_index < 4 else None
        return [p.sc] if (p is not None and p.valid and p.sc is not None) else []

    def select_target_plus_owner_sc(self, plan):
        card = self.card_of(plan.handle)
        if card is None:
            return []
        t = card.record.type
        if t == 2:                             # item -> own SC first, then the item
            p = self.players[card.owner]
            return ([p.sc] if p.sc is not None else []) + [card]
        if 0 <= t <= 3:
            return [card]
        return []

    def select_target_if_action_or_assist(self, plan):
        card = self.card_of(plan.handle)
        if card is None:
            return []
        return [card] if card.record.type in (2, 3) else []

    def filter_targets_post_pass(self, targets, subject, centre, plan_card):
        if subject is None:
            return targets
        mask = self.build_range_mask(subject, 0xED, centre)
        in_range = {c.instance_id for c in self.cards_in_range(
            self.players[subject.owner], mask, centre, subject)}
        return [t for t in targets if t.instance_id in in_range]


# rotate a pattern-relative offset by facing (0/1/2/3 = 90-degree steps)
def _rotate(dx, dy, facing):
    for _ in range(facing & 3):
        dx, dy = -dy, dx
    return dx, dy


# ---------------------------------------------------------------------------
# 4. TARGET resolver - PSO3_CardAbility_ResolveTargets (0x8024B608)
# ---------------------------------------------------------------------------

def resolve_targets(battle, source, subject_handle, target_handle, plan, mode,
                    filter_flag=False):
    """Resolve an ability's target list. Returns a list of LiveCard.
    Direct port of the 50-entry switch; `filter_flag` runs the per-target
    condition filter (EvalConditionByHandles) as the engine does."""
    out = []
    handleA = source.instance_id if source is not None else 0xFFFF
    plan_card = battle.card_of(plan.handle)
    player_index = (handleA >> 8) & 0xFF if handleA != 0xFFFF else 0xFF
    subject = source if source is not None else battle.card_of(subject_handle)
    pose = (subject.x, subject.y) if subject is not None else (0, 0)

    if mode in (1, 5):
        c = battle.card_of(subject_handle)
        if c:
            out.append(c)
    elif mode == 2:
        if plan.handle == 0xFFFF:
            for h in plan.targets:
                c = battle.card_of(h)
                if c:
                    out.append(c)
        else:
            if plan_card is not None:
                out.append(plan_card)
    elif mode == 3:
        if subject is not None:
            rng = subject.record.id
            out = _range_query(battle, subject, rng, pose, side=None, kinds=None)
    elif mode == 4:
        # append the plan's slot list from the position of handleA onward
        h = handleA
        started = False
        for sid in plan.slots:
            if sid == -1:
                break
            if not started:
                if sid == h:
                    started = True
                else:
                    continue
            c = battle.card_of(sid)
            if c:
                out.append(c)
    elif mode == 6:
        out = battle.select_target_plus_owner_sc(plan)
    elif mode == 7:
        out = battle.select_target_if_action_or_assist(plan)
    elif mode in (8, 0x12):
        out = battle.select_player_sc(player_index)
    elif mode == 9:
        if subject is not None:
            out = _range_query(battle, subject, subject.record.id, pose,
                               side=battle.side_of(subject), kinds=None)
    elif mode == 10:
        out = battle.select_team_cards(player_index, True)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0xB:
        out = battle.select_allied_creatures(player_index)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0xC:
        out = battle.select_pass_through(False)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0xD:
        out = battle.select_by_status_effect(0x1c, 0, 0, 0)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0xE:
        out = battle.select_by_hp_range(-1000, 3)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0xF:
        out = battle.select_all_board_cards()
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x10:
        out = battle.select_by_hp_range(8, 1000)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x11:
        if source is not None:
            out.append(source)
    elif mode in (0x13, 0x14, 0x15):
        out = battle.select_scs_by_species({0x13: 0, 0x14: 1, 0x15: 2}[mode])
    elif mode == 0x16:
        if subject is not None:
            out = _range_query(battle, subject, 0xD9, pose,
                               side=battle.side_of(subject), kinds=None,
                               exclude_type=2, exclude_card=subject)
            if subject is not None:
                out.append(subject)
    elif mode == 0x17:
        if subject is not None:
            out = _range_query(battle, subject, 0xD9, pose, side=None,
                               kinds=None, exclude_type=2)
    elif mode == 0x18:
        out = battle.select_by_status_effect(0xB, 0, 0, 0)
    elif mode == 0x19:
        out = battle.select_pass_through(True)
    elif mode == 0x1A:
        out = battle.select_wounded_cards(1)
    elif 0x1B <= mode <= 0x21:
        out = battle.select_by_species({0x1B: 10, 0x1C: 0xB, 0x1D: 0xC,
                                        0x1E: 0xD, 0x1F: 0x18, 0x20: 0x19,
                                        0x21: 0x1A}[mode])
    elif mode == 0x22:
        out = _declared_or_plan(battle, plan)
        out = [c for c in out if c.record.type not in (0, 1)]
    elif mode == 0x23:
        out = _range_query(battle, subject, 0xD9, pose, side=None, kinds=None)
        out = _dedupe_sc_per_owner(out)
    elif mode == 0x24:
        out = _declared_or_plan(battle, plan)
        out = [c for c in out if c.record.type in (0, 1)]
    elif mode == 0x25:
        out = battle.select_team_cards(player_index, False)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x26:
        if subject is not None:
            out = _range_query(battle, subject, 0xD9, pose,
                               side=battle.side_of(subject), kinds=None,
                               exclude_type=2, exclude_card=subject)
    elif mode == 0x27:
        out = battle.select_by_cost_range(4, 99)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x28:
        out = battle.select_by_cost_range(0, 3)
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x29:
        out = _range_query(battle, subject, 0xD9, pose, side=None, kinds=(3, 2),
                           exclude_card=subject)
        if subject is not None:
            p = battle.players[subject.owner]
            for c in p.board:
                if c is not None and c.record.type == 2 and c not in out:
                    out.append(c)
    elif mode == 0x2A:
        out = _declared_or_plan(battle, plan)
        for c in list(out):
            if c.record.type == 2:
                sc = battle.players[c.owner].sc
                if sc is not None:
                    out.append(sc)
    elif mode == 0x2B:
        if plan is not None:
            for h in plan.targets:
                c = battle.card_of(h)
                if c is not None and c.record.type not in (0, 1) and (c.flags & 2):
                    sc = battle.players[c.owner].sc
                    if sc is not None:
                        out.append(sc)
    elif mode == 0x2C:
        if subject is not None:
            p = battle.players[subject.owner]
            out = [c for c in p.board if c is not None]
            out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x2D:
        out, _, _ = battle.select_damaged_this_attack()
        out = battle.filter_targets_post_pass(out, subject, pose, plan_card)
    elif mode == 0x2E:
        if subject is not None:
            out = _range_query(battle, subject, 0x9C, pose, side=None,
                               kinds=None, exclude_type=2)
    elif mode == 0x2F:
        h = plan.handle
        pi = (h >> 8) & 0xFF if h not in (0xFFFF, -1) else 0xFF
        out = battle.select_player_sc(pi) if pi != 0xFF else []
    elif mode == 0x30:
        out = _range_query(battle, subject, 0xD9, pose, side=None, kinds=None) \
            if subject is not None else []
        out = _dedupe_sc_per_owner(out)
        c = battle.card_of(target_handle)
        if c is not None:
            out.append(c)
    elif mode == 0x31:
        if subject is not None:
            out = _range_query(battle, subject, 0xD9, pose,
                               side=battle.side_of(subject), kinds=(3, 2),
                               exclude_card=subject)
            p = battle.players[subject.owner]
            for c in p.board:
                if c is not None and c.record.type == 2 and c not in out:
                    out.append(c)

    if filter_flag:
        kept = []
        for c in out:
            if c is None:
                continue
            cx = CondCtx(battle, subject=c, source=source, plan=plan)
            if eval_condition('n00', cx):
                kept.append(c)
        out = kept
    # de-dup while preserving order (the engine can append duplicates)
    seen, res = set(), []
    for c in out:
        if id(c) not in seen:
            seen.add(id(c))
            res.append(c)
    return res


def _declared_or_plan(battle, plan):
    if plan.handle == 0xFFFF:
        return [c for c in (battle.card_of(h) for h in plan.targets) if c is not None]
    c = battle.card_of(plan.handle)
    return [c] if c else []


def _range_query(battle, subject, range_id, pose, side=None, kinds=None,
                 exclude_type=None, exclude_card=None):
    mask = battle.build_range_mask(subject, range_id, pose)
    cards = battle.cards_in_range(battle.players[subject.owner], mask, pose,
                                  subject, side if side is not None else -1)
    out = []
    for c in cards:
        if exclude_card is not None and c is exclude_card:
            continue
        if exclude_type is not None and c.record.type == exclude_type:
            continue
        if kinds is not None and c.record.type not in kinds:
            continue
        out.append(c)
    return out


def _dedupe_sc_per_owner(out):
    res, owners = [], set()
    for c in out:
        if c.record.type == 0:
            if c.owner in owners:
                continue
            owners.add(c.owner)
        res.append(c)
    return res


# ---------------------------------------------------------------------------
# 4b. damage + interception hooks
# ---------------------------------------------------------------------------

# ASCII status-slot opcodes used by the damage hooks (aliases of the effect code
# byte card[+0xCC+n*0x10]; the ASCII reading is how the engine writes them):
OP_FIXED_TARGET = 0x5F     # '_'  fixed damage vs slot[+0xD6] match
OP_FIXED_EXTRA = 0x60      # '`'  fixed damage vs slot[+0xD2] match
OP_REDIRECT = 0x5D         # ']'  parry / redirect to a random other creature
OP_INTERCEPT_TEAM = 0x43   # 'C'  intercept for an SC/creature on the target's team
OP_INTERCEPT_TARGET = 0x3A # ':'  intercept the declared target
OP_INTERCEPT_PHYS = 0x39   # '9'  intercept the physical-attack case
OP_INTERCEPT_CROWD = 0x3B  # ';'  intercept when the target already has >1 defender
OP_INTERCEPT_NOW = 0x76    # 'v'  immediate intercept
OP_IMMUNE_SMALL = 0x6E     # 'n'  damage <= param -> 0
OP_IMMUNE_BIG = 0x73       # 's'  damage >= param -> 0
OP_HALVE_BIG = 0x72        # 'r'  damage >= param -> halved
OP_ABSORB = 0x3F           # '?'  absorb into the team shield pool

INTERCEPT_OPS = (OP_REDIRECT, OP_INTERCEPT_TEAM, OP_INTERCEPT_TARGET,
                 OP_INTERCEPT_PHYS, OP_INTERCEPT_CROWD, OP_INTERCEPT_NOW)


def all_cards(battle):
    for p in battle.players:
        if not p.valid:
            continue
        if p.sc is not None:
            yield p.sc
        for c in p.board:
            if c is not None:
                yield c


def apply_power_overrides(battle, target, power):
    """PSO3_Combat_ApplyPowerOverrides (0x8024A61C): '_' fixes damage against a
    declared target (slot+0xD6), '`' against slot+0xD2. Modelled with the
    status-slot fields .related (+0xD6), .extra (+0xD2) and .mag (+0xD9)."""
    for c in all_cards(battle):
        for s in c.status:
            if s.eff == OP_FIXED_TARGET and s.related == target.instance_id:
                power = s.mag
            elif s.eff == OP_FIXED_EXTRA and s.extra == target.instance_id:
                power = s.mag
    return power


def resolve_interceptor(battle, attacker, target, die1, die2):
    """PSO3_Combat_ResolveInterceptor (0x80244318). Returns the (LiveCard, slot)
    that intercepts, or (None, None). Selection is dice-driven: the index is
    (die1 + die2) % candidate_count. Aborts entirely if a candidate IS the
    attacker. Reimplements the documented opcode rules."""
    cands = []
    for c in all_cards(battle):
        if c.flags & 3:
            continue
        for s in c.status:
            op = s.eff
            if op not in INTERCEPT_OPS:
                continue
            ok = False
            if op == OP_INTERCEPT_TEAM:
                ok = target.record.type in (0, 3) and \
                    battle.players[c.owner].team == battle.players[target.owner].team
            elif op == OP_INTERCEPT_TARGET:
                ok = s.related == target.instance_id
            elif op == OP_INTERCEPT_PHYS:
                ok = True
            elif op == OP_INTERCEPT_CROWD:
                ok = target.defence_count > 1 and \
                    battle.players[c.owner].team == battle.players[target.owner].team
            elif op in (OP_INTERCEPT_NOW, OP_REDIRECT):
                ok = c is not attacker
            if ok and c is not attacker:
                cands.append((c, s))
    if not cands:
        return None, None
    # any candidate that is the attacker/source aborts the whole interception
    for c, _ in cands:
        if c is attacker:
            return None, None
    return cands[(die1 + die2) % len(cands)]


def apply_damage_modifiers(battle, target, damage):
    """PSO3_Combat_ApplyDamageModifiers (0x8024A940) on the target's slots.
    Opcodes 'n' (immune to small), 's' (immune to big), 'r' (halve big).
    Returns (damage, note)."""
    for s in target.status:
        if s.eff == OP_IMMUNE_SMALL and damage <= s.mag:
            return 0, 'immune-small'
        if s.eff == OP_IMMUNE_BIG and damage >= s.mag:
            return 0, 'immune-big'
        if s.eff == OP_HALVE_BIG and damage >= s.mag:
            damage //= 2
    return damage, None


def compute_damage(power, defense, reduction=0):
    """PSO3_Card_ApplyDamage (0x80237C14): the max() is applied BEFORE the flat
    reduction, so the result can go negative - the engine does not re-clamp.
    This port keeps that quirk."""
    return max(power - defense, 0) - reduction


def apply_one_hit(battle, attacker, target, damage, shield_pools):
    """PSO3_Card_ApplyOneHit (0x8023792C): team shield absorbs first (only while effect
    0x2D is active - pass the pools only then), then the guard bit 0x10 (card+0x15C, set by
    effect 0x5E) zeroes, then HP is reduced and clamped. Death is
    checked per hit. Returns (damage_dealt, destroyed)."""
    team = battle.players[target.owner].team
    pool = shield_pools.get(team, 0)
    if pool > 0 and damage > 0:
        absorbed = min(pool, damage)
        shield_pools[team] = pool - absorbed
        damage -= absorbed
    if target.guard_flags & 0x10:     # PSO3_BitSet_Test(card+0x15C, 0x10) - effect 0x5E's bit
        damage = 0
    target.cur_hp = min(max(target.cur_hp - damage, 0), target.max_hp)
    target.last_damage = damage
    if damage > 0:
        target.flags |= 4
    destroyed = target.cur_hp < 1
    if attacker is not None:
        atk_team = battle.players[attacker.owner].team
        battle.stats['damage'][atk_team] += max(damage, 0)
        if destroyed:
            battle.stats['kills'][atk_team] += 1
    return damage, destroyed


def simulate_attack(battle, attacker, target, defense, die1, die2, hits,
                    shield_pools=None, reduction=0, power=None,
                    use_formula=False):
    """One attack: interception -> per-hit modifiers -> shield/HP. The attack
    POWER itself (`PSO3_Card_ComputeAttackPower`) is not ported here; pass
    `power` or set attacker.power. Returns a log of (hit, damage, destroyed)."""
    shield_pools = shield_pools if shield_pools is not None else {}
    interceptor, _ = resolve_interceptor(battle, attacker, target, die1, die2)
    if interceptor is not None:
        target = interceptor
    if power is None:
        base = compute_attack_power(battle, attacker, broadcast=True) \
            if use_formula else attacker.power
        power = apply_power_overrides(battle, target, base)
    log = []
    for i in range(hits):
        d = compute_damage(power, defense, reduction)
        d, note = apply_damage_modifiers(battle, target, d)
        d, destroyed = apply_one_hit(battle, attacker, target, d, shield_pools)
        log.append((i + 1, d, destroyed, note))
        if destroyed:
            break
    return target, log


def flush_incoming_power(battle, source, shield_pools=None):
    """`PSO3_Battle_RefreshAllCards` (0x80236B04): after the ability broadcasts
    the engine walks 4 players x (SC + 8 slots) and invokes the damage entry
    point (`PSO3_Card_ApplyDamage` 0x80237C14) on EVERY card with `source` as
    the attacker. That entry point only acts when the card's incoming-power
    channel `card[+0x163]` is non-zero (or it carries the vulnerable flag 0x20),
    so this pass is what flushes the pending incoming-power accumulated by the
    effect cases behind masks 0x20/0x40 into real damage.

    The harness applies each pending channel through the existing power-override
    / on-hit-modifier / one-hit steps. MODELLED: the engine also runs the
    dice-driven interception and the survive-fatal check inside this flush; the
    harness does not draw dice here, so an interception set up by the flush is
    not modelled (use `simulate_attack` for a full attack). Returns a log of
    `(card, damage, destroyed, note)`."""
    shield_pools = shield_pools if shield_pools is not None else {}
    log = []
    for p in battle.players:
        if not p.valid:
            continue
        for target in [p.sc] + list(p.board):
            if target is None:
                continue
            if target.incoming_power == 0 and not target.guard_flags & 0x20:   # +0x15C bit, not +0x50
                continue
            power = apply_power_overrides(battle, target, target.incoming_power)
            d = compute_damage(power, target.defence_value)
            d, note = apply_damage_modifiers(battle, target, d)
            d, destroyed = apply_one_hit(battle, source, target, d, shield_pools)
            target.incoming_power = 0
            log.append((target, d, destroyed, note))
    return log


def _ability_param(card, code, mode=1):
    """PSO3_Card_QueryAbility (0x802789D8) for the movement queries: returns the
    magnitude of the highest-ranked live status slot carrying `code`, or None.
    mode 1 = pick the highest `.mag`, mode 0 = the highest `.rank`."""
    best = None
    for s in card.status:
        if s.eff != code:
            continue
        if best is None:
            best = s
        elif mode == 0:
            if s.rank > best.rank:
                best = s
        elif s.mag > best.mag:
            best = s
    return None if best is None else best.mag


def move_points(battle, card):
    """PSO3_Card_GetMovePoints (0x8027469C): the movement allowance (MV).

    mv = record[+0x57] (the decoded MV stat). Ability 0x6A adds its magnitude;
    ability 0x40 overrides the whole value. Negative clamps to 0. The assist
    list then pins it: assist 0x35 (Snail Pace) returns 1 immediately; assist
    0x1B (Stamina) forces 9; otherwise a value above 9 clamps to 9."""
    mv = card.record.stat('mv')[1]
    plus = _ability_param(card, 0x6A)
    if plus is not None:
        mv += plus
    over = _ability_param(card, 0x40)
    if over is not None:
        mv = over
    if mv < 0:
        mv = 0
    codes = battle.assist_codes_of(card.owner)
    if 0x35 in codes:
        return 1
    if 0x1B in codes:
        mv = 9
    elif mv > 9:
        mv = 9
    return mv


def _has_ability(battle, card, code):
    """True if the card carries ability/status `code`. Reads the live status
    slots first (what PSO3_Card_QueryAbility sees), then falls back to the card's
    own record ability slots (their source) - MODELLED, because the harness does
    not install every passive record slot as a live slot."""
    if _ability_param(card, code) is not None:
        return True
    return any(s.eff == code for s in card.record.slots)


def has_pass_through(battle, card):
    """PSO3_Card_HasPassThroughEffect (0x80278B78): assist effect 0x15 on the
    card's owner, or ability 0x24 on the card (an item - type 2 - inherits it
    from its owning SC)."""
    if 0x15 in battle.assist_codes_of(card.owner):
        return True
    if _has_ability(battle, card, 0x24):
        return True
    if card.record.type == 2:
        sc = battle.players[card.owner].sc
        if sc is not None and sc is not card and _has_ability(battle, sc, 0x24):
            return True
    return False


def can_enter_occupied(battle, card):
    """PSO3_Card_CanEnterOccupied (0x80278AF0): ability 0x27
    (PSO3_Card_HasEnterOccupiedAbility 0x80278B48) OR HasPassThroughEffect."""
    return _has_ability(battle, card, 0x27) or has_pass_through(battle, card)


def pathfind_step_cost(card, base, extra=0):
    """PSO3_Pathfind_StepCost (0x8027350C): apply the moving card's status
    slots (in slot order) to a step cost, add `extra`, clamp [0,99].
      effect 0x12 -> cost becomes 0
      effect 0x15 -> cost += 1
      effect 0x28 -> cost *= slot.mag (s16)
    The engine calls it with base = free_steps + occupied_steps + 1 and extra =
    0 (no pass-through) or the occupied-step count (pass-through)."""
    v = base
    for s in card.status:
        if s.eff == 0x12:
            v = 0
        elif s.eff == 0x15:
            v += 1
        elif s.eff == 0x28:
            v = v * s.mag
    v += extra
    return min(max(v, 0), 99)


def square_passable(battle, x, y):
    """PSO3_Board_IsPassable (0x802595D8): inside the playable area and free
    (square type 1). The board's OUTER RING is impassable, so the usable range
    is x/y in 1..dim-2, matching the pathfinder's bounds check."""
    if x < 1 or y < 1 or x > battle.width - 2 or y > battle.height - 2:
        return False
    return (battle.tiles(x, y) if battle.tiles else 1) == 1


def movement_range(battle, card, allow=None, occupied=None, pass_through=None):
    """The 4-connected squares reachable within the movement allowance.

    MODELLED on PSO3_Pathfind_ReachAndCost (0x80273FC0) / FloodStep (0x80278D10):
    orthogonal moves only, the outer ring is impassable, a square is passable
    when its type is 1, and a square occupied by another live card is blocked
    unless the card has pass-through. The exact per-step COST
    (`PSO3_Pathfind_StepCost` 0x8027350C, whose status slots 0x12/0x15/0x28
    scale it) is modelled as 1 per step; a port should replace this BFS with the
    engine's cost-aware flood when those effect codes matter."""
    if allow is None:
        allow = move_points(battle, card)
    if pass_through is None:
        pass_through = card.pass_through
    if occupied is None:
        occupied = {(c.x, c.y) for c in all_cards(battle)
                    if c is not card and not (c.flags & 2)}
    start = (card.x, card.y)
    seen = {start}
    frontier = [start]
    for _ in range(allow):
        nxt = []
        for (x, y) in frontier:
            for dx, dy in ((1, 0), (0, -1), (-1, 0), (0, 1)):
                n = (x + dx, y + dy)
                if n in seen or not square_passable(battle, n[0], n[1]):
                    continue
                if n in occupied and not pass_through:
                    continue
                seen.add(n)
                nxt.append(n)
        frontier = nxt
    seen.discard(start)
    return seen


PF_DIRS = ((1, 0), (0, -1), (-1, 0), (0, 1))     # DOL table DAT_8041CDEC


def pathfind_flood(battle, card, allow=None, budget=None, enter_occupied=None,
                   pass_through=None):
    """Faithful port of `PSO3_Pathfind_FloodStep` (0x80278D10) as driven by
    `PSO3_Pathfind_ReachAndCost` (0x80273FC0): a depth-limited recursive flood
    that returns the FREE squares reachable within the movement allowance.

    A square is free when it is inside the board, its type is 1 and it holds no
    other live card (the engine's `PSO3_Board_IsSquareFree` 0x802357C4 reads the
    square byte). A free square is cost-checked with `pathfind_step_cost(base =
    free_steps + occupied_steps + 1, extra = occupied_steps if pass-through else
    0)` against `budget`, and marked. A non-free square is TRAVERSED only if
    `enter_occupied`, counts as an occupied step and is NOT marked (so it is not
    a destination). Each expansion uses 3 of the 4 directions (never reverses)
    and stops after `allow` steps.

    `enter_occupied` defaults to `can_enter_occupied` (ability 0x27 or
    pass-through) and `pass_through` to `has_pass_through` (assist 0x15 or
    ability 0x24). MODELLED: `budget` defaults to `allow` (the engine's budget
    field lives on the AI-sim board)."""
    if allow is None:
        allow = move_points(battle, card)
    if budget is None:
        budget = allow
    if enter_occupied is None:
        enter_occupied = can_enter_occupied(battle, card)
    if pass_through is None:
        pass_through = has_pass_through(battle, card)
    occupied = {(c.x, c.y) for c in all_cards(battle)
                if c is not card and not (c.flags & 2)}
    grid = set()

    def is_free(x, y):
        return square_passable(battle, x, y) and (x, y) not in occupied

    def step(x, y, d, remaining, occ, nfree):
        if not is_free(x, y):
            if not enter_occupied:
                return
            occ += 1
        else:
            cost = pathfind_step_cost(card, nfree + occ + 1,
                                      occ if pass_through else 0)
            if budget < cost:
                return
            grid.add((x, y))
            nfree += 1
        remaining -= 1
        if remaining <= 0:
            return
        for k in (0, 1, 2):
            nd = (d + k) & 3
            dx, dy = PF_DIRS[nd]
            step(x + dx, y + dy, nd, remaining, occ, nfree)

    x0, y0 = card.x, card.y
    for d in range(4):
        dx, dy = PF_DIRS[d]
        step(x0 + dx, y0 + dy, d, allow, 0, 0)
    grid.discard((x0, y0))
    return grid


def home_edge_to_step(edge):
    """`PSO3_Board_HomeEdgeToStep` (0x80272B44): the inward step for a home edge.
    0 -> (+1, 0), 1 -> (0, -1), 2 -> (-1, 0), anything else -> (0, +1)."""
    if edge == 0:
        return (1, 0)
    if edge == 1:
        return (0, -1)
    if edge == 2:
        return (-1, 0)
    return (0, 1)


def player_start_pose(width, height, edge):
    """`PSO3_Board_GetPlayerStartPose` (0x80272BC0): the starting square on the
    home edge and that edge's extent (`dim - 3`). edge 0 -> (1, 0); edge 1 ->
    (0, 1); edge 2 -> (width-2, 0); edge 3 -> (0, height-2)."""
    if edge == 2:
        return (width - 2, 0), width - 3
    if edge == 0:
        return (1, 0), width - 3
    if edge == 3:
        return (0, height - 2), height - 3
    return (0, 1), height - 3


def team_sc_hp(battle, team):
    return sum(max(p.sc.cur_hp, 0) for p in battle.players
               if p.valid and p.sc is not None and p.team == team)


def determine_winner(battle):
    """PSO3_Battle_DetermineWinner (0x8023DD54): a cascade that stops at the first
    difference - (1) fewer SCs lost, (2) more total SC HP, (3) more kills dealt,
    (4) more damage dealt, (5) a weighted dice-off (returned as None here, since
    it needs the caller's RNG). Returns (winning_team or None, criterion)."""
    st = battle.stats
    a, b = st['sc_lost'][0], st['sc_lost'][1]
    if a != b:
        return (0 if a < b else 1), 'fewer-sc-lost'
    h0, h1 = team_sc_hp(battle, 0), team_sc_hp(battle, 1)
    if h0 != h1:
        return (0 if h0 > h1 else 1), 'more-sc-hp'
    k0, k1 = st['kills']
    if k0 != k1:
        return (0 if k0 > k1 else 1), 'more-kills'
    d0, d1 = st['damage']
    if d0 != d1:
        return (0 if d0 > d1 else 1), 'more-damage'
    return None, 'dice-off'


# ---------------------------------------------------------------------------
# 4c. attack power - PSO3_Card_ComputeAttackPower (0x80236EE8)
# ---------------------------------------------------------------------------

def get_attack_stat_mode(card):
    """PSO3_Card_GetAttackStatMode (0x802435FC): 'q'(0x71) toggles mode 1,
    'u'(0x75) toggles mode 2; both self-cancel on a second copy."""
    mode = 0
    for s in card.status:
        if s.eff == 0x71:
            mode = 0 if mode == 1 else 1
        elif s.eff == 0x75:
            mode = 0 if mode == 2 else 2
    return mode


def select_attack_stats(mode, hp, ap, tp):
    """PSO3_Card_SelectAttackStats (0x802435C4): returns (primary, secondary).
    mode 2 -> attack uses HP, tech uses TP; mode 1 -> attack uses TP, tech uses
    AP (swapped); default -> attack AP, tech TP."""
    if mode == 2:
        return hp, tp
    if mode == 1:
        return tp, ap
    return ap, tp


def is_combatant(card):
    """PSO3_Card_IsCombatant: an SC (type 0/1) or a creature (type 3). Reading
    from the assist branches (gated 0x06/0x07/0x10/0x36) - flagged as inferred."""
    return card.record.type in (0, 1, 3)


def _count_set8(battle, card):
    """The count read by assist 0x10 (the `List_CountSet8` helper). Modelled as
    the number of cards on the card's team - INFERRED, the helper was not
    decompiled."""
    team = battle.players[card.owner].team
    n = 0
    for p in battle.players:
        if p.valid and p.team == team:
            n += 1 if p.sc is not None else 0
            n += sum(1 for c in p.board if c is not None)
    return n


def _clamp99(v):
    """The engine stores these through a signed char with a 99 ceiling
    (`if (v < 99) byte = v; else byte = 99`), so a negative result wraps rather
    than clamping - keep that."""
    if v >= 99:
        v = 99
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def compute_attack_power(battle, card, broadcast=False, recurse=False):
    """PSO3_Card_ComputeAttackPower (0x80236EE8). Fills card.ap_total (0x5c),
    card.tp_total (0x5d), the bonuses (0x5e/0x7b) and the final card.power
    (0x5f). The ability effects that change AP/TP/final power are applied through
    `_broadcast_event` (the CardEffect_Apply opcode dispatcher) under masks 1 and
    2. The assist AP/TP bonus table below is read from the rebuilt assist list
    (`AssistList_Rebuild`)."""
    card.hit_count = 1
    card.ap_bonus = 0
    card.tp_bonus = 0
    mode = get_attack_stat_mode(card)
    atk, tech = select_attack_stats(mode, card.cur_hp, card.cur_ap, card.cur_tp)

    if not recurse:
        for lc in card.linked:                 # combo/attached cards
            atk += lc.record.stat('ap')[1]
            tech += lc.record.stat('tp')[1]

    if card.record.type in (0, 1):             # SC / creature: fold in support Mags
        for c in battle.players[card.owner].board:
            if c is not None and c.record.species == 0x17 and not (c.flags & 2):
                a2, t2 = select_attack_stats(mode, c.cur_hp, c.cur_ap, c.cur_tp)
                atk += a2
                tech += t2

    if card.record.type == 2 and card.owner_flag:   # item inherits its owning SC
        sc = battle.players[card.owner].sc
        if sc is not None and sc is not card:
            compute_attack_power(battle, sc, broadcast, True)
            atk = sc.ap_total + sc.ap_bonus + atk
            tech = sc.tp_total + sc.tp_bonus + tech

    if not card.atk_flags & 0x10:              # 0x10 = freeze AP (card+0x80, not +0x50)
        card.ap_total = _clamp99(atk)
    if not card.atk_flags & 0x20:              # 0x20 = freeze TP (card+0x80)
        card.tp_total = _clamp99(tech)

    if broadcast:
        _broadcast_event(battle, card, 1)      # ability effects -> AP/TP

    team = battle.players[card.owner].team
    for code in battle.assists_for(card):
        if code == 6:
            if is_combatant(card) and card.attack_mode == 1:
                card.ap_bonus += -2
        elif code == 7:
            if is_combatant(card) and card.attack_mode == 1:
                card.ap_bonus += 2
        elif code == 0x10:
            if is_combatant(card):
                card.ap_bonus += _count_set8(battle, card) // 2   # floor(team count / 2)
        elif code == 0x1c:
            if card.attack_mode == 2:
                card.tp_bonus += 2
        elif code == 0x36:
            if is_combatant(card):
                card.tp_bonus += 2
        elif code in (0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c):
            if card.record.species == {0x37: 10, 0x38: 0xb, 0x39: 0xc,
                                       0x3a: 0xd, 0x3b: 0x18, 0x3c: 0x19}[code]:
                card.ap_bonus += 2
        elif code == 0x3d:
            if card.record.species == 0x1a:
                card.tp_bonus += 2
        elif code == 0x3e:
            if card.record.type not in (0, 1) and card.record.cost > 3:
                card.ap_bonus += 2
        elif code == 0x3f:
            if card.record.type not in (0, 1) and card.record.cost < 4:
                card.ap_bonus += 2
        elif code == 0x40:
            if card.record.type in (0, 1):
                adjacent = 0
                for p in battle.players:
                    if p.index == card.owner or not p.valid or p.sc is None:
                        continue
                    if p.team != team:
                        continue
                    if abs(card.x - p.sc.x) < 2 and abs(card.y - p.sc.y) < 2:
                        adjacent += 1
                if adjacent > 0:
                    card.ap_bonus += 3
        elif code == 0x43:
            if card.record.type not in (0, 1):
                card.ap_bonus += battle.team_loss_count.get(team, 0) // 3

    if card.attack_mode == 2:
        total = card.tp_total + card.tp_bonus
    elif card.attack_mode == 1:
        total = card.ap_total + card.ap_bonus
    else:
        total = 0
    total *= card.multiplier
    card.power = _clamp99(total)

    if broadcast:
        _broadcast_event(battle, card, 2)      # ability effects -> final power
        if card.atk_flags & 0x100:             # card+0x80 (+0x50 bit 0x100 is on every attacker)
            card.power = _clamp99(card.power + 5)

    for code in battle.assists_for(card):
        if code == 0x1c and card.attack_mode == 1:
            card.power = 0
        elif code == 8 and card.power > 6:
            card.power = 0
        elif code == 0x26 and card.record.type not in (0, 1):
            card.power = 2
    return card.power


def _c99(v):
    """Clamp to the signed-char range the engine stores magnitudes in."""
    return -99 if v <= -100 else (99 if v >= 100 else v)


def _set_hp(card, v, raise_max=False):
    if raise_max:
        card.max_hp = max(card.max_hp, v)
    card.cur_hp = min(max(v, 0), card.max_hp)
    return card.cur_hp < 1


def count_same_card_id(battle, card_id, exclude_instance):
    """PSO3_Board_CountSameCardId (0x8024D16C): cards in play (all 4 boards) with
    this definition id, excluding one instance."""
    n = 0
    for c in all_cards(battle):
        if c.record.id == card_id and c.instance_id != exclude_instance:
            n += 1
    return n


def count_effect_in_play(battle, opcode):
    """PSO3_Board_CountMatchingAllPlayers (0x8024D308): cards (SC + 8 board of all
    players) whose DEFINITION carries the given ability opcode."""
    n = 0
    for c in all_cards(battle):
        if any(s.eff == opcode for s in c.record.slots):
            n += 1
    return n


def apply_effect(battle, slot, target, mag1, mag2, opcode, phase_mask, source=None):
    """PSO3_CardEffect_Apply (0x802461CC) - the master effect dispatcher.
    Returns 1 if the effect acted (engine convention). `slot` is the StatusSlot,
    `target` the LiveCard it applies to, `source` the providing card.
    The phase_mask gates every case (1 attack-power, 2 final-power, 4 direct
    state, 8/0x10 defence, 0x20/0x40 incoming power)."""
    m1 = _c99(mag1)
    slot.mag_applied = m1
    if _source_suppressed(slot, target):
        return 0
    if target.flags & 1:
        return 0
    if (target.flags & 3) or (target.guard_flags & 0x10 and
                              slot.src_card != target.instance_id and
                              slot.related != target.instance_id):
        phase_mask &= ~4
    if phase_mask == 0:
        return 0
    a = max(m1, 0)
    b = max(_c99(mag2), 0)
    team = battle.players[target.owner].team

    if opcode == 1:
        if phase_mask & 1:
            card = target
            card.ap_bonus = _c99(card.ap_bonus + a)
        return 1
    if opcode in (2, 5, 6, 7, 0xA, 0xB, 0xE, 0xF, 0x12, 0x13, 0x14, 0x15,
                  0x1B, 0x1C, 0x4A, 0x4B, 0x4C, 0x4D):
        return 0                                   # passive markers / no-op
    if opcode == 3:
        if phase_mask & 1:
            target.hit_count = a
        return 1
    if opcode == 4:
        if phase_mask & 2:
            target.power = _c99(a)
        return 1
    if opcode == 8:
        if phase_mask & 1:
            target.tp_bonus = _c99(target.tp_bonus + a)
        return 1
    if opcode == 9:
        if phase_mask & 4:
            hp = target.cur_hp
            new = _c99(hp - a)
            if new < 0:
                new = 0
            if new != hp:
                _set_hp(target, new)
        return 1
    if opcode in (0xC, 0x57):
        if phase_mask & 4:
            target.cur_ap, target.cur_tp = target.cur_tp, target.cur_ap
            slot.flags |= 2
        return 1
    if opcode in (0xD, 0x58):
        if phase_mask & 4:
            target.cur_ap, target.cur_hp = target.cur_hp, target.cur_ap
            if target.cur_hp != target.cur_ap:
                _set_hp(target, target.cur_ap)
                slot.flags |= 2
        return 1
    if opcode == 0x10:
        if phase_mask & 4:
            hp = target.cur_hp
            new = _c99(hp + a)
            if new != hp:
                _set_hp(target, new)
        return 1
    if opcode == 0x11:
        if phase_mask & 4:
            _return_to_hand(battle, target)
        return 1
    if opcode == 0x16:
        if phase_mask & 1:
            target.ap_bonus = _c99(target.ap_bonus + b)
        if phase_mask & 4:
            battle.players[target.owner].pool2 = 0
        return 1
    if opcode == 0x17:
        if phase_mask & 1:
            n = count_effect_in_play(battle, 0x17)
            target.ap_bonus = _c99(target.ap_bonus + n * a)
        return 0
    if opcode == 0x18:
        if phase_mask & 4:
            for tc in list(target.targets):
                if tc is not None and tc.cur_hp > 0:
                    new = target.cur_hp - 1
                    _set_hp(target, max(new, 0))
        return 1
    if opcode == 0x19:
        if phase_mask & 1:
            n = count_effect_in_play(battle, 0x19)
            target.ap_bonus = _c99(target.ap_bonus + n * n)
        return 0
    if opcode == 0x1A:
        if phase_mask & 4:
            target.guard_flags |= 0x40
        if phase_mask & 3:
            target.ap_total = target.tp_total = 0
            target.ap_bonus = target.tp_bonus = 0
        return 1
    if opcode == 0x1D:
        if phase_mask & 4:
            strip = {0x05, 0x06, 0x07, 0x0A, 0x0B, 0x13, 0x14, 0x15, 0x18,
                     0x1A, 0x1C, 0x1E, 0x2E}
            target.status = [s for s in target.status if s.eff not in strip]
        return 0
    if opcode == 0x1E:
        if phase_mask & 4 and (source is None or source.attack_mode == 1):
            hp = _c99(target.cur_hp)
            new = int(math.floor(f32(hp * 0.5) + 0.5))
            if new != hp:
                _set_hp(target, new)
        return 1
    if opcode == 0x1F:
        if phase_mask & 0x40:
            n = count_effect_in_play(battle, 0x1F)
            target.incoming_power = _c99(n * n)
        return 0
    if opcode == 0x22:
        if phase_mask & 4:
            target.cur_tp = a
        return 1
    if opcode == 0x23:
        if phase_mask & 4:
            _discard_hand(battle, target)
        return 1
    if opcode == 0x25:
        if phase_mask & 1:
            target.ap_bonus = _c99(target.ap_bonus - a)
        return 1
    if opcode == 0x26:
        if phase_mask & 1:
            n = count_same_card_id(battle, target.record.id, -1)
            target.ap_bonus = _c99(target.ap_bonus + n)
        return 1
    if opcode == 0x2A:
        return 0
    if opcode == 0x2B:
        if phase_mask & 4 and a != 0:
            _set_hp(target, _c99(target.cur_hp + a), raise_max=True)
        return 1
    if opcode == 0x2C:
        if phase_mask & 4:
            _team_shield_transfer(battle, target, a)
        return 1
    if opcode == 0x2D:
        if phase_mask & 4:
            for _ in range(a):
                _discard_one_by_dice(battle, target)
        return 1
    if opcode == 0x2E:
        if phase_mask & 4:
            battle.team_shield[team] = max(0, battle.team_shield[team] - 3)
        return 1
    if opcode == 0x2F:
        if phase_mask & 4:
            target.linked = []
        return 1
    if opcode == 0x30:
        if phase_mask & 4 and target.defence_value < 99 and target.cur_hp != a:
            _set_hp(target, a)
        return 1
    if 0x31 <= opcode <= 0x37:
        return _nullify_vs_species(battle, phase_mask,
                                   {0x31: 10, 0x32: 0xB, 0x33: 0xC, 0x34: 0xD,
                                    0x35: 0x18, 0x36: 0x19, 0x37: 0x1A}[opcode],
                                   target, slot, source)
    if opcode == 0x38:
        if phase_mask & 4:
            p = battle.players[target.owner]
            p.pool1 = p.pool1 - a
        return 1
    if opcode in (0x39, 0x3A, 0x3B):
        return 1
    if opcode == 0x3C:
        if phase_mask & 4:
            battle.team_shield[team] = max(0, battle.team_shield[team] + a)
        return 1
    if opcode == 0x3D:
        if phase_mask & 4:
            target.cur_ap = a
        return 1
    if opcode == 0x3E:
        if phase_mask & 4:
            _instant_kill(battle, target)
        return 0
    if opcode in (0x3F, 0x40, 0x6A):
        return 1
    if opcode == 0x41:
        if phase_mask & 1:
            n = count_same_card_id(battle, target.record.id, target.instance_id)
            target.ap_bonus = _c99(target.ap_bonus + n * a)
        return 1
    if opcode == 0x42:
        if phase_mask & 4:
            n = _max_channel(battle)
            new = _c99(target.cur_hp - n)
            if new < 0:
                new = 0
            if new != target.cur_hp:
                _set_hp(target, new)
        return 1
    if opcode == 0x49:
        if phase_mask & 4 and source is not None and source is not target:
            target.status = [StatusSlot(s.eff, s.dur, s.mag, src_card=target.instance_id,
                                        extra=s.extra, rank=s.rank)
                             for s in source.status]
        return 1
    if opcode == 0x4E:
        if phase_mask & 4:
            target.cur_ap = _c99(target.cur_ap + a)
        return 1
    if opcode == 0x4F:
        if phase_mask & 4:
            target.cur_tp = _c99(target.cur_tp + a)
        return 1
    if opcode == 0x51:
        if phase_mask & 4 and source is not None and source is not target:
            if a < 0x33:
                source.cur_ap = target.cur_ap // 2
                source.cur_tp = target.cur_tp // 2
            else:
                source.cur_ap = target.cur_ap
                source.cur_tp = target.cur_tp
        return 1
    if opcode == 0x53:
        if phase_mask & 8:
            target.defence_bonus = _c99(target.defence_bonus + a)
        return 1
    if opcode == 0x54:
        if phase_mask & 4 and not (slot.flags & 2):
            delta = a - target.cur_ap
            slot.mag_applied = _c99(delta)
            target.cur_ap = a
            slot.flags |= 2
        return 1
    if opcode == 0x55:
        if phase_mask & 4 and not (slot.flags & 2):
            delta = a - target.cur_tp
            slot.mag_applied = _c99(delta)
            target.cur_tp = a
            slot.flags |= 2
        return 1
    if opcode in (0x59, 0x64, 0x6B):
        if phase_mask & 0x20:
            target.incoming_power = _c99(target.incoming_power + a)
        return 1
    if opcode == 0x5E:
        if phase_mask & 4:
            target.guard_flags |= 0x10
        return 1
    if opcode == 0x61:
        if phase_mask & 1:
            n = count_same_card_id(battle, target.record.id, -1)
            target.tp_bonus = _c99(target.tp_bonus + n)
        return 1
    if opcode == 0x62:
        if phase_mask & 4 and not (slot.flags & 2):
            old = target.cur_ap
            target.cur_ap = max(0, old + a)
            slot.mag_applied = _c99(target.cur_ap - old)
            slot.flags |= 2
        return 0
    if opcode == 0x63:
        if phase_mask & 4 and not (slot.flags & 2):
            old = target.cur_tp
            target.cur_tp = max(0, old + a)
            slot.mag_applied = _c99(target.cur_tp - old)
            slot.flags |= 2
        return 0
    if opcode in (0x65, 0x6C):
        if phase_mask & 0x20:
            target.incoming_power = max(0, _c99(target.incoming_power - a))
        return 1
    if opcode in (0x66, 0x6D):
        if phase_mask & 0x40:
            target.incoming_power = m1
        return 1
    if opcode == 0x67:
        if phase_mask & 0x40:
            target.incoming_power = 0
        return 1
    if opcode == 0x6F:
        if phase_mask & 4 and not (slot.flags & 2):
            old = target.cur_ap
            target.cur_ap = max(0, old - a)
            slot.mag_applied = _c99(old - target.cur_ap)
            slot.flags |= 2
        return 0
    if opcode == 0x70:
        if phase_mask & 4 and not (slot.flags & 2):
            old = target.cur_tp
            target.cur_tp = max(0, old - a)
            slot.mag_applied = _c99(old - target.cur_tp)
            slot.flags |= 2
        return 0
    if opcode == 0x74:
        if phase_mask & 1:
            target.tp_bonus = _c99(target.tp_bonus - a)
        return 1
    if opcode == 0x77:
        if phase_mask & 4:
            _instant_kill(battle, target)
            for tc in list(target.targets):
                if tc is not None:
                    _instant_kill(battle, tc)
        return 0
    return 0


def _source_suppressed(slot, target):
    """The 0x1b-silence guard: if the slot records a source card, a silenced
    source suppresses it. The harness only models the src_card is set case."""
    return False


def _return_to_hand(battle, card):
    p = battle.players[card.owner]
    if p.sc is card:
        p.sc = None
    elif card in p.board:
        p.board[p.board.index(card)] = None


def _discard_hand(battle, card):
    p = battle.players[card.owner]
    if p.hand:
        p.hand.pop(0)


def _discard_one_by_dice(battle, card):
    p = battle.players[card.owner]
    if p.hand:
        p.hand.pop(0)


def _team_shield_transfer(battle, card, amount):
    team = battle.players[card.owner].team
    pool = battle.team_shield.get(team, 0)
    if amount < pool:
        battle.team_shield[team] = pool - amount
        battle.team_shield[1 - team] = battle.team_shield.get(1 - team, 0) + amount
    else:
        battle.team_shield[1 - team] = battle.team_shield.get(1 - team, 0) + pool
        battle.team_shield[team] = 0


def _instant_kill(battle, card):
    _set_hp(card, 0)
    card.flags |= 2                                # destroyed


def _max_channel(battle):
    return max((c.incoming_power for c in all_cards(battle)), default=0)


def _nullify_vs_species(battle, phase_mask, species, target, slot, source):
    """PSO3_CardEffect_NullifyVsSpecies (0x802460F0): 'immune to <species>'.
    Zeroes the attack-power block under mask&2 and pins defence=99 under mask&0x10."""
    acted = 0
    if target.record.species == species:
        if phase_mask & 2:
            target.ap_total = target.tp_total = 0
            target.ap_bonus = target.tp_bonus = 0
            acted = 1
        if phase_mask & 0x10:
            target.defence_value = 99
            target.defence_bonus = 0
            acted = 1
    if source is not None and source.record.species == species and phase_mask & 0x10:
        target.defence_value = 99
        target.defence_bonus = 0
        acted = 1
    return acted


def _broadcast_event(battle, card, mask):
    """PSO3_CardAbility_BroadcastEvent (0x80245FE4) with trigger 3 and the given
    phase mask: walk the card's status slots and apply each effect with that
    mask (PSO3_CardEffect_Apply)."""
    for slot in list(card.status):
        apply_effect(battle, slot, card, slot.mag, 0, slot.eff, mask, source=card)


# ---------------------------------------------------------------------------
# 4d. dice system - PSO3_Player_RollTurnDice (0x8023B874)
# ---------------------------------------------------------------------------

# assist effects on each die (Blocks 19/42): 1 halve (round up), 2 = +1,
# 3 = force 5, 0x49 = force 6. Applied only to dice > 0, then clamped to 9.
DICE_MODIFIERS = {1: lambda v: (v + 1) >> 1, 2: lambda v: v + 1,
                  3: lambda v: 5, 0x49: lambda v: 6}


class Dice:
    """The turn-dice roller. `rand01()` supplies a float in [0,1) - in the port
    this is the LFG (tools/lfg.py, Knuth ran3) via PSO3_RandBelow 0x80240B18,
    which returns int(n * rand01). The harness takes it as a dependency so a
    seeded stream can reproduce a battle."""
    def __init__(self, rand01):
        self.rand01 = rand01
        self.draws = 0
        self.last = (0, 0)

    def rand_below(self, n):
        self.draws += 1
        return int(n * self.rand01()) if n > 0 else 0

    def roll_turn(self, dmin=1, dmax=6, swap=False, modifiers=(), plus_one=False,
                  team_bonus=0):
        """Two independent rolls in [dmin,dmax]; `modifiers` are per-die assist
        codes; `plus_one` = the 'H' (0x48) dice-plus-one trait (d1 only);
        a non-zero assist rule setting may swap which die is primary."""
        span = dmax - dmin + 1
        d1 = self.rand_below(span) + dmin
        d2 = self.rand_below(span) + dmin
        for code in modifiers:
            fn = DICE_MODIFIERS.get(code)
            if fn is not None:
                if d1 > 0:
                    d1 = fn(d1)
                if d2 > 0:
                    d2 = fn(d2)
        if plus_one:
            d1 += 1
        d1 += team_bonus
        d2 += team_bonus
        d1 = min(max(d1, 1), 9)                    # MAX 9
        d2 = min(max(d2, 1), 9)
        self.last = (d2, d1) if swap else (d1, d2)
        return self.last


class CRand:
    """The C runtime `rand` (0x80346500) - the AI's separate RNG stream.

    An ANSI/MSVC LCG: `state = state*0x41C64E6D + 0x3039 (mod 2^32)`, and
    `rand()` returns `(state >> 16) & 0x7FFF`. This is INDEPENDENT of the LFG/V2
    stream that drives the dice (see `Dice`): the AI behaviour probability rolls
    and the AI weighted card picker draw here. The game's initial seed was not
    located - a whole-image displacement sweep for the state global
    (`r13-0x6310`) found only the accesses inside `rand` itself, no seeding
    store - so `seed` is a parameter (default 0 reproduces a zero-initialised
    state). A replay-accurate port must seed this exactly AND preserve its call
    ordering.

    `shuffled_indices(count)` ports `PSO3_Rand_ShuffledIndices` 0x80269DF4: a
    Fisher-Yates pass using `rand()`, with the QUIRK that every swap target is
    drawn in `[0, count-1]` (the engine multiplies by the full count, not by the
    shrinking index), so it is not a uniform shuffle. The float constant it
    multiplies by is exactly 1/32768 (read from the DOL at 0x805835D8).
    """
    __slots__ = ('state',)

    def __init__(self, seed=0):
        self.state = seed & 0xFFFFFFFF

    def rand(self):
        self.state = (self.state * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        return (self.state >> 16) & 0x7FFF

    def rand01(self):
        return self.rand() / 32768.0

    def rand_below(self, n):
        return int(n * self.rand01()) if n > 0 else 0

    def shuffled_indices(self, count):
        a = list(range(count))
        for i in range(count - 1, 0, -1):
            j = int(count * self.rand01())
            if j >= count:
                j = count - 1
            a[i], a[j] = a[j], a[i]
        return a


AI_ROLL_K2 = f32(0.01)      # the weight scale, read from the DOL at 0x8058348C
AI_ROLL_K1 = 1.0 / 32768.0  # the rand scale, read from the DOL at 0x80583488


def weighted_roll(weight, rand01):
    """The AI probability gate in `PSO3_AI_ScoreWeighted_F` 0x8025BAFC /
    `_G` 0x8025BEF4 / `_H` 0x8025C0D4: `(1/32768)*rand() < 0.01*weight`, which
    is exactly `rand01() < weight/100`. So the behaviour weights (ids 0x67-0x79)
    are **percent chances**: 200 = always, 50 = 50%, 0 / -1 = never. `rand01` is
    the C `rand` stream (`CRand.rand01`); the `GetWeightBonusFlag` adds weight
    0x73 (Hunters) / 0x79 (Arkz) to the chosen weight before the roll. Both
    scales were read from the DOL (K1 = 1/32768, K2 = 0.01f)."""
    return rand01() < f32(AI_ROLL_K2 * weight)


def weighted_pick(weights, rand01):
    """The AI roulette-wheel pick used by the card pickers
    (`PSO3_AI_ScoreHunter_55_5f` 0x80261F08 and the Arkz sibling): the total is
    summed, a roll `int(total * rand01())` is drawn (the engine computes
    `(int)(total * (1/32768) * rand())`), and the first bucket whose cumulative
    sum EXCEEDS the roll wins (strict `<`). Returns the winning index; a total
    below 1 returns index 0. The 5th (random) candidate's cumulative is implied
    by the total, so it takes the leftover probability."""
    total = sum(weights)
    if total < 1:
        return 0
    roll = int(total * rand01())
    cum = 0
    for i, w in enumerate(weights):
        cum += w
        if roll < cum:
            return i
    return len(weights) - 1


# ---------------------------------------------------------------------------
# 5. self-test
# ---------------------------------------------------------------------------
def _build_synthetic_battle(records):
    b = Battle()
    b.load_records(records)
    by_type = {}
    for rec in records.values():
        by_type.setdefault(rec.type, []).append(rec)
    # 4 players; player 0/1 team 0, 2/3 team 1; fill SC + 8 board each
    cards = []
    for p in range(4):
        team = p // 2
        slot_types = [0, 1, 3, 2, 4, 5, 3, 2, 1]
        for s in range(9):
            want = slot_types[s]
            pool = by_type.get(want) or by_type.get(3) or list(records.values())
            rec = pool[(p * 9 + s) % len(pool)]
            c = LiveCard(b, rec, p, s, x=2 + (s % 4), y=2 + (s // 4),
                         facing=(p + s) & 3)
            c.power = c.cur_ap
            if s == 0:
                b.players[p].sc = c
            else:
                b.players[p].board[s - 1] = c
            c.status.append(StatusSlot(0x1c if s % 2 else 0x05, src_card=c.instance_id))
            cards.append(c)
    return b, cards


def selftest(only_mode=None):
    raw = carddb.load(False)
    recs = {}
    for i in range(carddb.N):
        o = i * carddb.STRIDE
        if o + carddb.STRIDE > len(raw):
            break
        r = Record(raw[o:o + carddb.STRIDE])
        recs[r.id] = r
    b, live = _build_synthetic_battle(recs)

    n_slots = 0
    mags, conds, modes = {}, {}, {}
    mag_dice = 0
    errors = []
    mode_uses = {}
    for rec in recs.values():
        for si, s in enumerate(rec.slots):
            n_slots += 1
            modes[s.target_mode] = modes.get(s.target_mode, 0) + 1
            mags[s.mag] = mags.get(s.mag, 0) + 1
            conds[s.cond] = conds.get(s.cond, 0) + 1
            varfn = lambda name: 7 if name in ('d', 'dc') else 3
            try:
                v, dice = eval_magnitude(s.mag, varfn)
                if dice:
                    mag_dice += 1
            except Exception as e:
                errors.append('magnitude %r: %s' % (s.mag, e))
            # condition: use the acting card as subject
            subj = live[(rec.id + si) % len(live)]
            cx = CondCtx(b, subject=subj, source=subj, other=subj,
                         plan=Plan(handle=subj.instance_id), dice=4, arg=4)
            try:
                eval_condition(s.cond, cx)
            except Exception as e:
                errors.append('condition %r: %s' % (s.cond, e))
            # targets
            mt = only_mode if only_mode is not None else s.target_mode
            plan = Plan(handle=subj.instance_id,
                        targets=[live[0].instance_id, live[1].instance_id])
            try:
                resolve_targets(b, subj, subj.instance_id, live[1].instance_id,
                                plan, mt)
            except Exception as e:
                errors.append('target mode %d: %s' % (mt, e))

    # exercise the master effect dispatcher over every in-use opcode x phase mask
    ops = sorted({s.eff for rec in recs.values() for s in rec.slots})
    active_ops = set()
    try:
        for op in ops:
            for mask in (1, 2, 4, 8, 0x10, 0x20, 0x40, 0x41):
                t = live[(op + mask) % len(live)]
                sl = StatusSlot(op, mag=(op % 7) - 3, src_card=t.instance_id)
                if apply_effect(b, sl, t, sl.mag, 0, op, mask, source=t):
                    active_ops.add(op)
    except Exception as e:
        errors.append('effect dispatch: %s' % e)

    # exercise the attack-power formula over every card, then the damage pipeline
    try:
        for i, c in enumerate(live):
            c.attack_mode = (i % 2) + 1        # 1 physical / 2 technique
            c.linked = live[(i + 3) % len(live):(i + 3) % len(live) + 1]
            c.owner_flag = 1 if c.record.type == 2 else 0
            compute_attack_power(b, c, broadcast=True)
        a = b.players[0].sc
        t = b.players[2].sc
        simulate_attack(b, a, t, defense=2, die1=3, die2=4, hits=2,
                        shield_pools={0: 0, 1: 5})
        resolve_interceptor(b, a, t, 3, 4)
    except Exception as e:
        errors.append('damage pipeline: %s' % e)

    print('=== PSO3 rules harness self-test ===')
    print('records: %d   ability slots: %d' % (len(recs), n_slots))
    print('distinct magnitudes: %d (%d dice-dependent slots)' % (len(mags), mag_dice))
    print('distinct conditions: %d' % len(conds))
    print('distinct target modes used: %d' % len(modes))
    unimplemented = sorted(m for m in modes if m != 0 and m not in _ALL_MODES)
    print('target modes outside the resolver switch: %s' % (unimplemented or 'none'))
    print('target-mode usage: %s' % dict(sorted(modes.items())))
    print('attack power: computed for %d live cards' % len(live))
    print('effect dispatcher: %d in-use opcodes x 8 phase masks (%d active, %d passive/no-op)'
          % (len(ops), len(active_ops), len(ops) - len(active_ops)))
    if errors:
        print('ERRORS: %d' % len(errors))
        for e in errors[:20]:
            print('   ' + e)
    else:
        print('errors: 0 (every shipped magnitude/condition/target parsed and run)')
    return 0 if not errors and not unimplemented else 1


_ALL_MODES = set([1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10,
                  0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A,
                  0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24,
                  0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E,
                  0x2F, 0x30, 0x31])


def demo():
    raw = carddb.load(False)
    recs = {}
    for i in range(carddb.N):
        o = i * carddb.STRIDE
        if o + carddb.STRIDE > len(raw):
            break
        r = Record(raw[o:o + carddb.STRIDE])
        recs[r.id] = r
    b, live = _build_synthetic_battle(recs)
    sc = b.players[0].sc
    # find a card with a real ability and play it from player 0's SC
    target = None
    for rec in recs.values():
        if rec.type == 4 and rec.slots:
            target = rec
            break
    if target is None:
        print('no action card found')
        return
    src = LiveCard(b, target, 0, 1, x=3, y=3, facing=0)
    b.players[0].board[0] = src
    for s in target.slots:
        cy = CondCtx(b, subject=src, source=src,
                     plan=Plan(handle=src.instance_id), dice=4, arg=4)
        v, dice = eval_magnitude(s.mag, lambda n: 7 if n in ('d', 'dc') else 3)
        tgts = resolve_targets(b, src, src.instance_id, sc.instance_id,
                               Plan(handle=src.instance_id), s.target_mode)
        print('card %d "%s" slot eff=0x%02x mag=%r=%d trig=0x%02x cond=%r=%s tgt=%r -> %d target(s)%s'
              % (target.id, target.name, s.eff, s.mag, v, s.trig, s.cond,
                 eval_condition(s.cond, cy), s.tgt, len(tgts),
                 ' (dice)' if dice else ''))
        for t in tgts:
            print('     -> card %d type %d owner %d slot %d' %
                  (t.record.id, t.record.type, t.owner, t.slot))


def attack_demo():
    """A hand-built attack through the damage/interception pipeline."""
    raw = carddb.load(False)
    recs = {}
    for i in range(carddb.N):
        o = i * carddb.STRIDE
        if o + carddb.STRIDE > len(raw):
            break
        r = Record(raw[o:o + carddb.STRIDE])
        recs[r.id] = r
    b, live = _build_synthetic_battle(recs)
    attacker = b.players[0].sc
    target = b.players[2].sc          # opposing team
    attacker.attack_mode = 1          # physical
    attacker.cur_ap = 12
    target.status.append(StatusSlot(OP_HALVE_BIG, mag=5))     # 'r': halve hits >=5
    pools = {0: 0, 1: 5}
    tgt, log = simulate_attack(b, attacker, target, defense=3, die1=2, die2=5,
                               hits=3, shield_pools=pools, use_formula=True)
    print('attack: %s (computed power %d) -> %s'
          % (attacker.record.name, attacker.power, tgt.record.name))
    print('  shield pools before/after: 5 -> %d' % pools[1])
    for hit, dmg, dead, note in log:
        print('  hit %d: damage=%d destroyed=%s%s' % (hit, dmg, dead,
              (' [%s]' % note) if note else ''))
    # interception example: give the target's team an interceptor with 'C' 0x43
    inter = b.players[3].board[0]
    inter.status.append(StatusSlot(OP_INTERCEPT_TEAM))
    itgt, _ = resolve_interceptor(b, attacker, target, 1, 1)
    print('interceptor chosen for (1,1): %s' % (itgt.record.name if itgt else None))


def unit_tests():
    """Assertions pinning the semantics verified from the decompiles, so a
    regression in the evaluators is caught. Run: python tools/rules.py --test"""
    ok = 0
    fails = []

    def eq(tag, got, want):
        nonlocal ok
        if got == want:
            ok += 1
        else:
            fails.append('%s: got %r want %r' % (tag, got, want))

    # magnitude: no precedence, left to right
    eq('1+2*3 no-precedence', eval_magnitude('1+2*3', lambda n: 0)[0], 9)
    eq('2*3+1', eval_magnitude('2*3+1', lambda n: 0)[0], 7)
    eq('10-2-3 left-to-right', eval_magnitude('10-2-3', lambda n: 0)[0], 5)
    # '//' = floor(a/b); 'd' = dice var
    eq('ddm//2 = floor(7/2)', eval_magnitude('ddm//2', lambda n: 7)[0], 3)
    # '/' = floor(a/b + 0.5)  (half-up)
    eq('hp/2 hp=5 -> 3', eval_magnitude('hp/2', lambda n: 5)[0], 3)
    eq('hp/2 hp=4 -> 2', eval_magnitude('hp/2', lambda n: 4)[0], 2)
    eq('tp//3 tp=7 -> 2', eval_magnitude('tp//3', lambda n: 7)[0], 2)
    eq('magnitude dice flag', eval_magnitude('d', lambda n: 1)[1], True)
    eq('magnitude no dice', eval_magnitude('hp', lambda n: 1)[1], False)
    eq('unknown ident ignored', eval_magnitude('zz9', lambda n: 5)[0], 9)

    # conditions
    class _Plan:
        handle = 0xFFFF
        targets = []
        slots = [-1] * 8
    b = Battle()

    def cx(**kw):
        kw.setdefault('plan', _Plan())
        return CondCtx(b, **kw)
    eq('n00 always true', eval_condition('n00', cx()), True)
    eq('d59 dice=4 false', eval_condition('d59', cx(dice=4)), False)
    eq('d59 dice=6 true', eval_condition('d59', cx(dice=6)), True)
    eq('i03 hp=3 true', eval_condition('i03', cx(subject=_hp(3))), True)
    eq('i03 hp=4 false', eval_condition('i03', cx(subject=_hp(4))), False)
    eq('h03 hp=3 true', eval_condition('h03', cx(subject=_hp(3))), True)
    eq('empty cond false', eval_condition('', cx()), False)

    # target mode 17 appends the source; effect 0x01 acts only under mask 1
    b2 = Battle()
    raw = b'\x00' * 0x128
    src = LiveCard(b2, Record(raw), 0, 1, x=2, y=2)
    b2.players[0].board[0] = src
    b2.players[0].sc = LiveCard(b2, Record(raw), 0, 0)
    got = resolve_targets(b2, src, src.instance_id, b2.players[0].sc.instance_id,
                          Plan(handle=src.instance_id), 17)
    eq('target mode 17 = source', got, [src])
    src.ap_bonus = 0
    apply_effect(b2, StatusSlot(0x01), src, 5, 0, 0x01, 1, source=src)
    eq('effect 0x01 mask1 AP+5', src.ap_bonus, 5)
    src.ap_bonus = 0
    apply_effect(b2, StatusSlot(0x01), src, 5, 0, 0x01, 4, source=src)
    eq('effect 0x01 mask4 ignored', src.ap_bonus, 0)

    # 0x0C/0x57 swap AP and TP (direct-state mask 4)
    src.cur_ap, src.cur_tp = 3, 8
    apply_effect(b2, StatusSlot(0x0C), src, 0, 0, 0x0C, 4, source=src)
    eq('effect 0x0C swaps AP/TP', (src.cur_ap, src.cur_tp), (8, 3))
    # 0x59 incoming power += only under mask 0x20
    src.incoming_power = 0
    apply_effect(b2, StatusSlot(0x59), src, 2, 0, 0x59, 0x20, source=src)
    eq('effect 0x59 mask0x20 incoming+2', src.incoming_power, 2)
    apply_effect(b2, StatusSlot(0x59), src, 2, 0, 0x59, 4, source=src)
    eq('effect 0x59 mask4 ignored', src.incoming_power, 2)
    # 0x5E grants invulnerability (flag 0x10 on the guard block)
    src.guard_flags = 0
    apply_effect(b2, StatusSlot(0x5E), src, 0, 0, 0x5E, 4, source=src)
    eq('effect 0x5E invuln flag', src.guard_flags & 0x10, 0x10)
    # 0x09 HP -= clamps at 0 (clamped magnitudes are [-99,99]); the invuln
    # flag set above would correctly block a mask-4 effect from another source,
    # so clear it to test the HP arithmetic itself.
    src.guard_flags = 0
    src.cur_hp, src.max_hp = 3, 10
    apply_effect(b2, StatusSlot(0x09), src, 5, 0, 0x09, 4, source=src)
    eq('effect 0x09 HP-5', src.cur_hp, 0)
    # 0x25 AP bonus -= (mask 1)
    src.ap_bonus = 4
    apply_effect(b2, StatusSlot(0x25), src, 2, 0, 0x25, 1, source=src)
    eq('effect 0x25 AP-2', src.ap_bonus, 2)
    # 0x04 sets final power only under mask 2
    src.power = 0
    apply_effect(b2, StatusSlot(0x04), src, 7, 0, 0x04, 2, source=src)
    eq('effect 0x04 mask2 final power', src.power, 7)

    # RefreshAllCards: the pending incoming-power channel (+0x163) is flushed
    # into damage for every card; a zero channel is skipped.
    bf = Battle()
    rawf = b'\x00' * 0x128
    atk = LiveCard(bf, Record(rawf), 0, 1)
    t1 = LiveCard(bf, Record(rawf), 0, 1)
    t2 = LiveCard(bf, Record(rawf), 0, 1)
    bf.players[0].sc, bf.players[0].board[0] = atk, t1
    bf.players[0].board[1] = t2
    t1.cur_hp = t1.max_hp = 10
    t2.cur_hp = t2.max_hp = 10
    t1.incoming_power = 5
    t2.incoming_power = 0
    flog = flush_incoming_power(bf, atk)
    eq('RefreshAllCards flushes pending incoming power', len(flog), 1)
    eq('RefreshAllCards damage applied', t1.cur_hp, 5)
    eq('RefreshAllCards zero channel skipped', t2.cur_hp, 10)
    eq('RefreshAllCards channel cleared', t1.incoming_power, 0)

    # dice: two draws, default 1..6, deterministic under a fixed stream
    eq('dice min with rand01=0', Dice(lambda: 0.0).roll_turn(), (1, 1))
    eq('dice max with rand01~1', Dice(lambda: 0.999).roll_turn(), (6, 6))
    # modifier 2 = +1 per die, then clamp to 9; plus_one hits d1 only
    eq('dice +1 modifier', Dice(lambda: 0.999).roll_turn(modifiers=(2,)), (7, 7))
    eq('dice plus-one d1', Dice(lambda: 0.999).roll_turn(plus_one=True), (7, 6))
    eq('dice swap', Dice(lambda: 0.0).roll_turn(swap=True), (1, 1))
    # a big team bonus still clamps at 9
    eq('dice clamp 9', Dice(lambda: 0.999).roll_turn(team_bonus=5), (9, 9))

    # AI LCG (PSO3_C runtime rand 0x80346500): state*0x41C64E6D+0x3039, >>16 &0x7FFF
    cr0 = CRand(0)
    eq('CRand seed 0 first draw', cr0.rand(), 0)
    eq('CRand seed 0 state', cr0.state, 0x3039)
    cr1 = CRand(1)
    eq('CRand seed 1 first draw', cr1.rand(), 16838)
    eq('CRand seed 1 state', cr1.state, 0x41C67EA6)
    ra, rb = CRand(7), CRand(7)
    eq('CRand deterministic', [ra.rand() for _ in range(5)],
       [rb.rand() for _ in range(5)])
    eq('CRand shuffled 1 = [0]', CRand(3).shuffled_indices(1), [0])
    eq('CRand shuffled 4 is a permutation',
       sorted(CRand(3).shuffled_indices(4)), [0, 1, 2, 3])
    # AI behaviour gate: weight is a percent chance (K1*rand < K2*weight)
    eq('weighted_roll 200 always', weighted_roll(200, lambda: 0.999), True)
    eq('weighted_roll 0 never', weighted_roll(0, lambda: 0.0), False)
    eq('weighted_roll -1 never', weighted_roll(-1, lambda: 0.0), False)
    eq('weighted_roll 50 boundary', (weighted_roll(50, lambda: 0.49),
                                     weighted_roll(50, lambda: 0.51)), (True, False))
    # AI roulette-wheel pick (total*rand01, first cumulative strictly exceeds)
    eq('weighted_pick empty total', weighted_pick([0, 0, 0], lambda: 0.0), 0)
    eq('weighted_pick only bucket 1', weighted_pick([0, 1, 0], lambda: 0.0), 1)
    eq('weighted_pick low roll', weighted_pick([1, 1], lambda: 0.0), 0)
    eq('weighted_pick high roll', weighted_pick([1, 1], lambda: 0.75), 1)

    # match-winner cascade
    b3 = Battle()
    for p in (0, 2):                          # team 0 and team 1
        b3.players[p].sc = LiveCard(b3, Record(raw), p, 0)
        b3.players[p].sc.cur_hp = 5
    b3.stats['sc_lost'] = [0, 1]
    eq('winner: fewer SC lost', determine_winner(b3), (0, 'fewer-sc-lost'))
    b3.stats['sc_lost'] = [0, 0]
    b3.players[2].sc.cur_hp = 2
    eq('winner: more SC hp', determine_winner(b3), (0, 'more-sc-hp'))
    b3.players[2].sc.cur_hp = 5
    b3.stats['kills'] = [1, 3]
    eq('winner: more kills', determine_winner(b3), (1, 'more-kills'))
    b3.stats['kills'] = [0, 0]
    b3.stats['damage'] = [9, 2]
    eq('winner: more damage', determine_winner(b3), (0, 'more-damage'))
    b3.stats['damage'] = [1, 1]
    eq('winner: tie -> dice', determine_winner(b3), (None, 'dice-off'))

    # range-source resolution: range id 0xd9 = Gifoie's pattern, -2 = hidden
    recs = load_records()
    br = Battle()
    br.load_records(recs)
    gifoie = LiveCard(br, recs[217], 0, 1, x=4, y=4, facing=0)
    other = LiveCard(br, recs[1], 0, 1, x=4, y=4, facing=0)
    br.players[0].board[0] = gifoie
    br.players[0].board[1] = other
    eq('range id 0xd9 resolves to Gifoie pattern',
       br.build_range_mask(other, 0xD9), br.build_range_mask(gifoie, 217))
    eq('range id -2 is hidden', br.build_range_mask(gifoie, -2), set())
    # template expansion: Savage Wolf (sel 1) = 1 cell, Gifoie (sel 4) = 8 cells,
    # a whole-field card (sel 6) = None
    sw = LiveCard(br, recs[89], 0, 1, x=4, y=4, facing=0)
    eq('range template 1 = single cell', len(br.build_range_mask(sw, 89, (4, 4)) or []), 1)
    eq('range template 4 = 8 cells', len(br.build_range_mask(gifoie, 217, (4, 4)) or []), 8)
    whole = next(r for r in recs.values() if r.range_sel == 6)
    cw = LiveCard(br, whole, 0, 1, x=4, y=4, facing=0)
    eq('range template 6 = whole field', br.build_range_mask(cw, whole.id, (4, 4)), None)
    br.players[0].assist_codes = [0x1D]              # Heavy Fog
    eq('Heavy Fog hides the range', br.build_range_mask(gifoie, 0xD9), set())
    br.players[0].assist_codes = []
    # assist list: scope 3 self / 4 team / 5 all, suppression codes 9/10,
    # priority ordering, disabled installer, and the team-scoped Update variant.
    ba = Battle()                                  # players 0,1 = team 0; 2,3 = team 1
    al = ba.assist_list
    al.set(0, 0x06, ASSIST_SCOPE_SELF)
    eq('assist scope 3 self (owner)', al.rebuild(0), [0x06])
    eq('assist scope 3 self (teammate)', al.rebuild(1), [])
    al.clear()
    al.set(0, 0x06, ASSIST_SCOPE_TEAM)
    eq('assist scope 4 team (teammate)', al.rebuild(1), [0x06])
    eq('assist scope 4 team (enemy)', al.rebuild(2), [])
    al.clear()
    al.set(0, 0x06, ASSIST_SCOPE_ALL)
    eq('assist scope 5 all', al.rebuild(3), [0x06])
    al.clear()
    al.set(0, 0x06, ASSIST_SCOPE_ALL)
    al.set(1, 0x1C, ASSIST_SCOPE_ALL)
    eq('assist priority order', al.rebuild(0), [0x06, 0x1C])
    al.set(2, 0x07, ASSIST_SCOPE_ALL, priority=-5)   # smaller key sorts first
    eq('assist priority key sorts first', al.rebuild(0), [0x07, 0x06, 0x1C])
    al.clear()
    al.set(0, 0x05, ASSIST_SCOPE_ALL)
    al.set(1, 9, ASSIST_SCOPE_TEAM)                  # Resistance -> suppress all
    eq('assist code 9 suppresses the whole list', al.rebuild(0), [])
    eq('assist suppression is immune-flagged', al.immune(0), True)
    al.clear()
    al.set(0, 10, ASSIST_SCOPE_SELF)                 # Independent -> suppress all
    eq('assist code 10 suppresses the whole list', al.rebuild(0), [])
    al.clear()
    al.set(0, 0x06, ASSIST_SCOPE_ALL, disabled=True)
    eq('assist disabled installer excluded', al.rebuild(0), [])
    al.clear()
    al.set(0, 0x06, ASSIST_SCOPE_TEAM)
    al.set(1, 0x1C, ASSIST_SCOPE_SELF)
    al.set(2, 0x36, ASSIST_SCOPE_ALL)
    eq('assist Update(team) = team+all only', al.update(0), [0x06, 0x36])
    eq('assist effect_code_at out of range is 0', (al.effect_code_at(0),
                                                   al.effect_code_at(9)), (0x06, 0))
    al.clear()
    ba.players[0].assist_codes = [0x1D]              # explicit override wins
    eq('assist explicit override beats manager', ba.assist_codes_of(0), [0x1D])
    ba.players[0].assist_codes = []

    # movement: allowance from record MV, ability 0x6A add / 0x40 override,
    # assist 0x1B (Stamina) -> 9 and assist 0x35 (Snail Pace) -> 1, cap 9.
    bm = Battle()
    mrec = next(r for r in load_records().values() if 2 < r.stat('mv')[1] < 8)
    c = LiveCard(bm, mrec, 0, 1, x=3, y=3)
    eq('move points = record MV', move_points(bm, c), mrec.stat('mv')[1])
    c.status.append(StatusSlot(0x6A, mag=2))
    eq('move points +0x6A', move_points(bm, c), mrec.stat('mv')[1] + 2)
    c.status.append(StatusSlot(0x40, mag=1))
    eq('move points 0x40 override', move_points(bm, c), 1)
    c.status = []
    bm.assist_list.set(0, 0x1B, ASSIST_SCOPE_SELF)
    eq('Stamina forces move 9', move_points(bm, c), 9)
    bm.assist_list.clear()
    bm.assist_list.set(0, 0x35, ASSIST_SCOPE_SELF)
    eq('Snail Pace forces move 1', move_points(bm, c), 1)
    bm.assist_list.clear()

    # movement range: outer ring blocked, 4-connected diamond, occupancy blocks
    eq('board outer ring impassable', (square_passable(bm, 0, 3),
                                       square_passable(bm, 3, 0)), (False, False))
    bm2 = Battle(width=7, height=7)
    m2 = LiveCard(bm2, mrec, 0, 1, x=3, y=3)
    eq('move range radius 1 = 4', len(movement_range(bm2, m2, allow=1)), 4)
    eq('move range radius 2 = 12', len(movement_range(bm2, m2, allow=2)), 12)
    m2b = LiveCard(bm2, mrec, 1, 1, x=2, y=3)        # occupy a neighbour
    bm2.players[1].board[0] = m2b
    eq('occupancy blocks a square', len(movement_range(bm2, m2, allow=1)), 3)
    eq('pass-through ignores occupancy',
       len(movement_range(bm2, m2, allow=1, pass_through=True)), 4)

    # faithful flood: occupied squares are traversed but not destinations, and
    # the per-step status cost is applied (0x15 -> +1)
    bf = Battle(width=7, height=7)
    mfl = LiveCard(bf, mrec, 0, 1, x=3, y=3)
    eq('flood radius 1 = 4', len(pathfind_flood(bf, mfl, allow=1)), 4)
    eq('flood radius 2 = 12', len(pathfind_flood(bf, mfl, allow=2)), 12)
    occ = LiveCard(bf, mrec, 1, 1, x=2, y=3)
    bf.players[1].board[0] = occ
    eq('flood occupied blocks (no enter)', len(pathfind_flood(bf, mfl, allow=1)), 3)
    eq('flood occupied traversed not marked',
       len(pathfind_flood(bf, mfl, allow=1, enter_occupied=True, pass_through=True)), 3)
    bf.players[1].board[0] = None
    mfl.status = [StatusSlot(0x15)]
    eq('flood step cost blocks', len(pathfind_flood(bf, mfl, allow=1, budget=1)), 0)
    eq('flood step cost with budget', len(pathfind_flood(bf, mfl, allow=1, budget=2)), 4)
    mfl.status = []
    # pass-through / enter-occupied abilities (0x24 / 0x27)
    zrec = Record(b'\x00' * 0x128)
    mp = LiveCard(bf, zrec, 0, 1)
    eq('pass-through off by default', has_pass_through(bf, mp), False)
    mp.status = [StatusSlot(0x24)]
    eq('pass-through via ability 0x24', has_pass_through(bf, mp), True)
    mp.status = [StatusSlot(0x27)]
    eq('0x27 = enter-occupied, not pass-through',
       (can_enter_occupied(bf, mp), has_pass_through(bf, mp)), (True, False))
    mp.status = []
    # home edge -> inward step and the start pose on the edge
    eq('home edge steps', (home_edge_to_step(0), home_edge_to_step(1),
                           home_edge_to_step(2), home_edge_to_step(3)),
       ((1, 0), (0, -1), (-1, 0), (0, 1)))
    eq('start pose edge 0', player_start_pose(6, 10, 0), ((1, 0), 3))
    eq('start pose edge 1', player_start_pose(6, 10, 1), ((0, 1), 7))
    eq('start pose edge 2', player_start_pose(6, 10, 2), ((4, 0), 3))
    eq('start pose edge 3', player_start_pose(6, 10, 3), ((0, 8), 7))

    # pathfind step cost: status slots 0x12 -> 0, 0x15 -> +1, 0x28 -> *mag
    eq('step cost base', pathfind_step_cost(c, 3), 3)
    c.status = [StatusSlot(0x15)]
    eq('step cost 0x15 +1', pathfind_step_cost(c, 3), 4)
    c.status = [StatusSlot(0x12)]
    eq('step cost 0x12 -> 0 (+extra)', pathfind_step_cost(c, 3, extra=2), 2)
    c.status = [StatusSlot(0x28, mag=2)]
    eq('step cost 0x28 x2', pathfind_step_cost(c, 3), 6)
    eq('step cost clamp 99', pathfind_step_cost(c, 60), 99)
    c.status = []

    print('unit tests: %d passed, %d failed' % (ok, len(fails)))
    for f in fails:
        print('  FAIL ' + f)
    return 0 if not fails else 1


def _hp(v):
    c = LiveCard(Battle(), Record(b'\x00' * 0x128), 0, 1)
    c.cur_hp = v
    c.max_hp = max(v, 1)
    return c


def main():
    try:
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    except Exception:
        pass
    if '--test' in sys.argv:
        sys.exit(unit_tests())
    if '--demo' in sys.argv:
        demo()
        return
    if '--attack' in sys.argv:
        attack_demo()
        return
    only = None
    if '--mode' in sys.argv:
        only = int(sys.argv[sys.argv.index('--mode') + 1], 0)
    sys.exit(selftest(only))


if __name__ == '__main__':
    main()
