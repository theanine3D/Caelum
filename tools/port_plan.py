"""port_plan.py - what to port next, bottom-up and by subsystem.

    python tools/port_plan.py                       cluster table: ported / unported / ready per name cluster
    python tools/port_plan.py --cluster PSO3_AI     the ready (bottom-up) functions of one cluster
    python tools/port_plan.py --leaves [--max-ins N]   unported call-free leaves, easy first (leafgen input)
    python tools/port_plan.py --ready [--limit N]   the globally ready functions, smallest first

Replaces "port what is hottest" (fncount) as the selection rule. The call graph is the DOL's direct
`bl` edges (and `b` tail calls out of a function); a function is READY when it is not ported and
every direct callee is ported, a leaf, or library code (SDK / CRI / Ninja-band names or addresses
at or above 0x80317000). Porting READY functions only means each new port ends up calling ported
code, so a cluster that is worked to the end can have its recompiled originals dropped. Indirect
calls (bctrl: vtables, function pointers) are counted per function and shown as `ind` - they are
not edges, so a function with many is only as readable as its vtable targets.

A cluster is the name's first two `_` tokens (PSO3_AI, PSO3_Card, PSO3_QOp, PSO3_TCard...), or
`<unnamed>`. Names: ghidra_scripts/ApplyPsoNames.txt. Ports: caelum/port/port.c.
"""
import os, re, struct, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dol import Dol

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INCLUDE_LEAVES = True          # leafgen sets it False: its own generated rows are not 'ported' for it
DOL_PATH = None                # another PAL-layout PsoV3.dol (the builder's rebuilt DOL); None = pso_ep3_extracted
LIB_START = 0x80317000          # Dolphin OS and below (0x8030-0x8031 game/Ninja code is above the game start)
GAME_START = 0x8000C000


def load():
    d = Dol(DOL_PATH or os.path.join(ROOT, 'pso_ep3_extracted', 'PsoV3.dol'))
    entries = sorted(set(int(l.split()[0], 16) for l in open(os.path.join(ROOT, 'ghidra_scripts', 'ApplyPsoEntryPoints.txt'),
                                                         encoding='utf-8', errors='replace') if re.match(r'\s*(?:0x)?[0-9A-Fa-f]{8}\s', l)))
    names = {}
    for l in open(os.path.join(ROOT, 'ghidra_scripts', 'ApplyPsoNames.txt'), encoding='utf-8', errors='replace'):
        m = re.match(r'\s*(?:0x)?([0-9A-Fa-f]{8})\s+(\S+)', l)
        if m:
            names[int(m.group(1), 16)] = m.group(2)
    pc = ''.join(open(os.path.join(ROOT, 'caelum', 'port', n), encoding='utf-8').read()
                 for n in (('port.c', 'generated/leaves_table.inc', 'generated/ports_table.inc') if INCLUDE_LEAVES else ('port.c', 'generated/ports_table.inc')) if os.path.exists(os.path.join(ROOT, 'caelum', 'port', n)))
    ported = set(int(a, 16) for a in re.findall(r'\{ 0x([0-9A-F]{8})u,', pc))
    return d, entries, names, ported


def cluster_of(name):
    if not name:
        return '<unnamed>'
    t = name.split('_')
    return '_'.join(t[:2]) if len(t) > 2 else t[0]


def analyse():
    d, entries, names, ported = load()
    text = [(a, o, s) for a, o, s in d.text]
    import bisect
    ent = [e for e in entries if GAME_START <= e < LIB_START]
    info = {}
    for i, f in enumerate(ent):
        end = ent[i + 1] if i + 1 < len(ent) else LIB_START
        if end - f > 0x4000:                      # an entry gap spanning data / padding: cap
            end = f + 0x4000
        calls, ind, loops, n = set(), 0, 0, 0
        for a in range(f, end, 4):
            fo = d.a2f(a)
            if fo is None:
                break
            w = struct.unpack_from('>I', d.B, fo)[0]
            n += 1
            op = w >> 26
            if op == 18:
                off = w & 0x3FFFFFC
                if off & 0x2000000:
                    off -= 0x4000000
                tgt = (a + off) & 0xFFFFFFFF if not (w & 2) else off & 0xFFFFFFFF
                if w & 1:
                    calls.add(tgt)
                elif not (f <= tgt < end):
                    calls.add(tgt)                # a tail call out of the function
                elif tgt <= a:
                    loops += 1
            elif op == 16:
                off = w & 0xFFFC
                if off & 0x8000:
                    off -= 0x10000
                if not (w & 2) and (w & 0x8000) == 0 and off < 0:
                    loops += 1
                elif not (w & 2) and off < 0:
                    loops += 1
            elif op == 19 and (w >> 1) & 0x3FF == 528 and w & 1:   # bctrl
                ind += 1
        info[f] = dict(n=n, calls=calls, ind=ind, loops=loops, name=names.get(f))
    return d, ent, names, ported, info


def main():
    a = sys.argv[1:]
    d, ent, names, ported, info = analyse()
    leaf = lambda f: not info[f]['calls'] and not info[f]['ind']
    lib = lambda t: t >= LIB_START or t < GAME_START or t not in info

    def ready(f):
        if f in ported:
            return False
        r = info[f]
        if r['ind']:
            return False
        return all(c in ported or lib(c) or leaf(c) for c in r['calls'])

    # closure levels: a function is level k when every callee is ported / lib / a level < k function
    level = {}
    changed = True
    for f in info:
        if f not in ported and leaf(f):
            level[f] = 0
    while changed:
        changed = False
        for f, r in info.items():
            if f in ported or f in level or r['ind']:
                continue
            ks = []
            ok = True
            for c in r['calls']:
                if c in ported or lib(c):
                    continue
                if c in level:
                    ks.append(level[c])
                else:
                    ok = False
                    break
            if ok:
                level[f] = 1 + max(ks, default=-1)
                changed = True

    if '--cluster' in a:
        cl = a[a.index('--cluster') + 1]
        rows = [(level[f], info[f]['n'], f) for f in info if f not in ported and f in level and cluster_of(info[f]['name']) == cl]
        for lv, n, f in sorted(rows):
            print('L%-2d %4d ins  %08X  %s%s' % (lv, n, f, info[f]['name'] or '?', '  (loops %d)' % info[f]['loops'] if info[f]['loops'] else ''))
        un = [f for f in info if f not in ported and cluster_of(info[f]['name']) == cl and f not in level]
        print('%d reachable bottom-up, %d blocked (indirect calls or unported non-leaf callees)' % (len(rows), len(un)))
        return
    if '--leaves' in a or '--ready' in a:
        mx = int(a[a.index('--max-ins') + 1]) if '--max-ins' in a else 9999
        lim = int(a[a.index('--limit') + 1]) if '--limit' in a else 60
        want = (lambda f: f in level and level[f] == 0) if '--leaves' in a else ready
        rows = sorted((info[f]['n'], f) for f in info if f not in ported and want(f) and info[f]['n'] <= mx)
        for n, f in rows[:lim]:
            print('%4d ins  %08X  %-6s %s' % (n, f, cluster_of(info[f]['name']).replace('PSO3_', ''), info[f]['name'] or '?'))
        print('%d functions' % len(rows))
        return

    cl = collections.defaultdict(lambda: [0, 0, 0, 0, 0])      # total, ported, unported, ready, insns left
    for f, r in info.items():
        c = cluster_of(r['name'])
        row = cl[c]
        row[0] += 1
        if f in ported:
            row[1] += 1
        else:
            row[2] += 1
            row[4] += r['n']
            if f in level:
                row[3] += 1
    tot = [sum(r[i] for r in cl.values()) for i in range(5)]
    print('game functions %d: ported %d, unported %d (of which bottom-up reachable now: %d, %d instructions)' %
          (tot[0], tot[1], tot[2], tot[3], tot[4]))
    print('%-26s %6s %6s %8s %8s %9s' % ('cluster', 'total', 'ported', 'unported', 'reachable', 'ins left'))
    for c, r in sorted(cl.items(), key=lambda kv: -kv[1][4])[:40]:
        print('%-26s %6d %6d %8d %8d %9d' % (c, r[0], r[1], r[2], r[3], r[4]))


if __name__ == '__main__':
    main()
