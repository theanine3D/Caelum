"""port_bases.py - readable ports, cleanup Phase 1g (pso_ep3_port_readability_plan.md): the per-file base-pointer macros
(SD55(off), SD(off), TOC(off), R2C(off) ... - 210 files, each with its own name for the same thing) become four shared
ones in port.h:

    SMALL_DATA(off)        GUEST_R13 + off   a global variable in the game's small-data area (register r13)
    SMALL_DATA_BELOW(off)  GUEST_R13 - off
    CONST_POOL(off)        GUEST_R2 + off    a constant in the game's constant pool (register r2)
    CONST_POOL_BELOW(off)  GUEST_R2 - off

A file's macro is replaced only when its expansion is the same expression (spaces and an outer (u32) cast aside), so
the compiled code stays byte-identical. Other macros (ones that also load a value) stay.

    python tools/port_bases.py [--apply]
"""
import collections, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
PORT = R / 'caelum' / 'port'
APPLY = '--apply' in sys.argv
SHARED = {   # normalised expansion -> shared macro
    '(0x80581F20u+(u32)(s32)(off))': 'SMALL_DATA',
    '(0x80581F20u-(u32)(off))': 'SMALL_DATA_BELOW',
    '(GUEST_R2+(u32)(s32)(off))': 'CONST_POOL',
    '(0x80587340u+(u32)(s32)(off))': 'CONST_POOL',
    '(0x80587340u-(u32)(off))': 'CONST_POOL_BELOW',
    '(GUEST_R2-(u32)(off))': 'CONST_POOL_BELOW',
}
PORT_H_BLOCK = (
    '#define GUEST_R13 0x80581F20u                   /* the game\'s small-data area (register r13): most global variables */\n'
    '#define SMALL_DATA(off) (GUEST_R13 + (u32)(s32)(off))     /* a global at r13+off (port_bases.py) */\n'
    '#define SMALL_DATA_BELOW(off) (GUEST_R13 - (u32)(off))    /* a global at r13-off */\n'
    '#define CONST_POOL(off) (GUEST_R2 + (u32)(s32)(off))      /* a constant at r2+off */\n'
    '#define CONST_POOL_BELOW(off) (GUEST_R2 - (u32)(off))     /* a constant at r2-off */\n')
DEF = re.compile(r'^#define ([A-Z][A-Za-z0-9_]*)\(off\)\s+(.*?)\s*(?:/\*.*\*/)?\s*$', re.M)


def norm(expansion):
    e = re.sub(r'\s+', '', expansion)
    m = re.fullmatch(r'\(\(u32\)(\(.*\))\)', e)   # ((u32)(X)) -> (X)
    return m.group(1) if m else e


def main():
    stats = collections.Counter()
    for f in sorted(p for p in PORT.rglob('*.c') if not (set(p.parts) & {'draft', '_split_done', 'generated'})):
        b = f.read_bytes()
        nl = '\r\n' if b'\r\n' in b else '\n'
        s = b.decode('utf-8', 'surrogateescape')
        ren = {}
        for m in DEF.finditer(s):
            shared = SHARED.get(norm(m.group(2)))
            if shared and m.group(1) not in SHARED.values():
                ren[m.group(1)] = (shared, m.group(0))
        if not ren:
            continue
        for name, (shared, line) in ren.items():
            s = s.replace(line + nl, '', 1) if (line + nl) in s else s.replace(line, '', 1)
            s, n = re.subn(r'\b' + re.escape(name) + r'\b', shared, s)
            stats['uses'] += n
            stats['macros'] += 1
        stats['files'] += 1
        if APPLY:
            f.write_bytes(s.encode('utf-8', 'surrogateescape'))
    print(dict(stats))
    if APPLY:
        ph = PORT / 'port.h'
        b = ph.read_bytes()
        if b'SMALL_DATA(' not in b:
            nl = b'\r\n' if b'\r\n' in b else b'\n'
            i = b.index(b'#define GUEST_R2 ')
            j = b.index(nl, i) + len(nl)
            b = b[:j] + PORT_H_BLOCK.replace('\n', nl.decode()).encode() + b[j:]
            ph.write_bytes(b)
            print('port.h: shared base macros added')


if __name__ == '__main__':
    main()
