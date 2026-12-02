"""port_helpers.py - readable ports, cleanup Phase 1c (pso_ep3_port_readability_plan.md): give the file-local helper
functions of the port sources (sf55, wf55, fd110, fma57, st42, method17 ...) names that say what they do. Each file
keeps its own static copy (moving them into one header could reorder the compiled functions), so this is a pure
rename inside each file and the compiled code stays byte-identical.

    python tools/port_helpers.py            report: renamed / left as they are, per rule
    python tools/port_helpers.py --apply    rename

Rules look at the helper's body (its own name blanked); a helper no rule recognises keeps its name. Two helpers of
one file that would get the same name get _2, _3.
"""
import collections, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
PORT = R / 'caelum' / 'port'
APPLY = '--apply' in sys.argv
DEF = re.compile(r'^static\s+(?:inline\s+)?([\w\s\*]+?)\b([a-z][a-z0-9_]{0,9}?\d+[a-z0-9]?|r2f|sp1|r32|w32|r16|w16|r8|w8|rd8|rd16|rd32|wr8|wr16|wr32|s16w|f32r)\s*\(([^)]*)\)\s*\{', re.M)


def fma_name(body, returns_value):
    m = re.search(r'ppc_fma\([^,]+,[^,]+,[^,]+,[^,]+,\s*(true|false)\s*,\s*(true|false)\s*,\s*(true|false)', body)
    if not m:
        m2 = re.search(r'fma_s\([^,]+,[^,]+,[^,]+,[^,]+,\s*(true|false)\s*,\s*(true|false)\)', body)
        if not m2:
            return None
        single, sub, neg = 'true', m2.group(1), m2.group(2)
    else:
        single, sub, neg = m.groups()
    op = ('fnm' if neg == 'true' else 'fm') + ('sub' if sub == 'true' else 'add') + ('s' if single == 'true' else '')
    return op if returns_value else op + '_to_fpr'


S = r'\s*'
RULES = [   # (regex that must match the WHOLE body between the braces, spaces normalised; name or None = fma_name)
    (r'\w+->fpr\[(\w+)\]=\w+->ps1\[\1\]=(\w+);', 'set_fpr'),
    (r'\w+->fpr\[(\w+)\]=(\w+);\w+->ps1\[\1\]=\2;', 'set_fpr'),
    (r'\w+->fpr\[(\w+)\]=\((?:f64|double)\)\((?:f32|float)\)\w+;\w+->ps1\[\1\]=\w+->fpr\[\1\];', 'set_fpr_single'),
    (r'\w+->fpr\[\w+\]=\w+;', 'set_fpr_ps0'),
    (r'union\{(?:float|f32)f;u32u;\}(\w+)=\{\((?:float|f32)\)\w+\};g_w32\(\w+,\w+,\1\.u\);', 'write_f32'),
    (r'g_w32\(\w+,\w+,lf_f32bits\(\(f32\)\w+->fpr\[\w+\]\)\);', 'store_fpr_f32'),
    (r'union\{u64u;doubled;\}(\w+)=\{\(\(u64\)g_u32\(\w+,\w+\)<<32\)\|g_u32\(\w+,\w+\+4\)\};return\1\.d;', 'read_f64'),
    (r'returnlf_f64\(\(\(u64\)g_u32\(\w+,\w+\)<<32\)\|g_u32\(\w+,\w+\+4\)\);', 'read_f64'),
    (r'return\((?:double|f64)\)\((?:float|f32)\)\w+;', 'round_to_single'),
    (r'(?:(?:double|f64)\w+(?:=0)?;)?(?:if\()?ppc_fma\([^;]*\)\)?[^;{}]*;(?:return\w+;)?', None),
    (r'returnfma_s\([^;]*\);', None),
    (r'returnmem_read32\(\w+,\w+\);', 'read_u32'),
    (r'returnmem_read16\(\w+,\w+\);', 'read_u16'),
    (r'returnmem_read8\(\w+,\w+\);', 'read_u8'),
    (r'mem_write32\(\w+,\w+,\w+\);', 'write_u32'),
    (r'mem_write16\(\w+,\w+,\(u16\)\w+\);', 'write_u16'),
    (r'mem_write8\(\w+,\w+,\(u8\)\w+\);', 'write_u8'),
    (r'returnbits_f32\(mem_read32\(\w+,GUEST_R2\+\(u32\)\w+\)\);', 'read_toc_f32'),
    (r'returng_u32\(\w+,g_u32\(\w+,\w+\+\w+\)\+\w+\);', 'virtual_method'),
    (r'guest_call\(\w+,PSO3_SE_Play\w*,\w+(?:,0)*\);', 'play_sound'),
    (r'return\(u32\)\(s32\)\(s16\)\w+;', 'sign_extend16'),
]


def body_of(s, m):
    i, depth = m.end(), 1
    while depth and i < len(s):
        depth += {'{': 1, '}': -1}.get(s[i], 0)
        i += 1
    return s[m.start():i]


def name_for(name, body):
    head = body[:body.index('{')]
    inner = re.sub(r'/\*.*?\*/|//[^\n]*', '', body[body.index('{') + 1:body.rindex('}')], flags=re.S)
    compact = re.sub(r'\s+', '', inner)   # spaces removed: the patterns are written without them
    for rx, new in RULES:
        if re.fullmatch(rx, compact):
            if new is None:
                return fma_name(re.sub(r'\s+', ' ', inner), not head.lstrip().startswith(('static void', 'static inline void')))
            return new
    return None


def main():
    stats = collections.Counter()
    files = sorted(f for f in PORT.rglob('*.c') if not (set(f.parts) & {'draft', '_split_done', 'generated'}))
    for f in files:
        s = f.read_bytes().decode('utf-8', 'surrogateescape')
        words = set(re.findall(r'\b[A-Za-z_]\w*\b', s))
        ren, taken = {}, collections.Counter()
        for m in DEF.finditer(s):
            old = m.group(2)
            new = name_for(old, body_of(s, m))
            if not new or old in ren:
                stats['kept'] += 0 if old in ren else 1
                continue
            taken[new] += 1
            cand = new if taken[new] == 1 else f'{new}_{taken[new]}'
            while cand in words and cand != old:
                taken[new] += 1
                cand = f'{new}_{taken[new]}'
            ren[old] = cand
            words.add(cand)
            stats['renamed'] += 1
            stats['to_' + new] += 1
        if ren and APPLY:
            pat = re.compile(r'\b(' + '|'.join(re.escape(o) for o in sorted(ren, key=len, reverse=True)) + r')\b')
            f.write_bytes(pat.sub(lambda m: ren[m.group(1)], s).encode('utf-8', 'surrogateescape'))
        if ren:
            stats['files'] += 1
    for k, v in sorted(stats.items(), key=lambda kv: (not kv[0].startswith(('renamed', 'kept', 'files')), -kv[1])):
        print(f'{k:24s} {v}')


if __name__ == '__main__':
    main()
