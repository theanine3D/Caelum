"""port_names.py - readable ports, cleanup Phase 1 (pso_ep3_port_readability_plan.md): give raw guest code addresses in
caelum/port their names. Every change is a pure token replacement, so the compiled code stays byte-identical.

    python tools/port_names.py            report only (counts per directory, nothing written)
    python tools/port_names.py --apply    write caelum/port/generated/guest_names.h and rewrite the port sources

1a  call targets       guest_call(ctx, 0x80134514u, ...)   -> guest_call(ctx, PSO3_Heap_Alloc, ...)
                       (also guest_call_original, and a redundant "/* PSO3_Heap_Alloc */" comment after it goes)
1b  return addresses   ctx->lr = 0x80319234u;               -> ctx->lr = PSO3_Foo + 0x34;
                       (the named function that contains the address, from ghidra_scripts/ApplyPsoEntryPoints.txt)

Names: names_extra.txt then sdk_names.txt (address -> name). A PSO3_* name is used as it is; an SDK name gets the
SDK_ prefix (so it cannot collide with Aurora's real SDK functions); a name used for two addresses, or one that is
already an identifier somewhere in the compiled sources, gets its address appended. Addresses without a name, or
inside an unnamed function, stay as they are. guest_names.h holds only the names the ports use.
"""
import collections, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
PORT = R / 'caelum' / 'port'
HEADER = PORT / 'generated' / 'guest_names.h'
APPLY = '--apply' in sys.argv
SKIP_DIRS = {'draft', '_split_done', 'generated'}


def load_names():
    names = {}
    for line in (R / 'ghidra_scripts' / 'ApplyPsoNames.txt').read_text(encoding='utf-8', errors='replace').splitlines():
        m = re.match(r'([0-9A-Fa-f]{8}) (\S+)$', line.strip())   # the canonical list (regen_names.sh)
        if m:
            names[int(m.group(1), 16)] = m.group(2)
    for f in ('names_extra.txt', 'sdk_names.txt'):
        for line in (R / f).read_text(encoding='utf-8', errors='replace').splitlines():
            m = re.match(r'\s*(?:0x)?([0-9A-Fa-f]{8})\s+([A-Za-z_][A-Za-z0-9_:.@$<>~]*)', line)
            if m:
                names[int(m.group(1), 16)] = m.group(2)
    return names


def load_entries():
    starts = []
    for line in (R / 'ghidra_scripts' / 'ApplyPsoEntryPoints.txt').read_text(encoding='utf-8').splitlines():
        m = re.match(r'([0-9A-Fa-f]{8})\s+(.*)', line)
        if m and 'interior' not in m.group(2).split():
            starts.append(int(m.group(1), 16))
    return sorted(set(starts))


def c_ident(name):
    s = re.sub(r'[^A-Za-z0-9_]', '_', name)
    return s if not s[0].isdigit() else '_' + s


def existing_identifiers():
    """Words already used in the compiled sources (outside the generated header): a macro of that name would clash."""
    words = set()
    roots = [R / 'caelum' / d for d in ('runtime', 'core', 'gfx', 'shared')] + [PORT, R / 'DolRecomp' / 'src']
    for root in roots:
        for f in root.rglob('*'):
            if f.suffix not in ('.c', '.h', '.cpp', '.hpp', '.inc') or f == HEADER:
                continue
            if any(p in SKIP_DIRS - {'generated'} for p in f.parts):
                continue
            words.update(code_words(f.read_text(encoding='utf-8', errors='replace')))
    inc = R / 'aurora-source' / 'include'
    for f in inc.rglob('*.h'):
        words.update(code_words(f.read_text(encoding='utf-8', errors='replace')))
    return words


def code_words(text):
    """Identifiers in code only: comments and string literals (the ports' doc comments and table rows name the game
    functions in prose) do not count as clashes."""
    text = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', ' ', text, flags=re.S)
    return re.findall(r'\b[A-Za-z_][A-Za-z0-9_]*\b', text)


def main():
    names = load_names()
    starts = load_entries()
    entry_set = set(starts)
    global bisect
    import bisect

    def container(a):
        i = bisect.bisect_right(starts, a) - 1
        return starts[i] if i >= 0 else None

    files = sorted(f for f in PORT.rglob('*.c') if not (set(f.parts) & SKIP_DIRS))
    files += [PORT / 'port.h']

    # macro names for every named address (decided once, used for both patterns)
    by_name = collections.defaultdict(list)
    for a, n in names.items():
        by_name[n].append(a)
    taken = existing_identifiers()
    old_header = HEADER.read_text(encoding='utf-8') if HEADER.exists() else ''
    old_macros = {mname: int(a_hex, 16) for mname, a_hex in re.findall(r'#define (\w+) 0x([0-9A-F]{8})u', old_header)}
    taken -= set(old_macros)   # our own earlier names are not clashes
    macro = {}
    for a, n in names.items():
        base = c_ident(n if n.startswith('PSO3_') else 'SDK_' + n)
        if len(by_name[n]) > 1 or base in taken:
            base = f'{base}_{a:08X}'
        macro[a] = base

    CALL = re.compile(r'(\bguest_call(?:_original)?\(\s*[A-Za-z_]\w*\s*,\s*)0x([0-9A-Fa-f]{8})u?\b')
    LR = re.compile(r'(\b(?:ctx|c)->lr\s*=\s*)0x([0-9A-Fa-f]{8})u?\b')
    COMMENT = re.compile(r'[ \t]*/\*\s*([A-Za-z_][\w:]*)\s*\*/')
    used = {}
    stats = collections.Counter()
    # names an earlier run wrote that this run spells differently (e.g. an address suffix that is no longer needed)
    respell = {m: macro[a] for m, a in old_macros.items() if a in macro and macro[a] != m}
    RESPELL = re.compile(r'\b(' + '|'.join(map(re.escape, sorted(respell, key=len, reverse=True))) + r')\b') if respell else None
    for f in files:
        s = f.read_bytes().decode('utf-8', errors='surrogateescape')   # bytes in, bytes out: line endings kept
        orig = s
        if RESPELL:
            s = RESPELL.sub(lambda m: respell[m.group(1)], s)
            stats['respelled_files'] += s != orig
        fwords = set(re.findall(r'\b\w+\b', s))
        for mname, a in old_macros.items():
            if macro.get(a, mname) in fwords:
                used[a] = macro.get(a, mname)

        def call_sub(m):
            a = int(m.group(2), 16)
            if a not in macro:
                stats['call_unnamed'] += 1
                return m.group(0)
            stats['call_named'] += 1
            used[a] = macro[a]
            return m.group(1) + macro[a]

        def lr_sub(m):
            a = int(m.group(2), 16)
            st = container(a)
            if st is None or st not in macro or a == st:
                stats['lr_unnamed'] += 1
                return m.group(0)
            stats['lr_named'] += 1
            used[st] = macro[st]
            return f'{m.group(1)}{macro[st]} + 0x{a - st:X}'

        s = CALL.sub(call_sub, s)
        s = LR.sub(lr_sub, s)

        # 1f: any other code literal that is exactly a named function's entry (callbacks, function-pointer tables,
        # K_* constants) - outside comments; round values (low 16 bits zero) are skipped, they may be flag masks
        if '--entries' in sys.argv:
            spans = [m.span() for m in re.finditer(r'/\*.*?\*/|//[^\n]*', s, re.S)]
            cstarts = [a for a, _ in spans]
            out, pos = [], 0
            for m in re.finditer(r'(?<![\w.])0x(8[0-4][0-9A-Fa-f]{6})u?\b', s):
                a = int(m.group(1), 16)
                if a not in macro or a & 0xFFFF == 0 or a not in entry_set:
                    continue
                i = bisect.bisect_right(cstarts, m.start()) - 1
                if i >= 0 and spans[i][0] <= m.start() < spans[i][1]:
                    continue
                # registration rows `{ 0x8023792Cu, port_..., "PSO3_...", 0 }` stay literal: portmerge.py and
                # port_entries.py (also the player's builder) find the ports by that pattern
                if re.match(r'\s*,\s*port_\w+', s[m.end():m.end() + 80]) and re.search(r'\{\s*$', s[max(0, m.start() - 8):m.start()]):
                    continue
                out += [s[pos:m.start()], macro[a]]
                pos = m.end()
                used[a] = macro[a]
                stats['entry_named'] += 1
            if out:
                s = ''.join(out) + s[pos:]

        # a comment that only repeats a name now written in the same line goes (e.g. "/* PSO3_Heap_Alloc */")
        def drop_comments(line):
            def c_sub(m):
                n = m.group(1)
                for a in (by_name.get(n) or []):
                    if a in macro and re.search(r'\b' + re.escape(macro[a]) + r'\b', line[:m.start()]):
                        stats['comment_dropped'] += 1
                        return ''
                return m.group(0)
            return COMMENT.sub(c_sub, line)
        if s != orig:
            s = ''.join(drop_comments(l) if l != o else l
                        for l, o in zip(s.splitlines(True), orig.splitlines(True)))
        if s != orig:
            stats['files_changed'] += 1
            stats['dir_' + f.parent.name] += 1
            if APPLY:
                f.write_bytes(s.encode('utf-8', errors='surrogateescape'))
    # the header lists every name the sources use - also the ones an earlier run already wrote into them
    extra = {}
    for k in sorted(stats):
        print(f'{k:20s} {stats[k]}')
    print('names used:', len(used))
    if APPLY:
        lines = ['/* guest_names.h - names of the game functions the readable ports call (generated by tools/port_names.py',
                 ' * from names_extra.txt + sdk_names.txt; do not edit). A name stands for the function\'s guest address:',
                 ' *   guest_call(ctx, PSO3_Heap_Alloc, size)  calls the game\'s PSO3_Heap_Alloc (ported or recompiled)',
                 ' *   ctx->lr = PSO3_Foo + 0x34;              a return address inside PSO3_Foo',
                 ' * SDK_* = Nintendo SDK functions inside the game. pso_ep3_port_readability_plan.md Phase 1. */',
                 '#ifndef CAELUM_GUEST_NAMES_H', '#define CAELUM_GUEST_NAMES_H']
        for a in sorted(used):
            lines.append(f'#define {used[a]} 0x{a:08X}u')
        for mname, a in sorted(extra.items(), key=lambda kv: kv[1]):
            lines.append(f'#define {mname} 0x{a:08X}u')
        lines += ['#endif', '']
        HEADER.write_bytes('\n'.join(lines).encode('utf-8'))
        print('wrote', HEADER)
        ph = PORT / 'port.h'
        b = ph.read_bytes()
        if b'"guest_names.h"' not in b:
            nl = b'\r\n' if b'\r\n' in b else b'\n'
            anchor = b'#include "core/cpu.h"' + nl
            assert b.count(anchor) == 1, 'port.h: include anchor not found'
            b = b.replace(anchor, anchor + b'#include "guest_names.h"   /* game function names (tools/port_names.py) */' + nl)
            ph.write_bytes(b)
            print('port.h includes guest_names.h')


if __name__ == '__main__':
    main()
