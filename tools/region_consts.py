"""region_consts.py - NTSC copies of ports whose only change is a handful of small immediates (message / animation ids, ...).

For a port function whose PAL and NTSC bodies have the same instructions and differ only in small immediates (li / cmpwi / addi ...),
the pairs (PAL immediate -> NTSC immediate) come from the aligned instructions and are applied to the port's C source in ONE regex
pass (so 0x2b1 -> 0x2b4 cannot be chased by a later 0x2b4 -> ...). Refuses (the port stays blocked) when a PAL value maps to two NTSC
values or does not occur in the port source."""
import os, re

import capstone

_md = capstone.Cs(capstone.CS_ARCH_PPC, capstone.CS_MODE_32 | capstone.CS_MODE_BIG_ENDIAN)
IMM_OPS = ('li', 'cmpwi', 'cmplwi', 'addi', 'subi', 'ori', 'andi.', 'cmpw', 'rlwinm')


def _insns(dol, f, end):
    o = dol.a2f(f)
    return [(i.address, i.mnemonic, i.op_str) for i in _md.disasm(dol.B[o:o + end - f], f)]


def immediate_map(A, B, pf, nf):
    """-> ({pal: ntsc}, error or None)"""
    la, lb = _insns(A, pf, A.func_end(pf)), _insns(B, nf, B.func_end(nf))
    if len(la) != len(lb):
        return {}, 'different instruction count'
    m = {}
    for x, y in zip(la, lb):
        if x[1] != y[1]:
            return {}, 'different instruction %s / %s' % (x[1], y[1])
        if x[2] == y[2] or x[1] not in IMM_OPS:
            continue
        va, vb = re.findall(r'-?0x[0-9a-f]+|-?\d+$', x[2]), re.findall(r'-?0x[0-9a-f]+|-?\d+$', y[2])
        if not va or not vb:
            continue
        a, b = int(va[-1], 0), int(vb[-1], 0)
        if a != b and 0 < a < 0x1000 and 0 < b < 0x1000:
            if m.get(a, b) != b:
                return {}, 'PAL value 0x%X maps to two NTSC values' % a
            m[a] = b
    return m, None


def function_span(text, cname):
    mo = re.search(r'(?:static\s+)?(?:inline\s+)?\w+[\s\*]+%s\s*\([^)]*\)\s*\{' % re.escape(cname), text)
    if not mo:
        return None
    depth, i = 1, mo.end()
    while depth and i < len(text):
        depth += (text[i] == '{') - (text[i] == '}')
        i += 1
    return mo.end(), i - 1


def apply(src_dir, cnames, mapping):
    """rewrite the bodies of the functions `cnames` (the port and its static helpers, all in one file) somewhere under src_dir/port
    -> (file or None, error or None)"""
    if isinstance(cnames, str):
        cnames = [cnames]
    for dp, _, fn in os.walk(os.path.join(src_dir, 'port')):
        for f in fn:
            if not f.endswith('.c'):
                continue
            p = os.path.join(dp, f)
            t = open(p, encoding='utf-8', errors='surrogateescape').read()
            spans = [function_span(t, c) for c in cnames]
            if not spans[0]:
                continue
            if not all(spans):
                return None, 'function(s) not found: ' + ', '.join(c for c, sp in zip(cnames, spans) if not sp)
            seen = set()

            def sub(mo):
                v = int(mo.group(0), 0)
                if v in mapping:
                    seen.add(v)
                    return '0x%X' % mapping[v] if mo.group(0).lower().startswith('0x') else str(mapping[v])
                return mo.group(0)
            for sp in sorted(spans, reverse=True):
                body = t[sp[0]:sp[1]]
                nb = re.sub(r'(?<![0-9A-Za-z_.])(?:0[xX][0-9A-Fa-f]+|\d+)(?![0-9A-Za-z_.])', sub, body)
                t = t[:sp[0]] + nb + t[sp[1]:]
            missing = sorted(set(mapping) - seen)
            if missing:
                return None, 'PAL values not found in the port source: ' + ', '.join('0x%X' % v for v in missing)
            open(p, 'w', encoding='utf-8', newline='\n', errors='surrogateescape').write(t)
            return p, None
    return None, 'port function %s not found' % cnames[0]
