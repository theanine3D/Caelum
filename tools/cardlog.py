"""Check the readable core's hit rule against the game's own hits (session 27).

    python tools/cardlog.py <cardlog file> [...] [-v] [--pool-hooked]

--pool-hooked: the logs come from an exe with the T hook although they have no 'V 2' header
(written between the hook and the header) - no T line then means no pool use.

Reads PSO_CARDLOG logs (pso_recomp host.c; `$env:PSO_CARDLOG=<file>` before
tools/recomp_run.ps1):
  S <frame> <server> <turn> <phase> <team> <state>      server fields that changed
  P <frame> <player> <flags +0x248> <team +0x48>         player fields that changed
  C <frame> <player> <slot> <card> <0x200 bytes hex>     a live card that changed (SC = slot 0)
  X <frame> <player> <slot>                              the slot emptied
  M <frame> <card> <raw damage> <attacker inst> <server> <pool team 0> <pool team 1> <0x200 bytes>
      one hit: PSO3_Card_ApplyOneHit entering PSO3_Combat_ApplyDamageModifiers - the target's
      state and the damage before modifiers, shields and the no-damage guard
  E <frame> <0x20 bytes>                                 every PSO3_Battle_SendEventPacket packet
  D <frame> <player> <31 card ids>                       the player's deck (handle slot -> card id)
  L <frame> <player> <count> <codes>                     the player's assist list (PSO3_AssistList_Rebuild)
      whenever it changes; older logs have R <frame> <player> / A <frame> <count> <codes> instead

For every M line the core's pso_apply_damage_modifiers + pso_apply_one_hit (pso_hit_cli,
core/hit_cli.c) run on the logged inputs; the result is compared with the HP the game left on
the card - the card's next state in file order (its next M line or C line). Card fields:
+0x1C max HP, +0x20 HP, +0x44 team, +0x50 flags, +0xCC 9 status slots (opcode +0, param +8),
+0x164 the guard word PSO3_BitSet_Test(card+0x15C, m) reads (bit 0x10 = no damage).

  T <frame> <team>                                       PSO3_Battle_ComputeTeamCounter - in
      ApplyOneHit only when the target's assists include effect 0x2D: the team pool absorbs

Checks: core_hit_matches_game (HP after the hit), zero_hp_destroyed (a card that leaves the
board at 0 HP carries flag 0x2). The core's pso_apply_one_hit takes the pool as its `shields`
argument, so the caller must pass it only when effect 0x2D is active (the pool at server
+0x1B68 + 4 x team is non-zero at other times too); logs without T lines cannot tell, and
their hits on a team with a non-zero pool are counted as pool_use_unknown, not checked.
The frame-level view cannot see +0x1F2 / flag 0x4: the game
sets them in PSO3_Card_ApplyOneHit and clears them again within the same server step.
"""
import os
import struct
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def find_cli():
    for build in ('build_o1s', 'build', 'build_o1'):
        for name in ('pso_hit_cli.exe', 'pso_hit_cli'):
            p = os.path.join(ROOT, 'caelum', build, name)
            if os.path.exists(p):
                return p
    return None


def s32(b, o): return struct.unpack_from('>i', b, o)[0]
def u32(b, o): return struct.unpack_from('>I', b, o)[0]
def u16(b, o): return struct.unpack_from('>H', b, o)[0]
def s16(b, o): return struct.unpack_from('>h', b, o)[0]


def statuses(b):
    return [(b[0xCC + 0x10 * i], s16(b, 0xCC + 0x10 * i + 8)) for i in range(9) if b[0xCC + 0x10 * i]]


def desc(b):
    return 'card %d inst %04X hp %d/%d flags %X guard %X status %s' % (
        u16(b, 0x30), u16(b, 0x32), s32(b, 0x20), s32(b, 0x1C), u32(b, 0x50), u32(b, 0x164),
        ' '.join('%02X:%d' % s for s in statuses(b)) or '-')


def read(path):
    """[(kind, frame, fields...)] in file order; C/M carry (card addr, bytes)."""
    out = []
    for line in open(path, encoding='ascii', errors='replace'):
        t = line.split()
        if len(t) == 2 and t[0] == 'V':          # the header: 'V 2' = the exe logs T lines
            out.append(('V', int(t[1])))
            continue
        if len(t) < 3:
            continue
        if t[0] == 'D':
            out.append(('D', int(t[1]), int(t[2]), [int(x) for x in t[3:]]))
            continue
        if t[0] == 'C':
            out.append(('C', int(t[1]), int(t[2]), int(t[3]), int(t[4], 16), bytes.fromhex(t[5])))
        elif t[0] == 'X':
            out.append(('X', int(t[1]), int(t[2]), int(t[3])))
        elif t[0] == 'T':
            out.append(('T', int(t[1]), int(t[2])))
        elif t[0] == 'R':
            out.append(('R', int(t[1]), int(t[2])))                  # frame, player (assist list rebuilt)
        elif t[0] == 'A':
            out.append(('A', int(t[1]), [int(x) for x in t[3:]]))    # frame, the list's effect codes
        elif t[0] == 'L':
            out.append(('L', int(t[1]), int(t[2]), [int(x) for x in t[4:]]))   # frame, player, codes
        elif t[0] == 'S' and len(t) >= 7:
            out.append(('S', int(t[1]), int(t[3]), int(t[4])))      # frame, turn, phase
        elif t[0] == 'M' and len(t) >= 9:
            out.append(('M', int(t[1]), int(t[2], 16), int(t[3]), int(t[4], 16), int(t[6]), int(t[7]),
                        bytes.fromhex(t[8])))
    return out


def check(path, cli, verbose, totals, fails, pool_hooked=False):
    ev = read(path)
    # a log from an exe with the T hook: a 'V 2' header, or --pool-hooked on the command line
    has_t = pool_hooked or any(e[0] in ('T', 'V') for e in ev)
    hits = []                                   # (event index, M event)
    slots = {}
    for i, e in enumerate(ev):
        if e[0] == 'M':
            hits.append((i, e))
        elif e[0] == 'C':
            slots[(e[2], e[3])] = e
        elif e[0] == 'X':
            old = slots.pop((e[2], e[3]), None)
            if old and s32(old[5], 0x20) == 0:
                ok = u32(old[5], 0x50) & 2 != 0
                totals['zero_hp_destroyed'][0 if ok else 1] += 1
                if not ok:
                    fails.append('zero_hp_destroyed %s frame %d: %s' % (path, e[1], desc(old[5])))
    lines, games, descs = [], [], []
    for i, m in hits:
        addr, b = m[2], m[7]
        after = None
        for e in ev[i + 1:]:
            if e[0] == 'M' and e[2] == addr:
                after = s32(e[7], 0x20); break
            if e[0] == 'C' and e[4] == addr:
                after = s32(e[5], 0x20); break
        if after is None:
            continue
        team = u32(b, 0x44) & 1
        st = statuses(b)
        # the team pool absorbs only when the game ran the 0x2D path (a T line before the next hit)
        used = False
        for e in ev[i + 1:]:
            if e[0] == 'M':
                break
            if e[0] == 'T':
                used = True; break
        if not has_t and (m[5 + team] > 0):
            totals['pool_use_unknown'][0] += 1
            continue
        lines.append('H %d %d %d %d %X %X %d %s' % (s32(b, 0x20), s32(b, 0x1C), m[3], m[5 + team] if used else 0,
                                                   u32(b, 0x50), u32(b, 0x164), len(st),
                                                   ' '.join('%d %d' % s for s in st)))
        games.append(after)
        descs.append('frame %d: %s raw %d from %04X, pools %d/%d' % (m[1], desc(b), m[3], m[4], m[5], m[6]))
    if not lines:
        return 0
    out = subprocess.run([cli], input='\n'.join(lines) + '\n', capture_output=True, text=True).stdout.split('\n')
    for k, want in enumerate(games):
        dealt, got = (int(x) for x in out[k].split())
        ok = got == want
        totals['core_hit_matches_game'][0 if ok else 1] += 1
        if verbose or not ok:
            msg = '%s -> game hp %d, core hp %d (dealt %d)' % (descs[k], want, got, dealt)
            if ok:
                print('  hit ' + msg)
            else:
                fails.append('core_hit_matches_game %s %s' % (os.path.basename(path), msg))
    return len(lines)


def status_check(path, cli, verbose, totals, fails):
    """The status-slot countdown (pso_status_next_duration) at each turn start: every finite
    duration (1..98) on a live card when the server's turn advances must, by the next server
    change, be the core's next duration (condition assumed to hold) - or the slot gone when that
    is 0. Slots the game clears for another reason (the card destroyed/removed) are skipped."""
    state, lines, want, descs = {}, [], [], []
    pending, turn = None, None
    ev = read(path)

    def settle():
        for inst, i, op, d, f in pending:
            b = state.get(inst)
            if b is None or u32(b, 0x50) & 2:
                continue
            nop, nd = b[0xCC + 16 * i], b[0xCD + 16 * i]
            got = nd if nop == op else (0 if nop == 0 else None)
            if got is None:
                continue                        # the slot was reused by another status
            lines.append('S %d 1' % d)
            want.append(got)
            descs.append('frame %d: card inst %04X slot %d status %02X duration %d' % (f, inst, i, op, d))

    for e in ev:
        if e[0] == 'C':
            state[u16(e[5], 0x32)] = e[5]
        elif e[0] == 'S':
            if pending is not None:
                settle()
                pending = None
            if turn is not None and e[2] == turn + 1:
                pending = [(inst, i, b[0xCC + 16 * i], b[0xCD + 16 * i], e[1])
                           for inst, b in state.items() for i in range(9)
                           if b[0xCC + 16 * i] and 1 <= b[0xCD + 16 * i] < 99 and not u32(b, 0x50) & 2]
            turn = e[2]
    if not lines:
        return 0
    out = subprocess.run([cli], input='\n'.join(lines) + '\n', capture_output=True, text=True).stdout.split('\n')
    for k, w in enumerate(want):
        got = int(out[k])
        ok = got == w
        totals['core_status_countdown'][0 if ok else 1] += 1
        if not ok:
            fails.append('core_status_countdown %s %s -> game %d, core %d' % (os.path.basename(path), descs[k], w, got))
        elif verbose:
            print('  status %s -> %d' % (descs[k], w))
    return len(lines)


def main(argv):
    verbose = '-v' in argv
    pool_hooked = '--pool-hooked' in argv
    paths = [a for a in argv if not a.startswith('-')]
    if not paths:
        print(__doc__)
        return 2
    cli = find_cli()
    if not cli:
        print('SKIP: pso_hit_cli not built (cmake --build caelum/build_o1s --target pso_hit_cli)')
        return 0
    totals = {'core_hit_matches_game': [0, 0], 'zero_hp_destroyed': [0, 0], 'pool_use_unknown': [0, 0],
              'core_attack_totals_match': [0, 0], 'core_status_countdown': [0, 0], 'timing_skipped': [0, 0]}
    fails, n = [], 0
    for p in paths:
        n += check(p, cli, verbose, totals, fails, pool_hooked)
    db = _db()
    for p in paths:
        power_check(p, cli, db, verbose, totals, fails)
        status_check(p, cli, verbose, totals, fails)
    print('cardlog: %d log(s), %d hits' % (len(paths), n))
    for name, (ok, bad) in sorted(totals.items()):
        print('  %-24s %4d pass %3d fail' % (name, ok, bad))
    for line in fails[:40]:
        print('  fail ' + line)
    return 1 if fails else 0


def _db():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import carddb
    return {c['id']: c for c in carddb.parse(carddb.load(False))}


def _stat(v):
    """carddb stat = mode*1000 + value -> the value byte the game unpacks (rules.unpack_stat:
    999 = variable = 0, mode 3 = negative). The old reading here made 999 a -1, which the Hero
    card logs exposed (card 142 Assault linked to an item: the game added 0, this added -1)."""
    import rules
    return rules.unpack_stat(v)[1]


def s8(b, o):
    return b[o] - 256 if b[o] > 127 else b[o]


def power_check(path, cli, db, verbose, totals, fails):
    """Steps 1-4 of PSO3_Card_ComputeAttackPower (the stat totals) on each attacker state logged
    right after its attack (card+0x50 gained 0x200): the core's stat mode + Mag support +
    pso_attack_totals vs the totals the game stored at +0x5C/+0x5D."""
    state, lines, want, descs, decks, at_tot = {}, [], [], [], {}, {}
    ev = read(path)
    if not any(e[0] == 'D' for e in ev):
        return 0          # linked cards are deck handles: only logs with D lines can resolve them
    for e in ev:
        if e[0] == 'D':
            decks[e[2]] = e[3]
            continue
        if e[0] == 'X':
            state.pop((e[2], e[3]), None)
            continue
        if e[0] != 'C':
            continue
        key, b = (e[2], e[3]), e[5]
        old = state.get(key)
        state[key] = b
        # the card's stats as they were when the game last (re)computed its totals: an effect can
        # change AP/TP afterwards (Arkz ch.5, frame 227507: AP 5 -> 6 after the total 8 = 5 + 3)
        if old is None or old[0x5C:0x60] != b[0x5C:0x60] or old[0x7B] != b[0x7B]:
            at_tot[key] = b
        # A resumed log can begin with an attack flag left over from an earlier attack.
        # Without a preceding state we did not observe the flag being gained; its cached
        # totals can legitimately predate the current owner stats or attached cards.
        if old is None:
            if u32(b, 0x50) & 0x200:
                totals['timing_skipped'][0] += 1
            continue
        if not (u32(b, 0x50) & 0x200) or u32(old, 0x50) & 0x200:
            continue
        rec = db.get(u16(b, 0x30))
        if rec is None:
            continue
        # linked/attached cards (+0x64, count +0x74) are handles (player << 8 | deck slot); the game
        # resolves them through the owner's deck (PSO3_Card_ResolveEffectiveCardId)
        linked = []
        for i in range(max(0, s8(b, 0x74))):
            h = struct.unpack_from('>h', b, 0x64 + 2 * i)[0]
            dk = decks.get(h >> 8)
            linked.append(db.get(dk[h & 0xFF]) if dk and 0 <= (h & 0xFF) < len(dk) else None)
        if None in linked:
            continue
        def mag_list(player, r):
            out = []
            if r['type'] in (0, 1):
                for (p, k), cb in state.items():
                    cr = db.get(u16(cb, 0x30))
                    if p == player and k > 0 and cr and cr['species'] == 0x17 and not u32(cb, 0x50) & 2:
                        out.append((s32(cb, 0x20), s16(cb, 0x1D8), s16(cb, 0x1DA)))
            return out
        mags = mag_list(key[0], rec)
        own = (0, 0, 0, 0, 0)
        if rec['type'] == 2 and u32(b, 0x38):
            # an item adds its owning SC's totals, which the game RECOMPUTES first with recurse = 1
            # (the SC's own linked cards left out) - the stored SC totals may include them, so the
            # core computes the owner's totals here too; the SC's bonuses are taken as stored
            sc = state.get((key[0], 0))
            sr = db.get(u16(sc, 0x30)) if sc is not None else None
            if sr is None:
                continue
            sm = mag_list(key[0], sr)
            sops = [op for op, _ in statuses(sc)]
            sline = 'P %d %d %d %d %s 0 0 %d %s 0 0 0 0 0 %d %d %d' % (
                s32(sc, 0x20), s16(sc, 0x1D8), s16(sc, 0x1DA), len(sops), ' '.join(map(str, sops)), len(sm),
                ' '.join('%d %d %d' % m for m in sm), u32(sc, 0x80), s8(sc, 0x5C), s8(sc, 0x5D))
            so = subprocess.run([cli], input=sline + '\n', capture_output=True, text=True).stdout.split()
            own = (1, int(so[0]), int(so[1]), s8(sc, 0x5E), s8(sc, 0x7B))
        # compare only when the stats did not change between the totals' (re)computation and now -
        # otherwise the logged stats are not the ones the game used (either snapshot can be wrong)
        sb = at_tot.get(key, b)
        stats = lambda x: (s32(x, 0x20), s16(x, 0x1D8), s16(x, 0x1DA), statuses(x))
        if stats(sb) != stats(b):
            totals['timing_skipped'][0] += 1
            continue
        ops = [op for op, _ in statuses(sb)]
        lines.append('P %d %d %d %d %s %d %d %d %s %d %d %d %d %d %d %d %d' % (
            s32(sb, 0x20), s16(sb, 0x1D8), s16(sb, 0x1DA), len(ops), ' '.join(map(str, ops)),
            sum(_stat(c['ap']) for c in linked), sum(_stat(c['tp']) for c in linked), len(mags),
            ' '.join('%d %d %d' % m for m in mags), own[0], own[1], own[2], own[3], own[4],
            u32(b, 0x80), s8(b, 0x5C), s8(b, 0x5D)))
        want.append((s8(b, 0x5C), s8(b, 0x5D)))
        descs.append('frame %d: %s ap %d tp %d linked %s mags %d owner %s' % (
            e[1], desc(sb), s16(sb, 0x1D8), s16(sb, 0x1DA), [c['id'] for c in linked], len(mags), own))
    if not lines:
        return 0
    out = subprocess.run([cli], input='\n'.join(lines) + '\n', capture_output=True, text=True).stdout.split('\n')
    for k, w in enumerate(want):
        got = tuple(int(x) for x in out[k].split())
        ok = got == w
        totals['core_attack_totals_match'][0 if ok else 1] += 1
        if not ok:
            fails.append('core_attack_totals_match %s %s -> game totals %s, core %s' % (
                os.path.basename(path), descs[k], w, got))
        elif verbose:
            print('  totals %s -> %s' % (descs[k], w))
    return len(lines)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
