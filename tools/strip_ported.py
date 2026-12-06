"""strip_ported.py - write copies of the generated chunks without the bodies of ported functions.

Non-debug builds (CMake PSO_ENABLE_DEBUG=OFF) always run the readable port of a ported function, so its recompiled
body is dead weight there. Debug builds keep the untouched chunks: they can switch ports off, verify and fuzz them.

    python tools/strip_ported.py <generated chunks dir> <output dir> <stamp file>
    python tools/strip_ported.py --write-spec SPEC.json      what to strip, numbers only (needs sources + PAL DOL)
    python tools/strip_ported.py --spec SPEC.json <chunks> <out> <stamp>   the builder: strip with a shipped spec

A ported function's entry label stays (with its PORT ENTRY check, followed by a trap). An instruction is only removed
when all of these hold, so anything uncertain simply stays compiled in:
 - it is reached from a port's entry by the function's own branches, without passing another function's start
 - no remaining instruction branches, calls or falls through to it
 - its address does not appear in the DOL's data (pointer and jump tables) or the hand-written sources (hard-coded
   addresses), and the function is not a target of host_guest_call_original
Reaching a removed address at run time stops the game with a message (pso_stripped_trap, runtime/host.c).
"""
import glob, os, re, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import porttable
from port_src import read_expanded   # ports name guest addresses (PSO3_Foo): scan them as the literals they stand for

LABEL = re.compile(r'^label_([0-9A-F]{8}):\r?$', re.M)
INSN = re.compile(r'^\s*// [0-9A-F]{8}: (\S+)(.*)$', re.M)
GOTO = re.compile(r'goto label_([0-9A-F]{8});')
PC = re.compile(r'ctx->pc = 0x([0-9A-Fa-f]{8})u;')
LR = re.compile(r'ctx->lr = 0x([0-9A-Fa-f]{8})u;')
HEX = re.compile(r'0x(80[0-9A-Fa-f]{6})')
MARK = '/* PORT ENTRY (tools/port_entries.py) */'
TRAP = '    pso_stripped_trap(ctx);\n    return;\n'
ENDS = {'blr', 'bctr', 'rfi'}


def source_addresses():
    """every 0x80xxxxxx in the hand-written exe sources, and the functions whose original body they still call"""
    found, originals, sources = set(), set(), {}
    base = os.path.join(ROOT, 'caelum')
    names = {n: int(a, 16) for a, n in re.findall(
        r'\{ 0x([0-9A-Fa-f]{8})u, "(\w+)"', open(os.path.join(base, 'runtime', 'game_symbols.c'), encoding='utf-8').read())}

    def resolve(token, where):
        if token.startswith('0x'):
            return int(token.rstrip('uU'), 16)
        if token in names:
            return names[token]
        for text in sources.values():   # a #define or constant, here or in a header
            local = re.search(r'#define\s+' + token + r'\s+\(?(0x[0-9A-Fa-f]{8})', text)
            if local:
                return int(local.group(1), 16)
            # an enum or const name (readability cleanup Phase 3: `enum { FN_MTXROTTRIG = 0x8031EF5Cu, ... }`)
            local = re.search(r'\b' + token + r'\s*=\s*\(?\s*(0x[0-9A-Fa-f]{8})', text)
            if local:
                return int(local.group(1), 16)
        return None                     # unresolvable: the caller falls back to every address the file names

    for top in ('runtime', 'port', 'core'):
        for d, subdirs, files in os.walk(os.path.join(base, top)):
            subdirs[:] = [s for s in subdirs if s not in ('draft', '_split_done', 'generated')]
            for n in files:
                if n.endswith(('.c', '.h', '.inc')):
                    sources[os.path.join(d, n)] = read_expanded(os.path.join(d, n))   # names -> literals (port_src.py)
    for path, s in sources.items():
        n = os.path.basename(path)
        found.update(int(a, 16) for a in HEX.findall(s))
        for m in re.finditer(r'guest_call_original\(\s*ctx\s*,\s*([\w>-]+)', s):
            token = m.group(1)
            if token in ('addr', 'p->addr'):   # the definition; PSO_PORT_VERIFY / FUZZ (debug builds)
                continue
            if token == 'self':                # a fallback helper: its callers name the function
                helper = re.findall(r'(\w+)\(CPUState\* ctx, u32 self', s[:m.start()])[-1]
                calls = re.findall(helper + r'\(\s*ctx\s*,\s*(\w+)', s)
                originals.update(resolve(c, n) for c in calls if c != 'self')
                continue
            a = resolve(token, n)
            if a is None:
                # an original called through a variable (a hook that serves several addresses, e.g. figure_skin.h's
                # `address`): keep the originals of every address this file and the .inc files it includes name -
                # conservative, it keeps more bodies, never fewer
                text = s + ''.join(open(os.path.join(os.path.dirname(path), inc), encoding='utf-8', errors='replace').read()
                                   for inc in re.findall(r'#include\s+"([^"]+\.inc)"', s)
                                   if os.path.exists(os.path.join(os.path.dirname(path), inc)))
                originals.update(int(x, 16) for x in HEX.findall(text))
                continue
            originals.add(a)
    return found, originals


DOL_PATH = os.path.join(ROOT, 'pso_ep3_extracted', 'PsoV3.dol')


def data_words():
    """every word of the DOL's data sections that looks like a code address (pointer and jump tables)"""
    path = DOL_PATH
    d = open(path, 'rb').read()
    words = set()
    for i in range(7, 18):
        off, size = struct.unpack_from('>I', d, i * 4)[0], struct.unpack_from('>I', d, 0x90 + i * 4)[0]
        for k in range(off, off + size - 3, 4):
            words.add(struct.unpack_from('>I', d, k)[0])
    return words


def parse_chunk(text):
    """the chunk's labels: [(address, start of the block, end of the block)]"""
    marks = list(LABEL.finditer(text))
    end = text.rindex('}')
    return [(int(m.group(1), 16), m.start(), marks[i + 1].start() if i + 1 < len(marks) else end)
            for i, m in enumerate(marks)]


def make_spec():
    """what to strip, as numbers only: the ported entries, the addresses that must stay (named in our sources or
    pointed to by the PAL DOL's data), and the known function starts. Needs our sources and the PAL DOL."""
    src = porttable.source()
    entries = {int(a, 16) for a in re.findall(r'\{\s*0x([0-9A-Fa-f]{8})u,\s*port_', src)}
    literals, originals = source_addresses()
    entries -= originals
    pinned = (literals | data_words()) - entries
    starts = entries | originals | {int(a, 16) for a in re.findall(
        r'\{ 0x([0-9A-Fa-f]{8})u, "', open(os.path.join(ROOT, 'caelum', 'runtime', 'game_symbols.c'), encoding='utf-8').read())}
    return entries, pinned, starts


def main():
    # builder step 4b: --write-spec FILE (our side) / --spec FILE (the player's machine: no sources, no PAL DOL needed)
    global DOL_PATH
    a = sys.argv[1:]
    if '--dol' in a:             # the PAL PsoV3.dol (CMake PSO_PAL_DOL); default pso_ep3_extracted/PsoV3.dol
        i = a.index('--dol')
        DOL_PATH = a[i + 1]
        a = a[:i] + a[i + 2:]
    if '--write-spec' in a:
        entries, pinned, starts = make_spec()
        import json
        open(a[a.index('--write-spec') + 1], 'w', encoding='utf-8').write(json.dumps(
            dict(entries=sorted(entries), pinned=sorted(pinned), starts=sorted(starts)), separators=(',', ':')))
        print('strip_ported: spec written (%d entries, %d pinned, %d starts)' % (len(entries), len(pinned), len(starts)))
        return
    if '--spec' in a:
        import json
        sp = json.loads(open(a[a.index('--spec') + 1], encoding='utf-8').read())
        entries, pinned, starts = set(sp['entries']), set(sp['pinned']), set(sp['starts'])
        i = a.index('--spec')
        a = a[:i] + a[i + 2:]
    else:
        entries, pinned, starts = make_spec()
    chunks, out, stamp = a[0:3]
    os.makedirs(out, exist_ok=True)

    files = sorted(glob.glob(os.path.join(glob.escape(chunks), 'chunk_*.c')))   # escape: a "[" in the install path
    texts, succ, refs = {}, {}, {}   # succ: within the function; refs: everything the instruction can lead to
    for path in files:
        s = open(path, encoding='utf-8', newline='').read().replace('\r\n', '\n')
        texts[path] = s
        for addr, a, b in parse_chunk(s):
            block = s[a:b]
            ins = INSN.search(block)
            op = ins.group(1) if ins else ''
            gotos = {int(x, 16) for x in GOTO.findall(block)}
            pcs = {int(x, 16) for x in PC.findall(block)} - {addr}
            lrs = {int(x, 16) for x in LR.findall(block)}
            falls = op not in ENDS and op != 'b'
            next_addr = {addr + 4} if falls else set()
            if op.startswith('bl') and op not in ENDS or op == 'bctrl':   # a call: returns to the next instruction
                inner = next_addr | lrs
            else:
                inner = next_addr | gotos | pcs
            succ[addr] = inner
            refs[addr] = inner | gotos | pcs | lrs

    # candidates: what each port's entry reaches without entering another function
    cand = set()
    for e in entries:
        stack = [x for x in succ.get(e, ())]
        while stack:
            a = stack.pop()
            if a in cand or a in starts or a not in succ:
                continue
            cand.add(a)
            stack.extend(succ[a])
    cand -= pinned

    # whatever stays must not lead into a removed instruction: repeat until nothing changes
    users = {}
    for a, r in refs.items():
        if a not in cand and a not in entries:
            for t in r:
                if t in cand:
                    users.setdefault(t, []).append(a)
    stack = list(users)
    while stack:
        t = stack.pop()
        if t not in cand:
            continue
        cand.discard(t)
        stack.extend(x for x in refs[t] if x in cand)

    removed = 0
    for path in files:
        s = texts[path]
        parts, pos = [], 0
        for addr, a, b in parse_chunk(s):
            if addr in cand:
                parts.append(s[pos:a])
                pos = b
                removed += 1
            elif addr in entries:
                block = s[a:b]
                head = block.index(MARK)
                head = block.index('\n', head) + 1
                parts.append(s[pos:a] + block[:head] + TRAP + '\n')
                pos = b
        parts.append(s[pos:])
        s = ''.join(parts)
        s = re.sub(r'^    case 0x([0-9A-F]{8})u: goto label_\1;\n',
                   lambda m: '' if int(m.group(1), 16) in cand else m.group(0), s, flags=re.M)
        s = s.replace('#include "../generated.h"', '#include "generated.h"\nvoid pso_stripped_trap(CPUState* ctx);', 1)
        s = s.replace('    default: return;', '    default: pso_stripped_trap(ctx); return;', 1)
        target = os.path.join(out, os.path.basename(path))
        old = None
        if os.path.exists(target):
            old = open(target, encoding='utf-8', newline='').read()
        if old != s:   # an unchanged chunk does not recompile
            open(target, 'w', encoding='utf-8', newline='').write(s)
    with open(stamp, 'w', encoding='utf-8') as f:
        f.write('%d ported functions, %d of %d instructions removed\n' % (len(entries), removed, len(succ)))
    print('strip_ported: %d ported functions, %d of %d instructions removed' % (len(entries), removed, len(succ)))


main()
