"""port_globals.py - readable ports, cleanup Phase 2b (pso_ep3_port_readability_plan.md): names for the game's global
variables in the port sources. Pure token replacement: the compiled code stays byte-identical.

    python tools/port_globals.py            report
    python tools/port_globals.py --apply    add the names to caelum/port/generated/guest_data_names.h, rewrite sources

    SMALL_DATA(-0x3BB8)  ->  G_HUD_SEAT          g_u32(ctx, 0x8057ED8Cu)  ->  g_u32(ctx, G_NJ_RENDER_MODE)

Where the names come from: the deliberate names the sources already give a data address somewhere - layout.h's
enums, `#define NAME 0x8...` and `const u32 K_Name = 0x8...` in caelum/ (runtime, core, port, gfx). Lower-case
locals (`const u32 pad = ...`) do not count. One canonical name per address: layout.h first, then the name used most
often; K_HudSeat becomes HUD_SEAT, and every name gets the G_ prefix (a global; it also keeps the generated names
apart from the files' own macros). Only data addresses (past the end of the code) are named; registration rows and
comments are left alone.

Round 4 (2026-12-01): also names an address a file gives through its own r13 / r2 alias
(`#define F32_HALF CONST_POOL(-0x7FF0)`, `const u32 K_X = SMALL_DATA(...)`), and the reviewed list
caelum/port/data_names.txt (address, G_ name, comment - script / agent research; lowest priority). CONST_POOL uses
are rewritten like SMALL_DATA ones. A file's own alias definition is left as it is. List comments go into the header.
"""
import collections, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
C = R / 'caelum'
PORT = C / 'port'
HEADER = PORT / 'generated' / 'guest_data_names.h'
APPLY = '--apply' in sys.argv
TEXT_END = 0x803E63A0     # end of the game code (fast_dispatch FAST_CODE_HI)
R13, R2 = 0x80581F20, 0x80587340
SKIP = {'draft', '_split_done', 'build_o1s', 'ntsc_src'}
DEFS = [re.compile(r'#define\s+([A-Za-z_]\w*)\s+\(?\s*0x(8[0-1][0-9A-Fa-f]{6})u?\s*\)?\s*(?:/[/*]|$)', re.M),
        re.compile(r'\bconst\s+u32\s+(K_\w+|[A-Z][A-Z0-9_]+)\s*=\s*0x(8[0-1][0-9A-Fa-f]{6})u?\s*;'),
        re.compile(r'^\s+([A-Z][A-Z0-9_]+)\s*=\s*0x(8[0-1][0-9A-Fa-f]{6})u?\s*,', re.M)]
NAMES_LIST = PORT / 'data_names.txt'
BASED = r'(SMALL_DATA|SMALL_DATA_BELOW|CONST_POOL|CONST_POOL_BELOW)\(\s*(-?)\s*(0x[0-9A-Fa-f]+|\d+)\s*\)'
ALIAS = [re.compile(r'#define\s+([A-Za-z_]\w*)\s+\(?\s*' + BASED + r'\s*\)?\s*(?:/[/*]|$)', re.M),
         re.compile(r'\bconst\s+u32\s+(K_\w+|[A-Z][A-Z0-9_]+)\s*=\s*' + BASED + r'\s*;'),
         re.compile(r'^\s+([A-Z][A-Z0-9_]+)\s*=\s*' + BASED + r'\s*,', re.M)]


def based(kind, sign, num):
    off = int(num, 0) * (-1 if sign else 1)
    base = R13 if kind.startswith('SMALL') else R2
    return (base - off if kind.endswith('BELOW') else base + off) & 0xFFFFFFFF


GENERIC = {'R13', 'R2', 'K_R13', 'K_R2', 'GUEST_R13', 'GUEST_R2', 'BASE', 'TABLE', 'LIST', 'DATA', 'HI3F', 'TOC', 'SDA'}


def canon(name):
    n = re.sub(r'^K_', '', name)
    n = re.sub(r'^(?:scr[a-z]|qop[a-z]?|drw[a-z]|rnd[a-z]?|ui\d+|[a-z]{2,5}\d+[a-z]?)_', '', n)   # batch tags (K_scrb_...)
    if not n.isupper():
        n = re.sub(r'(?<=[a-z0-9])(?=[A-Z])', '_', n)
    n = re.sub(r'[^A-Za-z0-9_]', '_', n).upper().strip('_')
    return 'G_' + re.sub(r'^G_', '', n)


def collect():
    named = collections.defaultdict(collections.Counter)
    layout = {}
    for f in C.rglob('*'):
        if (f.suffix not in ('.c', '.h') or set(f.parts) & SKIP or '.bak' in f.name or 'generated' in f.parts
                or f.name.startswith('fast_')):   # fast_dispatch.h / fast_chain.h: generated address bounds, not names
            continue
        s = f.read_text(encoding='utf-8', errors='replace')
        for rx in DEFS:
            for m in rx.finditer(s):
                a, n = int(m.group(2), 16), m.group(1)
                if a < TEXT_END or n in GENERIC or len(n) < 4:
                    continue
                named[a][n] += 1
                if f.name == 'layout.h':
                    layout.setdefault(a, n)
        for rx in ALIAS:
            for m in rx.finditer(s):
                a, n = based(m.group(2), m.group(3), m.group(4)), m.group(1)
                if a < TEXT_END or n in GENERIC or len(n) < 4:
                    continue
                named[a][n] += 1
    table, used = {}, set()
    for a in sorted(named):
        n = layout.get(a) or named[a].most_common(1)[0][0]
        g = canon(n)
        if g in used:
            g = f'{g}_{a:08X}'
        used.add(g)
        table[a] = g
    for a, (g, _) in sorted(read_list().items()):   # the reviewed list: lowest priority
        if a in table or a < TEXT_END:
            continue
        if g in used:
            g = f'{g}_{a:08X}'
        used.add(g)
        table[a] = g
    return table


def read_list():
    """address -> (G_ name, comment) from caelum/port/data_names.txt"""
    out = {}
    if NAMES_LIST.exists():
        for line in NAMES_LIST.read_text(encoding='utf-8').splitlines():
            m = re.match(r'\s*0x([0-9A-Fa-f]{8})\s+(G_[A-Z0-9_]+)\s*(.*)$', line)
            if m:
                out[int(m.group(1), 16)] = (m.group(2), m.group(3).strip())
    return out


def earlier_names():
    """address -> name from the globals block an earlier run wrote (those names are in the sources now)"""
    if not HEADER.exists():
        return {}
    h = HEADER.read_text(encoding='utf-8')
    m = re.search(r'/\* globals \(tools/port_globals\.py\).*?/\* end globals \*/', h, re.S)
    return {int(a, 16): n for n, a in re.findall(r'#define (G_\w+) 0x([0-9A-F]{8})u', m.group(0))} if m else {}


def header_comments():
    """address -> comment already written after a globals line of the header (kept across runs)"""
    if not HEADER.exists():
        return {}
    return {int(a, 16): c.strip() for a, c in
            re.findall(r'#define G_\w+ 0x([0-9A-F]{8})u[ \t]+/\* (.*?) \*/', HEADER.read_text(encoding='utf-8'))}


def main():
    table = collect()
    earlier = earlier_names()
    earlier_set = set(earlier)
    notes = {a: c for a, (_, c) in read_list().items()}
    notes.update(header_comments())
    taken = set(earlier.values())
    # identifiers the code already uses (comments / strings aside, the generated header aside): a file's own enum may
    # say G_BATTLE_STATE = -0x599c (an r13 offset) - a new global of that name would break it (net_1.c, 2026-12-01)
    code_ids = set()
    for f in C.rglob('*'):
        if f.suffix in ('.c', '.h') and not (set(f.parts) & SKIP) and '.bak' not in f.name and f != HEADER:
            t = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', ' ', f.read_text(encoding='utf-8', errors='replace'), flags=re.S)
            code_ids.update(re.findall(r'\bG_\w+', t))
    for a in list(table):   # an address named before keeps that name; a new name may not reuse an earlier one
        if a in earlier:
            table[a] = earlier[a]
        elif table[a] in taken or table[a] in code_ids:
            table[a] = f'{table[a]}_{a:08X}'
    for a, n in earlier.items():
        table.setdefault(a, n)
    lit = re.compile(r'\b0x(8[0-1][0-9A-Fa-f]{6})u?\b')
    sda = re.compile(r'\b' + BASED)
    alias_def = re.compile(r'(?:#\s*define\s+\w+|\bconst\s+u32\s+\w+\s*=|(?:^|[{,])\s*[A-Z][A-Z0-9_]*\s*=)\s*\(?\s*$')

    def own_alias(s, st, en):
        """the token is the whole body of a file's own name for it (#define X <tok> / const u32 X = <tok>; / X = <tok>,)"""
        line_start = s.rfind('\n', 0, st) + 1
        line_end = s.find('\n', en)
        rest = s[en:line_end if line_end >= 0 else len(s)]
        return bool(alias_def.search(s[line_start:st])) and bool(re.match(r'\s*\)?\s*(?:[,;]|/[/*]|$)', rest))
    comment = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', re.S)
    stats = collections.Counter()
    used = {}
    import bisect
    for f in sorted(p for p in PORT.rglob('*.c') if not (set(p.parts) & {'draft', '_split_done', 'generated'})):
        s = f.read_bytes().decode('utf-8', 'surrogateescape')
        spans = [m.span() for m in comment.finditer(s)]
        starts = [a for a, _ in spans]

        def in_comment(i):
            k = bisect.bisect_right(starts, i) - 1
            return k >= 0 and spans[k][0] <= i < spans[k][1]

        out, pos = [], 0
        events = []
        for m in lit.finditer(s):
            a = int(m.group(1), 16)
            if a in table and not in_comment(m.start()):
                after = s[m.end():m.end() + 80]
                if re.match(r'\s*,\s*port_\w+', after):
                    continue   # a registration row
                line_start = s.rfind('\n', 0, m.start()) + 1
                before = s[line_start:m.start()]
                if re.search(r'\b' + re.escape(table[a]) + r'\s*=\s*$', before) or \
                        re.match(r'\s*#\s*define\s+' + re.escape(table[a]) + r'\b', before):
                    continue   # the file's own definition of that very name (`const u32 G_X = 0x...`): leave it
                if a not in earlier_set and own_alias(s, m.start(), m.end()):
                    continue   # a file's own name for the address (round 4): leave its definition
                events.append((m.start(), m.end(), a, 'lit'))
        for m in sda.finditer(s):
            a = based(m.group(1), m.group(2), m.group(3))
            if a in table and not in_comment(m.start()):
                if a not in earlier_set and own_alias(s, m.start(), m.end()):
                    continue
                events.append((m.start(), m.end(), a, 'pool' if m.group(1).startswith('CONST') else 'sda'))
        for st, en, a, kind in sorted(events):
            if st < pos:
                continue
            out += [s[pos:st], table[a]]
            pos = en
            used[a] = table[a]
            stats[kind] += 1
        if events:
            stats['files'] += 1
            if APPLY:
                f.write_bytes((''.join(out) + s[pos:]).encode('utf-8', 'surrogateescape'))
    print(f'names available: {len(table)}; replaced: {stats["lit"]} literals + {stats["sda"]} SMALL_DATA + '
          f'{stats["pool"]} CONST_POOL in {stats["files"]} files; globals used: {len(used)} '
          f'({len(set(used) - earlier_set)} new)')
    for a in sorted(used)[:10]:
        print(f'   {a:08X} {used[a]}')
    if APPLY:
        h = HEADER.read_text(encoding='utf-8')
        h = re.sub(r'\n/\* globals \(tools/port_globals\.py\).*?/\* end globals \*/\n', '\n', h, flags=re.S)
        block = ['/* globals (tools/port_globals.py): the game\'s global variables, named after the names the sources use for them */']
        for a, n in earlier.items():   # names already written into the sources by an earlier run stay defined
            used.setdefault(a, n)
        block += [f'#define {used[a]} 0x{a:08X}u' + (f'   /* {notes[a]} */' if notes.get(a) else '')
                  for a in sorted(used)]
        block += ['/* end globals */']
        h = h.replace('#endif\n', '\n'.join(block) + '\n#endif\n', 1) if h.count('#endif\n') == 1 else h
        HEADER.write_text(h, encoding='utf-8', newline='\n')
        print('updated', HEADER)


if __name__ == '__main__':
    main()
