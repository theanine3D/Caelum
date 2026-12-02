"""port_rename.py - readable ports, cleanup Phase 1d (pso_ep3_port_readability_plan.md): rename the port functions from
address names (port_w55_8001A120) to what they do (port_Scene_InitCameraAndLoader). Pure renames: the compiled code
stays byte-identical, only symbol names change.

    python tools/port_rename.py            report only
    python tools/port_rename.py --apply    rename everywhere (port sources, .rows, generated tables, runtime/core/gfx,
                                           tools/*.py) and write caelum/port/generated/port_renames.txt (old new addr)

The name comes from the port's registration row (`{ 0x8001A120u, port_w55_8001A120, "PSO3_Scene_InitCameraAndLoader",
0 }`): port_ + the game function's name without PSO3_. The port_ prefix stays (tools find ports by it). A name used by
two ports, or already an identifier elsewhere, gets the address appended; a row without a real name keeps the old
name. Generated leaf ports (port_leaf_*) are not touched: the builder regenerates them from the disc.
"""
import collections, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
PORT = R / 'caelum' / 'port'
APPLY = '--apply' in sys.argv
SKIP = {'draft', '_split_done'}
ROW = re.compile(r'\{\s*0x([0-9A-Fa-f]{8})u,\s*(port_\w+),\s*"([^"]*)"')


def c_ident(s):
    s = re.sub(r'[^A-Za-z0-9_]', '_', s)
    return re.sub(r'_+', '_', s).strip('_')


def targets():
    out = []
    out += [f for f in PORT.rglob('*') if f.suffix in ('.c', '.h', '.rows', '.inc') and not (set(f.parts) & SKIP)]
    for d in ('runtime', 'core', 'gfx', 'shared'):
        out += [f for f in (R / 'caelum' / d).rglob('*') if f.suffix in ('.c', '.h', '.cpp', '.hpp', '.inc')]
    out += list((R / 'tools').glob('*.py'))
    return [f for f in out if f.name not in ('port_rename.py', 'port_renames.txt')]


def main():
    rows = {}
    for f in PORT.rglob('*.rows'):
        if set(f.parts) & SKIP:
            continue
        for m in ROW.finditer(f.read_text(encoding='utf-8', errors='replace')):
            rows[m.group(2)] = (int(m.group(1), 16), m.group(3))
    old_names = {o for o in rows if re.search(r'[0-9A-Fa-f]{8}$', o) and not o.startswith('port_leaf_')}
    files = targets()
    words = collections.Counter()
    for f in files:
        words.update(re.findall(r'\b[A-Za-z_]\w*\b', f.read_bytes().decode('utf-8', 'surrogateescape')))
    wanted = {}
    for o in old_names:
        a, n = rows[o]
        if not n or re.fullmatch(r'(PSO3_)?(sub|fn|func|FUN)_?[0-9A-Fa-f]{8}', n):
            continue
        base = 'port_' + c_ident(n[5:] if n.startswith('PSO3_') else n)
        wanted[o] = (base, a)
    def tag(o):   # the old batch tag: port_w55_8001A120 -> w55
        return re.sub(r'_?[0-9A-Fa-f]{8}$', '', o[5:]) or 'port'
    groups = collections.defaultdict(list)
    for o, (b, a) in wanted.items():
        groups[b].append(o)
    ren, used = {}, set()
    for b, olds in sorted(groups.items()):
        addrs = collections.Counter(wanted[o][1] for o in olds)
        for o in sorted(olds):
            a = wanted[o][1]
            if len(olds) == 1 and (b not in words or b == o):
                new = b
            elif addrs[a] == 1:
                new = f'{b}_{a:08X}'          # one name for several functions: the address tells them apart
            else:
                new = f'{b}_{tag(o)}'          # two ports of the same function (e.g. a Modkit variant): the batch tag
            n, k = new, 2
            while (n in words and n != o) or n in used:
                n, k = f'{new}_{k}', k + 1
            ren[o] = n
            used.add(n)
    print(f'port functions with an address name: {len(old_names)}; renamed: {len(ren)}; '
          f'kept (no name in the row): {len(old_names) - len(ren)}; with address suffix (clash): '
          f'{sum(1 for n in ren.values() if re.search(r"[0-9A-F]{8}$", n))}')
    for o in sorted(ren)[:8]:
        print('  ', o, '->', ren[o])
    if not APPLY:
        return 0
    pat = re.compile(r'\b(' + '|'.join(re.escape(o) for o in sorted(ren, key=len, reverse=True)) + r')\b')
    changed = 0
    for f in files:
        s = f.read_bytes().decode('utf-8', 'surrogateescape')
        t = pat.sub(lambda m: ren[m.group(1)], s)
        if t != s:
            f.write_bytes(t.encode('utf-8', 'surrogateescape'))
            changed += 1
    lines = ['# port_renames.txt - Phase 1d renames (tools/port_rename.py): old name, new name, guest address']
    lines += [f'{o} {ren[o]} 0x{rows[o][0]:08X}' for o in sorted(ren, key=lambda k: rows[k][0])]
    (PORT / 'generated' / 'port_renames.txt').write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('files changed:', changed, '; map in caelum/port/generated/port_renames.txt')
    return 0


if __name__ == '__main__':
    sys.exit(main())
