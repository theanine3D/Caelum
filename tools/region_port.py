"""region_port.py - make the other game build's copy of the hand-written source tree.

The runtime / port / core sources hold PAL (GPSP8P) addresses. For another build (NTSC-U) this tool copies
caelum/{runtime,port,core} to caelum/<build>_src/ and rewrites every 0x8xxxxxxx literal through the maps made by
tools/dol_align.py (functions) and the data-address pairs derived from the aligned code (tools/dol_dataalign.py).
See pso_ep3_ntsc_support_plan.md, phase 3.1.

    python tools/region_port.py --to ntsc [--pal A.dol] [--ntsc B.dol] [--align region_maps/pal_to_ntsc_funcs.json]

Rules (conservative; anything not provable goes to region_maps/<build>_manual.txt instead of being guessed):
  * below 0x8000C000 (low-memory globals) and above the end of the game's BSS (heap, arena): unchanged
  * inside text: the containing function must exist in both builds with the same length (map class same/consts);
    new = NTSC function start + offset
  * inside data / bss / sdata: an exact address pair seen in aligned code, or an address bracketed by two pairs
    with the same shift (region_maps/pal_to_ntsc_data.json caches the pairs)
  * region_maps/<build>_overrides.json {"0xPAL": "0xNEW" | "same"} decides the rest by hand (range constants, ...)
Comments (text after /* or //, and lines starting with * ) are left alone. Unresolved literals stay PAL in the
output and are listed, so the NTSC build refuses nothing but the list says what is wrong."""
import argparse, bisect, collections, json, os, re, shutil, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from dol import Dol
from dol_dataalign import consts

PAL_DOL = os.path.join(ROOT, 'pso_ep3_extracted', 'PsoV3.dol')
LITERAL = re.compile(r'(?<![0-9A-Za-z_])0x(8[0-9A-Fa-f]{7})([uUlL]*)(?![0-9A-Za-z_])')
TEXT_EXT = ('.c', '.h', '.inc', '.cpp', '.rows')
SKIP_DIRS = {'_split_done', 'draft', '__pycache__'}
SERVER_LO, SERVER_HI = 0xDDC, 0x2100     # battle server object: every field from 0xDDC up is 4 bytes lower in the NTSC build
# PAL functions whose port source carries an #if PSO_THIS_BUILD == PSO_BUILD_NTSC variant (compiled into the NTSC build): not blocked
PORTED_FOR_NTSC = {
    0x8023792C,   # PSO3_Card_ApplyOneHit (port/rules/damage.c): #if PSO_BUILD_NTSC variant
    0x8000E8D8,   # PSO3_Video_IsModeFlag (sound.c): NTSC body is `li r3, 0`
    0x802E6CE0,   # PSO3_AePackage_CreateForLang (ae.c): NTSC has no out-of-range language fallback
    0x8014AECC,   # PSO3_Scene_SessionTick (scene.c): NTSC does not call the nop stub
    0x8000E4CC,   # memmove: only the data table after the code differs (the extent of the "function" includes it)
    0x80384BB4,   # Nj_SetProjection: same instructions, only address immediates (translated)
    0x80391318, 0x8038B558, 0x80251B98, 0x8038B834,   # Nj_Load2DScreenMatrix / Nj_ApplyViewport / Gx_SetupScreenQuadState / Nj_InitGX (NJ_SCREEN_VIEW_H_OFF, yscale)
    0x800A13F4,   # Gx_DrawFramebufferTexQuad_Thunk: different NTSC routine, #if variant
    0x802150B4,   # TCAeFrmOneLine_Update: NTSC always 30 frames per tick
    0x800C23D0,   # TLobbySoccerBall_Render: only translated constants differ
    0x800FA8C0,   # MemCard_OpenByName: NTSC has no game-code exclusion test
    0x801BB610,   # Title_Setup: NTSC constructs the Ae package directly
    0x8004C470,   # Disc_DrawStatusScreen: NTSC reads the message rows from the data table
    0x80193408,   # TMovie_Create: NTSC extra movie-name flag, ctor arg 1
}
# ports whose NTSC body differs in small immediates only (ids): {PAL function: C name}; region_consts.py rewrites the NTSC copy
CONST_PORTS = {0x80214818: (['port_TCAeFrmDice_Update'], {0x2AC: 0x2AF, 0x2AE: 0x2B1, 0x2B0: 0x2B3, 0x2B2: 0x2B5, 0x2B4: 0x2B7}),
               0x80215608: ['port_TCAeFrmPhase_Update'], 0x8030C504: ['port_TCardAeFrmRenderer_Update'],
               0x802B5960: ['port_TCAeLayTurn_Update', 'turn_name']}
HEAP_START = 0x80586000          # above the PAL BSS end (0x805856A4); same in the other builds


class Maps:
    def __init__(self, pal, ntsc, align, over, cache):
        self.A, self.B = Dol(pal), Dol(ntsc)
        self.func = {int(k, 16): (int(v[0], 16), v[1]) for k, v in json.load(open(align)).items()}
        self.fstarts = sorted(self.func)
        self.afuncs = self.A.funcs
        self.over = {int(k, 16): (None if v == 'same' else int(v, 16)) for k, v in over.items()}
        self.text = [(a, a + s) for a, o, s in self.A.text]
        self.ra, self.rb = self.A.detect_sda(), self.B.detect_sda()      # (r13, r2) of each build
        self.review = set()          # function starts mapped although the NTSC body differs
        self.pairs = self._pairs(cache)
        self.keys = sorted(self.pairs)

    def _pairs(self, cache):
        if os.path.exists(cache):
            return {int(k, 16): int(v, 16) for k, v in json.load(open(cache)).items()}
        ra, rb = self.A.detect_sda(), self.B.detect_sda()
        votes = collections.defaultdict(collections.Counter)
        for fa, (fb, cls) in self.func.items():
            if cls != 'consts':
                continue
            ea, eb = self.A.func_end(fa), self.B.func_end(fb)
            if ea - fa != eb - fb:
                continue
            ca, cb = consts(self.A, fa, ea, *ra), consts(self.B, fb, eb, *rb)
            if len(ca) != len(cb):
                continue
            for (i1, v1, _), (i2, v2, _) in zip(ca, cb):
                if i1 != i2:
                    break
                if v1 >= 0x80000000:
                    votes[v1][v2] += 1
        pairs = {}
        for v1, c in votes.items():
            (v2, n), = c.most_common(1)
            if n * 10 >= sum(c.values()) * 9:         # 90% agreement
                pairs[v1] = v2
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        json.dump({'%08x' % k: '%08x' % v for k, v in sorted(pairs.items())}, open(cache, 'w'))
        return pairs

    def offset_changed_funcs(self):
        """PAL functions (class consts) whose instructions differ in a 16-bit immediate that is not part of an absolute address:
        a struct field offset or a constant changed. A port written for the PAL body must not run for these.
        -> {function start: set of (PAL immediate, other-build immediate)}"""
        out = {}
        sx = lambda v: v - 0x10000 if v & 0x8000 else v
        for fa, (fb, cls) in self.func.items():
            if cls != 'consts':
                continue
            ea, eb = self.A.func_end(fa), self.B.func_end(fb)
            if ea - fa != eb - fb:
                continue
            ca = {i for i, _, _ in consts(self.A, fa, ea, *self.ra)} | {i for i, _, _ in consts(self.B, fb, eb, *self.rb)}
            oa, ob = self.A.a2f(fa), self.B.a2f(fb)
            for i in range((ea - fa) // 4):
                wa = struct.unpack_from('>I', self.A.B, oa + 4 * i)[0]
                wb = struct.unpack_from('>I', self.B.B, ob + 4 * i)[0]
                if wa == wb or (wa >> 26) in (18, 15) or i in ca or (wa >> 16) != (wb >> 16):
                    continue
                out.setdefault(fa, set()).add((sx(wa & 0xFFFF), sx(wb & 0xFFFF)))
        return out

    def in_text(self, v):
        return any(a <= v < b for a, b in self.text)

    def map(self, v):
        """-> (new address, None) or (None, reason)"""
        if v in self.over:
            n = self.over[v]
            return (v if n is None else n), None
        if v < 0x8000C000 or v >= HEAP_START:
            return v, None
        if self.in_text(v):
            i = bisect.bisect_right(self.afuncs, v) - 1
            f = self.afuncs[i]
            ent = self.func.get(f)
            if not ent:
                return None, 'in changed/unmatched function %08X' % f
            if ent[1] == 'changed':
                if v != f:
                    return None, 'inside changed function %08X (offset 0x%X)' % (f, v - f)
                self.review.add(v)
                return ent[0], None
            return ent[0] + (v - f), None
        if v in self.pairs:
            return self.pairs[v], None
        i = bisect.bisect_left(self.keys, v)
        if 0 < i < len(self.keys):
            lo, hi = self.keys[i - 1], self.keys[i]
            if self.pairs[lo] - lo == self.pairs[hi] - hi and hi - lo < 0x20000:
                return v + (self.pairs[lo] - lo), None
        return None, 'data address with no pair'


R13_MACROS = ('SD', 'SDA', 'R13', 'R13N', 'R13_ADDR')          # r13 + off  /  r13 - off (the ...N and _ADDR ones)
R2_MACROS = ('R2', 'R2N', 'R2F', 'SPA_K', 'PC_K')
SUB_MACROS = ('R13N', 'R13_ADDR', 'R2N', 'SPA_K', 'PC_K')
SDA_MACRO = re.compile(r'(?<![0-9A-Za-z_])(%s)\(\s*(-?)0x([0-9A-Fa-f]+)[uU]?\s*\)' % '|'.join(R13_MACROS + R2_MACROS))
SDA_EXPR = re.compile(r'(?<![0-9A-Za-z_])(GUEST_R2|0x80587340[uU]?|0x80581F20[uU]?)\s*([-+])\s*0x([0-9A-Fa-f]+)[uU]?(?![0-9A-Za-z_(])')


HELPER_DEF = re.compile(r'static\s+\w+\s+(\w+)\(\s*CPUState\*\s*\w+\s*,\s*(?:const\s+)?(?:s32|u32|int)\s+(\w+)\s*\)\s*\{[^;}]*?'
                        r'(GUEST_R2|0x80587340[uU]?|0x80581F20[uU]?)\s*([-+])\s*(?:\((?:u32|s32)\))?\s*\2\b')


def find_helpers(text):
    """functions of one file that take a small-data displacement: {name: (is_r13, subtract)}"""
    out = {}
    for mo in HELPER_DEF.finditer(text):
        out[mo.group(1)] = (mo.group(3).upper().startswith('0X80581F20'), mo.group(4) == '-')
    return out


def translate_sda(code, m, report, where, helpers=None):
    """Small-data displacements. `R2(off)`-style macros and `GUEST_R2 - 0x3EC8` / `0x80581F20u - 0x440Cu` expressions name a
    variable as base +- displacement. The PAL displacement is an absolute address; the same variable sits at another distance from
    the other build's r13 / r2, so the displacement is recomputed. Returns the text with the translated expressions as @@n@@
    placeholders (restored by the caller after the literal pass, so they are not translated twice) and the list of replacements."""
    done = []

    def put(text):
        done.append(text)
        return '@@%d@@' % (len(done) - 1)

    def conv(is_r13, add, off, what):
        base_a = m.ra[0] if is_r13 else m.ra[1]
        base_b = m.rb[0] if is_r13 else m.rb[1]
        absa = (base_a + off) if add else (base_a - off)
        n, why = m.map(absa & 0xFFFFFFFF)
        if n is None:
            report.append('%s: %s = 0x%08X  (%s)' % (where, what, absa & 0xFFFFFFFF, why))
            return None
        d = (n - base_b) if add else (base_b - n)
        if d != off:
            report_count[0] += 1
        return d

    def sub_macro(mo):
        name, neg, hx = mo.group(1), mo.group(2) == '-', int(mo.group(3), 16)
        off = -hx if neg else hx
        d = conv(name in R13_MACROS, name not in SUB_MACROS, off, mo.group(0))
        if d is None:
            return put(mo.group(0))
        return put('%s(%s0x%X)' % (name, '-' if d < 0 else '', abs(d)))

    def sub_expr(mo):
        base, op, hx = mo.group(1), mo.group(2), int(mo.group(3), 16)
        is_r13 = base.upper().startswith('0X80581F20')
        d = conv(is_r13, op == '+', hx, mo.group(0))
        if d is None:
            return put(mo.group(0))
        if base == 'GUEST_R2':
            nb = base
        else:
            nb = '0x%08XU' % (m.rb[0] if is_r13 else m.rb[1]) if base[-1] in 'uU' else '0x%08X' % (m.rb[0] if is_r13 else m.rb[1])
        add = op == '+'
        return put('%s %s 0x%X' % (nb, '+' if (d >= 0) == add else '-', abs(d)))
    if helpers:
        call = re.compile(r'(?<![0-9A-Za-z_])(%s)\(\s*(\w+)\s*,\s*(-?)0x([0-9A-Fa-f]+)[uU]?\s*\)' % '|'.join(map(re.escape, helpers)))

        def sub_call(mo):
            name, ctxn, neg, hx = mo.group(1), mo.group(2), mo.group(3) == '-', int(mo.group(4), 16)
            is_r13, subtract = helpers[name]
            d = conv(is_r13, not subtract, -hx if neg else hx, mo.group(0))
            if d is None:
                return put(mo.group(0))
            return put('%s(%s, %s0x%X)' % (name, ctxn, '-' if d < 0 else '', abs(d)))
        code = call.sub(sub_call, code)
    code = SDA_MACRO.sub(sub_macro, code)
    code = SDA_EXPR.sub(sub_expr, code)
    return code, done


def translate_line(line, m, report, where, helpers=None):
    cut = len(line)
    for tok in ('/*', '//'):
        k = line.find(tok)
        if k >= 0:
            cut = min(cut, k)
    if line.lstrip().startswith('*'):
        return line
    head, tail = line[:cut], line[cut:]

    def sub(mo):
        v = int(mo.group(1), 16)
        n, why = m.map(v)
        if n is None:
            report.append('%s: 0x%08X  (%s)' % (where, v, why))
            # an address that exists in no NTSC build: a use faults loudly and a port-table row never matches, instead of the
            # PAL value silently meaning another NTSC location
            return '0x8BAD%04X%s' % (v & 0xFFFF, mo.group(2))
        if n == v:
            return mo.group(0)
        report_count[0] += 1
        return '0x%08X%s' % (n, mo.group(2))
    head, done = translate_sda(head, m, report, where, helpers)
    head = LITERAL.sub(sub, head)
    head = re.sub(r'@@(\d+)@@', lambda mo: done[int(mo.group(1))], head)
    return head + tail


report_count = [0]


SERVER_ENUM = re.compile(r'(SERVER_\w+\s*=\s*)0x([0-9A-Fa-f]+)')


# battle-server offsets written as plain numbers (everything else goes through the layout.h SERVER_* names)
RAW_SERVER_SITES = [('port/rules/cond.c', '* 4 + 0x1B70)', '* 4 + 0x1B6C)')]


def remap_server_fields(text):
    """layout.h names the battle-server fields SERVER_*; from 0xDDC up they sit 4 bytes lower in the NTSC build"""
    def sub(mo):
        v = int(mo.group(2), 16)
        return mo.group(1) + ('0x%X' % (v - 4) if SERVER_LO <= v <= SERVER_HI else mo.group(0)[len(mo.group(1)):])
    return SERVER_ENUM.sub(sub, text)


def ntsc_branch_lines(lines):
    """flags per line: True inside the NTSC branch of `#if PSO_THIS_BUILD == PSO_BUILD_NTSC` (or the #else of `!= ...`). Addresses
    written there are already the other build's values and must not be translated again."""
    flags, stack = [], []        # per open #if: 'ntsc' (now in the NTSC branch), 'pal' (PAL branch of a build test), None (other)
    for l in lines:
        t = l.strip()
        if t.startswith('#if'):
            if 'PSO_THIS_BUILD == PSO_BUILD_NTSC' in t:
                stack.append('ntsc')
            elif 'PSO_THIS_BUILD != PSO_BUILD_NTSC' in t:
                stack.append('pal')
            else:
                stack.append(None)
        elif t.startswith('#else') and stack:
            if stack[-1] == 'ntsc':
                stack[-1] = 'pal'
            elif stack[-1] == 'pal':
                stack[-1] = 'ntsc'
        elif t.startswith('#endif') and stack:
            stack.pop()
        flags.append('ntsc' in stack)
    return flags


def translate_symbols(text, m, report):
    """game_symbols.c rows { 0x8000C000u, "name" }: translate the address, drop rows that cannot be mapped"""
    out, kept, dropped = [], 0, 0
    row = re.compile(r'^(\s*)\{ 0x(8[0-9A-Fa-f]{7})u, ("[^"]*") \},\s*$')
    rows = []
    for line in text.split('\n'):
        mo = row.match(line)
        if not mo:
            out.append(line)
            continue
        v = int(mo.group(2), 16)
        n, why = m.map(v)
        if n is None:
            dropped += 1
            continue
        rows.append((n, mo.group(3)))
        out.append(None)
    rows.sort()
    res = []
    placed = False
    for line in out:
        if line is None:
            if not placed:
                res += ['    { 0x%08Xu, %s },' % r for r in rows]
                placed = True
            continue
        res.append(line)
    return '\n'.join(res), len(rows), dropped


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--to', required=True, choices=['ntsc'])
    ap.add_argument('--pal', default=PAL_DOL)
    ap.add_argument('--ntsc', default=os.path.join(ROOT, 'pso_ep3_extracted_ntsc', 'PsoV3.dol'))
    ap.add_argument('--align', default=os.path.join(ROOT, 'region_maps', 'pal_to_ntsc_funcs.json'))
    a = ap.parse_args()
    over_path = os.path.join(ROOT, 'region_maps', a.to + '_overrides.json')
    over = json.load(open(over_path)) if os.path.exists(over_path) else {}
    m = Maps(a.pal, a.ntsc, a.align, over, os.path.join(ROOT, 'region_maps', 'pal_to_%s_data.json' % a.to))
    src = os.path.join(ROOT, 'caelum')
    dst = os.path.join(src, a.to + '_src')
    report, files, changed = [], 0, 0
    for d in ('runtime', 'port', 'core'):
        for dp, dn, fn in os.walk(os.path.join(src, d)):
            dn[:] = [x for x in dn if x not in SKIP_DIRS]
            for f in fn:
                s = os.path.join(dp, f)
                rel = os.path.relpath(s, src)
                t = os.path.join(dst, rel)
                os.makedirs(os.path.dirname(t), exist_ok=True)
                if not f.endswith(TEXT_EXT):
                    if not os.path.exists(t) or os.path.getmtime(s) > os.path.getmtime(t):
                        shutil.copy2(s, t)
                    continue
                raw = open(s, 'rb').read()
                text = raw.decode('utf-8', errors='surrogateescape')
                if rel.replace(os.sep, '/').startswith('port/generated/leaves_'):
                    continue                      # regenerated from the other build's code below (leafgen_region.py)
                if f in ('game_symbols.c',):
                    new, kept, dropped = translate_symbols(text, m, report)
                    new = new.replace('\r\n', '\n')
                    print('game_symbols.c: %d symbols kept, %d dropped' % (kept, dropped))
                    sym_count = kept
                elif f == 'fast_dispatch.h':
                    continue                      # regenerated for this build by gen_fast_dispatch.py
                else:
                    if rel.replace(os.sep, '/') == 'port/layout.h':
                        text = remap_server_fields(text)
                    helpers = find_helpers(text)
                    src_lines = text.split('\n')
                    ntsc_lines = ntsc_branch_lines(src_lines)
                    new = '\n'.join(l if ntsc_lines[i] else translate_line(l, m, report, '%s:%d' % (rel.replace(os.sep, '/'), i + 1), helpers)
                                    for i, l in enumerate(src_lines))
                for fix_rel, pal_text, new_text in RAW_SERVER_SITES:
                    if rel.replace(os.sep, '/') == fix_rel and pal_text in new:
                        new = new.replace(pal_text, new_text)
                files += 1
                nb = new.encode('utf-8', errors='surrogateescape')
                if not os.path.exists(t) or open(t, 'rb').read() != nb:
                    open(t, 'wb').write(nb)
                    changed += 1
    import leafgen_region
    kept, dropped = leafgen_region.generate(m, os.path.join(src, 'port', 'generated', 'leaves_table.inc'),
                                            os.path.join(dst, 'port', 'generated'))
    print('leaf ports: %d regenerated from the %s code, %d PAL leaf ports have no equivalent' % (kept, a.to.upper(), len(dropped)))
    # NTSC addresses whose body differs from the PAL one: no port written for the PAL body may be installed there
    import region_consts
    const_ok = set()
    for pf, cname in CONST_PORTS.items():
        if isinstance(cname, tuple):                       # (functions, explicit PAL -> NTSC id map)
            cname, mp = cname
            err = None
        else:
            mp, err = region_consts.immediate_map(m.A, m.B, pf, m.func[pf][0])
        if not err:
            where, err = region_consts.apply(dst, cname, mp)
        if err:
            print('const port %s stays blocked: %s' % (cname[0], err))
        else:
            const_ok.add(pf)
            print('const port %s: %d immediates remapped (%s)' % (cname[0], len(mp), ', '.join('0x%X>0x%X' % kv for kv in sorted(mp.items()))[:120]))
    blocked = [(m.func[pf][0], m.B.func_end(m.func[pf][0])) for pf in sorted(m.func)
               if m.func[pf][1] == 'changed' and pf not in PORTED_FOR_NTSC and pf not in const_ok]
    offs = m.offset_changed_funcs()
    server_only = {f for f, pairs in offs.items() if all(SERVER_LO <= a <= SERVER_HI and b == a - 4 for a, b in pairs)}
    offs = {f: p for f, p in offs.items() if f not in server_only and f not in const_ok and f not in PORTED_FOR_NTSC}
    print('%d functions only touch moved battle-server fields (remapped through layout.h, ports stay on)' % len(server_only))
    blocked += [(m.func[pf][0], m.B.func_end(m.func[pf][0])) for pf in sorted(offs)]
    with open(os.path.join(dst, 'port', 'port_blocklist.inc'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('/* GENERATED by tools/region_port.py: address ranges [lo, hi) of functions whose body differs from the PAL one (changed code,\n'
                 ' * or a struct field offset / constant that moved); port.c never installs a port written for the PAL body inside them */\n')
        for lo, hi in sorted(blocked):
            fh.write('0x%08Xu, 0x%08Xu,\n' % (lo, hi))
    print('port blocklist: %d changed + %d offset-changed functions' % (len(blocked) - len(offs), len(offs)))
    # symbol count in the header
    gh = os.path.join(dst, 'runtime', 'game_symbols.h')
    if os.path.exists(gh):
        h = open(gh, encoding='utf-8').read()
        h2 = re.sub(r'#define PSO_SYM_COUNT \d+u', '#define PSO_SYM_COUNT %du' % sym_count, h)
        h2 = re.sub(r'\d+ named addresses', '%d named addresses' % sym_count, h2)
        if h2 != h:
            open(gh, 'w', encoding='utf-8', newline='\n').write(h2)
    with open(os.path.join(ROOT, 'region_maps', a.to + '_review.txt'), 'w') as fh:
        fh.write('# PAL function starts used by hand code whose NTSC counterpart has a different body (check each): PAL -> NTSC\n')
        for v in sorted(m.review):
            fh.write('%08X -> %08X\n' % (v, m.func[v][0]))
    rp = os.path.join(ROOT, 'region_maps', a.to + '_manual.txt')
    uniq = collections.Counter(re.sub(r'^.*?: ', '', r) for r in report)
    with open(rp, 'w', encoding='utf-8') as fh:
        fh.write('# literals region_port.py could not translate (left as PAL values): file:line: value (reason)\n')
        for r in report:
            fh.write(r + '\n')
    print('%d text files read, %d rewritten, %d literals translated, %d unresolved (%d distinct) -> %s'
          % (files, changed, report_count[0], len(report), len(uniq), rp))


if __name__ == '__main__':
    main()
