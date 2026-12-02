"""port_files.py - readable ports, cleanup Phase 1e (pso_ep3_port_readability_plan.md): topic file names instead of
batch / ordering names (world55.c, zzzzzzzzz_l6c_sdk.c -> scene.c, os_sdk.c ...), without changing anything compiled.

The registration order of the ports (generated/ports_table.inc) used to follow the .rows basenames, which is why some
files were padded with z's. It now comes from caelum/port/ports_order.txt (written here from the current order, then
kept in step by tools/portmerge.py), so files can be renamed freely and the table stays byte-identical.

    python tools/port_files.py            report the planned names
    python tools/port_files.py --apply    write ports_order.txt, rename <tag>.c + <tag>.rows (+ <tag>.h), update the
                                          references in tools/*.py and make_pso_backup.py, write
                                          caelum/port/generated/port_file_renames.txt (old new)

The topic comes from the ports a file registers: the most common first word of their names (port_Net_Snd81_... ->
Net, port_TObjEnemyBase_... -> TObjEnemyBase), the two most common when one is not dominant; a name already taken
in the directory gets _2, _3. Files that register no ports keep their names.
"""
import collections, os, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
PORT = R / 'caelum' / 'port'
CATS = ('ai', 'render', 'quest', 'ui', 'sys', 'net', 'battle')
ORDER = PORT / 'ports_order.txt'
APPLY = '--apply' in sys.argv
ROW = re.compile(r'\{\s*0x[0-9A-Fa-f]{8}u,\s*(port_\w+),')


def snake(word):
    w = re.sub(r'^T(?=[A-Z])', '', word)                     # TObjEnemyBase -> ObjEnemyBase
    w = re.sub(r'(?<=[a-z0-9])(?=[A-Z])', '_', w).lower()    # ObjEnemyBase -> obj_enemy_base
    return re.sub(r'[^a-z0-9_]', '', w).strip('_') or 'misc'


def current_order():
    files = sorted((f for c in CATS for f in (PORT / c).glob('*.rows')), key=lambda f: f.name)
    return [f'{f.parent.name}/{f.stem}' for f in files]


def topic(rows_file):
    words = collections.Counter()
    for m in ROW.finditer(rows_file.read_text(encoding='utf-8')):
        name = m.group(1)[5:]
        first = name.split('_')[0] if not re.fullmatch(r'\w*?_?[0-9A-Fa-f]{8}', name) else ''
        if first:
            words[first] += 1
    if not words:
        return None
    (w1, n1), *rest = words.most_common(2)
    total = sum(words.values())
    if rest and n1 < 0.6 * total and rest[0][1] >= 0.2 * total:
        return f'{snake(w1)}_{snake(rest[0][0])}'
    return snake(w1)


def main():
    # 2026-12-01: applied (238 files). A replay divergence seen at the time was first blamed on these renames (link
    # order) but came from tools/gen_fast_dispatch.py, which scanned the port sources for address literals that the
    # naming had replaced (fixed: tools/port_src.py); with that fixed the renamed tree replays identically (7/7).
    order = current_order()
    plan = {}
    for c in CATS:
        rows = sorted((PORT / c).glob('*.rows'), key=lambda f: f.name)

        def renamable(f):
            stem = f.stem
            bad = (re.match(r'z{3,}', stem) or re.fullmatch(r'[a-z]+\d+[a-z]?', stem)
                   or re.search(r'(^|_)ports\d+$', stem))
            return bool(bad) and topic(f) is not None and (PORT / c / (stem + '.c')).is_file()
        moving = {f.stem for f in rows if renamable(f)}
        # every name that stays (all .c / .h / .rows stems not being renamed) is reserved before anything is renamed
        taken = {f.stem for ext in ('*.c', '*.h', '*.rows') for f in (PORT / c).glob(ext)} - moving
        for f in rows:
            stem = f.stem
            if stem not in moving:
                continue
            t = topic(f)
            num = re.search(r'(\d+[a-z]?)$', stem)
            new = t
            if new in taken and num:
                new = f'{t}_{num.group(1)}'   # keeps the batch number only to tell same-topic files apart
            k = 2
            base = new
            while new in taken:
                new, k = f'{base}_{k}', k + 1
            taken.add(new)
            if new != f.stem:
                plan[f'{c}/{f.stem}'] = f'{c}/{new}'
    print(f'{len(order)} .rows files; {len(plan)} to rename')
    for o, n in list(plan.items())[:25]:
        print(f'  {o:60s} -> {n}')
    if not APPLY:
        return 0
    ORDER.write_text('# ports_order.txt - registration order of the readable port clusters (category/stem of each .rows file).\n'
                     '# tools/portmerge.py builds generated/ports_table.inc in this order; files not listed follow in name\n'
                     '# order. Positions matter to PSO_PORT_SKIP bisection (port/README.md): append new clusters at the end.\n'
                     + '\n'.join(plan.get(o, o) for o in order) + '\n', encoding='utf-8')
    for o, n in plan.items():
        for ext in ('.c', '.rows', '.h'):
            src = PORT / (o + ext)
            if src.is_file():
                os.rename(src, PORT / (n + ext))
    # references by path in the tools and the backup list (both "sys/world55.c" and "world55.c" forms)
    pairs = []
    for o, n in plan.items():
        for ext in ('.c', '.rows', '.h'):
            pairs.append((o + ext, n + ext))
            pairs.append((o.split('/')[1] + ext, n.split('/')[1] + ext))
    pairs.sort(key=lambda p: -len(p[0]))
    pat = re.compile(r'(?<![\w/.-])(' + '|'.join(re.escape(p[0]) for p in pairs) + r')(?![\w])')
    rep = dict(pairs)
    targets = list((R / 'tools').glob('*.py')) + [R / 'make_pso_backup.py']
    changed = 0
    for f in targets:
        if f.name == 'port_files.py':
            continue
        s = f.read_bytes().decode('utf-8', 'surrogateescape')
        t = pat.sub(lambda m: rep[m.group(1)], s)
        if t != s:
            f.write_bytes(t.encode('utf-8', 'surrogateescape'))
            changed += 1
    (PORT / 'generated' / 'port_file_renames.txt').write_text(
        '# port_file_renames.txt - Phase 1e file renames (tools/port_files.py): old new\n'
        + '\n'.join(f'{o} {n}' for o, n in plan.items()) + '\n', encoding='utf-8')
    print('renamed', len(plan), 'clusters; tool/backup files updated:', changed)
    return 0


if __name__ == '__main__':
    sys.exit(main())
