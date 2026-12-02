"""host_entries.py - the registry of vendor entry points the PC runtime answers itself (builder plan priority 2,
plan step 2 "one list", user decision 2026-11-23: registry + drift guard instead of moving the hook bodies).

The runtime replaces about a hundred vendor (Dolphin SDK / CRI / MusyX / AVE-TCP, >= 0x80317000) functions with host
code: switch cases and `address == X` tests in the hook chain (host.c, host_card.c, host_audio.c, port/net/net_ave.c,
the asset hooks). The registry `caelum/port/host_entries.csv` lists every such address once:

    address,name,file,kind,condition,note

kind:  replace   - the host answers the call and the original body never runs (under `condition`)
       observe   - the host only looks (logging / a debug aid / argument fix-up) and the original body still runs

The builder and the inventory read the registry: a `replace` entry needs neither a port nor a recompiled body in
player mode (the condition column says when that holds). This script keeps it honest:

    python tools/host_entries.py --check        exit 1 if the sources and the registry disagree (drift guard)
    python tools/host_entries.py --scan         print what the scan finds (address, file, line, context)
    python tools/host_entries.py --init         write a first registry from the scan (refuses to overwrite)
"""
import csv, re, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from port_src import read_expanded   # ports name guest addresses (PSO3_Foo): scan them as the literals they stand for

R = Path(__file__).resolve().parents[1]
REG = R / 'caelum/port/host_entries.csv'
SOURCES = sorted(set(list((R / 'caelum/runtime').glob('*.c')) + list((R / 'caelum/runtime').glob('*.h')) +
                     [R / 'caelum/port/net/net_ave.c']))
LO, HI = 0x80317000, 0x80400000
FIELDS = ['address', 'name', 'file', 'kind', 'condition', 'note']

DEF = re.compile(r'#define\s+(\w+)\s+(0x[0-9A-Fa-f]{8})u?\b')
ENUM = re.compile(r'\b(\w+)\s*=\s*(0x[0-9A-Fa-f]{8})u?\b')
CASE = re.compile(r'\bcase\s+(0x[0-9A-Fa-f]{8}u?|[A-Z_][A-Z0-9_]*)\s*:')
CMP = re.compile(r'\baddress\s*==\s*(0x[0-9A-Fa-f]{8}u?|[A-Z_][A-Z0-9_]*)\b')


def symbols():
    sy = {}
    for f in SOURCES:
        for line in read_expanded(f).splitlines():
            for m in DEF.finditer(line):
                sy.setdefault(m.group(1), int(m.group(2), 16))
    return sy


def names():
    nm = {}
    gs = R / 'caelum/runtime/game_symbols.c'
    for m in re.finditer(r'\{\s*0x([0-9A-Fa-f]{8})u,\s*"([^"]+)"', gs.read_text(encoding='utf-8', errors='replace')):
        nm.setdefault(int(m.group(1), 16), m.group(2))
    return nm


def scan():
    sy = symbols()
    found = {}
    for f in SOURCES:
        rel = f.relative_to(R).as_posix()
        if rel.endswith('game_symbols.c'):
            continue
        for no, line in enumerate(read_expanded(f).splitlines(), 1):
            for rx in (CASE, CMP):
                for m in rx.finditer(line):
                    tok = m.group(1)
                    v = int(tok.rstrip('u'), 16) if tok.startswith('0x') else sy.get(tok)
                    if v is None or not (LO <= v < HI):
                        continue
                    found.setdefault(v, []).append((rel, no, line.strip()[:110]))
    return found


def load():
    if not REG.exists():
        return {}
    with REG.open(encoding='utf-8', newline='') as f:
        return {int(r['address'], 16): r for r in csv.DictReader(f)}


def main():
    a = sys.argv[1] if len(sys.argv) > 1 else '--check'
    found = scan()
    if a == '--scan':
        nm = names()
        for v in sorted(found):
            for rel, no, ctx in found[v]:
                print(f'{v:08X} {nm.get(v, ""):28s} {rel}:{no}  {ctx}')
        print(len(found), 'addresses')
        return 0
    if a == '--init':
        if REG.exists():
            print('registry exists - refusing to overwrite', REG)
            return 1
        nm = names()
        with REG.open('w', encoding='utf-8', newline='') as f:
            w = csv.DictWriter(f, fieldnames=FIELDS, lineterminator='\n')
            w.writeheader()
            for v in sorted(found):
                files = sorted({x[0] for x in found[v]})
                w.writerow(dict(address=f'{v:08X}', name=nm.get(v, ''), file=' '.join(files), kind='?', condition='',
                                note=''))
        print('wrote', REG, len(found), 'rows - set kind / condition by hand')
        return 0
    reg = load()
    bad = 0
    for v in sorted(set(found) - set(reg)):
        bad += 1
        print(f'MISSING from registry: {v:08X} at', ', '.join(f'{r}:{n}' for r, n, _ in found[v]))
    for v in sorted(set(reg) - set(found)):
        bad += 1
        print(f'STALE registry row (no hook in the sources): {v:08X} {reg[v]["name"]}')
    for v, r in sorted(reg.items()):
        if r['kind'] not in ('replace', 'observe'):
            bad += 1
            print(f'BAD kind {r["kind"]!r}: {v:08X} {r["name"]}')
    # every hook must sit on a function start, or it can never fire (unless the registry says DEAD)
    inv = R / 'pso_ep3_builder_inventory.csv'
    starts = set()
    if inv.exists():
        with inv.open(encoding='utf-8', newline='') as f:
            starts = {int(r['address'], 16) for r in csv.DictReader(f)}
    for v, r in sorted(reg.items()):
        if starts and v not in starts and 'DEAD' not in r['note']:
            bad += 1
            print(f'NOT a function start (the hook never fires): {v:08X} {r["name"]} - mark the note DEAD or fix it')
    # information: replaced entry points that also have a readable port (the hook wins while its condition holds)
    ported = set()
    for f in (R / 'caelum/port').glob('**/*.rows'):
        for m in re.finditer(r'^\{ 0x([0-9A-Fa-f]{8})u', f.read_text(encoding='utf-8', errors='replace'), re.M):
            ported.add(int(m.group(1), 16))
    both = [v for v, r in sorted(reg.items()) if r['kind'] == 'replace' and v in ported]
    if both:
        print('note: replaced and also ported (the port runs when the condition is off):',
              ' '.join(f'{v:08X}' for v in both))
    print(f'host entries: {len(reg)} registered ({sum(r["kind"] == "replace" for r in reg.values())} replace), '
          f'{len(found)} found in the sources, {bad} problem(s)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
