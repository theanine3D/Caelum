"""port_entries.py - make ported functions reachable from callers in their own chunk.

The recompiled code is one C function per 16 KB chunk; a call to a function in the SAME chunk is
a `goto`, which never passes the dispatcher, so the host hooks (and with them the ported functions
of caelum/port) are not consulted. PSO3_Card_ApplyOneHit is the first such case: all three of
its callers sit in its own chunk.

For every address in the table of caelum/port/port.c this inserts one line at the function's
entry label in the generated chunk:

    label_8023792C:
        ctx->pc = 0x8023792Cu;
        { extern bool pso_port_entry(CPUState*, u32); if (pso_port_entry(ctx, 0x8023792Cu)) return; }   /* PORT ENTRY ... */

so the port table is asked on every entry, whoever calls (host.c pso_port_entry: ONLY the ports,
not the other host hooks - a cross-chunk caller has already been through those in the dispatcher,
and asking twice would e.g. log a hit twice). With PSO_PORT off it says no and the recompiled body
runs as before. Idempotent; run it after adding a port (then rebuild - only the
touched chunks recompile) and again after DolRecomp regenerates the chunks.

    python tools/port_entries.py            patch
    python tools/port_entries.py --check    report only (exit 1 if a port has no entry check)
    python tools/port_entries.py --chunks DIR [--check]   the same for another chunk tree
"""
import glob, io, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHUNKS = os.path.join(ROOT, 'DolRecomp', 'pso_output', 'generated', 'chunks')
if '--chunks' in sys.argv:                      # another chunk tree (the builder pipeline, tools/caelum_builder.py)
    CHUNKS = os.path.abspath(sys.argv[sys.argv.index('--chunks') + 1])
MARK = '/* PORT ENTRY (tools/port_entries.py) */'
check = '--check' in sys.argv

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import porttable
src = porttable.source()
addrs = [int(a, 16) for a in re.findall(r'\{\s*0x([0-9A-Fa-f]{8})u,\s*port_', src)]
assert addrs, 'no ports found in port.c'
# plus the extra entry checks the chunks carry from dropped ports (caelum/port/extra_entries.txt)
_extra = os.path.join(ROOT, 'caelum', 'port', 'extra_entries.txt')
if os.path.exists(_extra):
    for _ln in open(_extra, encoding='utf-8'):
        _ln = _ln.split('#')[0].split()
        if _ln and int(_ln[0], 16) not in addrs:
            addrs.append(int(_ln[0], 16))

files = {}
for path in glob.glob(os.path.join(glob.escape(CHUNKS), 'chunk_*.c')):   # escape: a "[" in the install path
    m = re.search(r'_([0-9A-Fa-f]{8})\.c$', path)
    files[int(m.group(1), 16)] = path
starts = sorted(files)

missing = 0
# grouped by chunk file: each file is read once, its labels found in one pass, all its entries applied, written once
# (the per-entry read / count / write took ~5 minutes for a whole tree; same result)
by_file = {}
for a in addrs:
    base = max(s for s in starts if s <= a)
    by_file.setdefault(files[base], []).append(a)
LABEL = re.compile(r'^label_([0-9A-F]{8}):', re.M)
for path in sorted(by_file):
    s = io.open(path, encoding='utf-8', newline='').read()
    nl = '\r\n' if '\r\n' in s else '\n'
    pos = {}
    for m in LABEL.finditer(s):
        pos.setdefault(int(m.group(1), 16), []).append(m.start())
    edits = []                       # (start, end, replacement) on the original text
    for a in by_file[path]:
        head = 'label_%08X:%s    ctx->pc = 0x%08Xu;%s' % (a, nl, a, nl)
        line = '    { extern bool pso_port_entry(CPUState*, u32); if (pso_port_entry(ctx, 0x%08Xu)) return; }   %s%s' % (a, MARK, nl)
        ps = pos.get(a, [])
        assert len(ps) == 1 and s.startswith(head, ps[0]), 'entry label of %08X not found in %s' % (a, os.path.basename(path))
        k = ps[0] + len(head)
        e = s.index(nl, k) + len(nl)
        cur = s[k:e]
        if cur == line:
            print('%08X: entry check present (%s)' % (a, os.path.basename(path)))
            continue
        old = MARK in cur            # an entry check of an older form of this tool: replaced by the current one
        if check:
            print('%08X: %s entry check (%s)' % (a, 'OLD' if old else 'NO', os.path.basename(path)))
            missing += 1
            continue
        edits.append((k, e if old else k, line))
        print('%08X: entry check added to %s - rebuild' % (a, os.path.basename(path)))
    if edits:
        edits.sort()
        parts, at = [], 0
        for k, e, rep in edits:
            parts.append(s[at:k])
            parts.append(rep)
            at = e
        parts.append(s[at:])
        io.open(path, 'w', encoding='utf-8', newline='').write(''.join(parts))
sys.exit(1 if missing else 0)
