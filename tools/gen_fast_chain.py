"""gen_fast_chain.py - write caelum/runtime/fast_chain.h (performance work, pso_ep3_perf_profile.md rank 2).

Every address in fast_dispatch.h's fast_hook_addr goes through recomp_host_call, which walks the whole host-hook chain
(recomp_host_call_inner: about 30 feature checks plus the OS/SDK switch) before the port dispatch. Most of those
addresses are there only because they are ported: no hook can ever match them, and the chain is ~125 ns of pure
overhead per call (41% of a battle frame).

This script lists the addresses for which the chain provably does nothing ("port-only"). For them, host.c skips
recomp_host_call_inner and the same checks in pso_port_entry. Everything else still runs exactly as before: the guest
bypass, fast_com_call, skip_intro_call, ui_entry (widescreen UI tracking) and the port dispatch.

An address is port-only when ALL of these hold:
  * it is in fast_hook_addr (other addresses never reach the hooks);
  * no hook source mentions it as a literal outside comments: runtime/*.c, *.h, *.inc (except the data tables
    game_symbols.c and canonical_*.inc, the generated fast_*.h and fntest.c, a separate test program), every .inc a
    runtime source #includes from another folder (2026-11-25: port/figure_skin_addrs.inc and figure_sound_addrs.inc,
    the hook tables of figure_skin.h, were missed, so every per-card model and sound hook was skipped), and the two
    hook functions outside runtime/ (port/net/net_ave.c + net_host.h: net_host_call; port/ui/pc_prompts.c). A literal
    in code counts wherever it is (table, macro, string, compare): only comments are left out, and (2026-11-24) the
    target of a call - `guest_call(ctx, 0x...)`, `host_guest_call(ctx, 0x...)`, `host_guest_call_original(ctx, 0x...)`,
    or a named constant (enum / #define) that is used nowhere but as such a target. Calling a function does not hook
    it: before this, a host feature that merely called PSO3_Nj_PushMatrix or memset sent every call of those functions
    through the whole chain (the battle-opening slowdown of 2026-11-24, ~7,000 extra chain walks per frame);
  * it lies in no address range a hook source tests (address/addr compared with two code literals on one line),
    apart from the reviewed RANGE_OK prefilters below, which only narrow a literal match.

The default is safe: an address missing from the list takes the full chain. CMake regenerates this header on every
build in which a scanned source changed, so a hook that gains a literal is never skipped.

    python tools/gen_fast_chain.py [--out PATH]
"""
import glob, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RT = os.path.join(ROOT, 'caelum', 'runtime')
OUT = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else os.path.join(RT, 'fast_chain.h')

# range tests reviewed by hand: each only prefilters before an exact literal match, or runs outside the skipped chain
RANGE_OK = {
    (0x8000C000, 0x80317000),   # recomp_host_call: the port dispatch range (still runs for port-only addresses)
    (0x8014E000, 0x80184000),   # ui_entry / host_guest_call UI tracking (still runs for port-only addresses)
    (0x801F0000, 0x80316000),   # figure_skin_call prefilter; then exact figure_skin_classes literals
}


def sources():
    out = []
    for pat in ('*.c', '*.h', '*.inc'):
        for p in glob.glob(os.path.join(RT, pat)):
            b = os.path.basename(p)
            if '.bak' in b or b in ('game_symbols.c', 'fast_dispatch.h', 'fast_chain.h', 'fntest.c') or b.startswith('canonical_') and b.endswith('.inc'):
                continue
            out.append(p)
    out += [os.path.join(ROOT, 'caelum', 'port', 'net', 'net_ave.c'), os.path.join(ROOT, 'caelum', 'port', 'net', 'net_host.h'),
            os.path.join(ROOT, 'caelum', 'port', 'ui', 'pc_prompts.c')]
    # hook tables a runtime source includes from elsewhere: #include "../port/figure_skin_addrs.inc"
    for p in list(out):
        if os.path.dirname(p) != RT:continue
        for name in re.findall(r'#\s*include\s+"([^"]+\.inc)"', open(p, encoding='utf-8', errors='replace').read()):
            target = os.path.normpath(os.path.join(RT, name))
            if os.path.dirname(target) != RT and os.path.isfile(target) and target not in out:out.append(target)
    return sorted(p for p in out if '.bak' not in os.path.basename(p))


NL, BACKSLASH, QUOTES = chr(10), chr(92), chr(34) + chr(39)


def strip_comments(text):
    """C source with /* */ and // comments blanked (newlines kept); string and character literals are kept whole"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c in QUOTES:
            j = i + 1
            while j < n and text[j] != c and text[j] != NL:
                j += 2 if text[j] == BACKSLASH else 1
            out.append(text[i:j + 1]); i = j + 1
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2); j = n if j < 0 else j + 2
            out.append(''.join(ch if ch == NL else ' ' for ch in text[i:j])); i = j
        elif text.startswith('//', i):
            j = text.find(NL, i); j = n if j < 0 else j
            i = j
        else:
            out.append(c); i += 1
    return ''.join(out)


CALL = r'\b(?:guest_call|host_guest_call|host_guest_call_original)\s*\(\s*[A-Za-z_][A-Za-z_0-9>.-]*\s*,\s*'
CALL_LIT = re.compile(CALL + r'0x(80[0-9A-Fa-f]{6})u?\b')
CALL_NAME = re.compile(CALL + r'([A-Z_][A-Z0-9_]*)\b')
NAME_DEF = re.compile(r'(?:#define\s+([A-Z_][A-Z0-9_]*)\s+|\b([A-Z_][A-Z0-9_]*)\s*=\s*)0x(80[0-9A-Fa-f]{6})u?\b')
# addresses that only host.c's early GX-entry path may hook (recomp_host_call_impl handles them before the chain)
EARLY_GX = {0x803348F4, 0x80338378}


def main():
    fd = open(os.path.join(RT, 'fast_dispatch.h'), encoding='utf-8').read()
    lo = int(re.search(r'#define FAST_CODE_LO 0x([0-9A-F]+)u', fd).group(1), 16)
    hi = int(re.search(r'#define FAST_CODE_HI 0x([0-9A-F]+)u', fd).group(1), 16)
    hook = set(int(x, 16) for x in re.findall(r'0x([0-9A-F]{8})u', re.search(r'fast_hook_addr\[\] = \{(.*?)\};', fd, re.S).group(1)))
    literal, ranges = set(), set()
    var = r'\b(?:address|addr)\s*(?:>=|<=|<|>)\s*0x(80[0-9A-Fa-f]{6})u?'
    srcs = sources()
    texts = {path: strip_comments(open(path, encoding='utf-8', errors='replace').read()) for path in srcs}
    # named constants used only as call targets: their defining literal is not a hook either
    defs, other_use = {}, set()
    for text in texts.values():
        for m in NAME_DEF.finditer(text):
            defs.setdefault(m.group(1) or m.group(2), set()).add(int(m.group(3), 16))
    for text in texts.values():
        targets = set(m.start(1) for m in CALL_NAME.finditer(text))
        for name in defs:
            for m in re.finditer(r'\b' + name + r'\b', text):
                after = text[m.end():m.end() + 40]
                if m.start() in targets or re.match(r'\s*=\s*0x80', after) or text[max(0, m.start() - 9):m.start()].endswith('#define '):
                    continue
                other_use.add(name)
    call_only_defs = {name for name in defs if name not in other_use}
    gx_elsewhere = []
    for path, text in texts.items():
        for line in text.split(NL):
            skip_at = set(m.start(1) for m in CALL_LIT.finditer(line))
            for d in NAME_DEF.finditer(line):
                if (d.group(1) or d.group(2)) in call_only_defs:
                    skip_at.add(d.start(3))
            for m in re.finditer(r'0x(80[0-9A-Fa-f]{6})u?\b', line):
                if m.start(1) in skip_at:
                    continue
                a = int(m.group(1), 16)
                literal.add(a)
                if a in EARLY_GX and os.path.basename(path) != 'host.c':
                    gx_elsewhere.append((os.path.basename(path), '%08X' % a))
            bounds = [int(x, 16) for x in re.findall(var, line)]
            bounds = [b for b in bounds if lo <= b <= hi]
            if len(bounds) >= 2:
                ranges.add((min(bounds), max(bounds)))
    if gx_elsewhere:   # a new hook on GXBegin / GXCallDisplayList outside host.c would be skipped by the early path
        sys.exit('gen_fast_chain: GX entry addresses mentioned outside host.c %s: add that hook to host.c gx_entry_hook' % gx_elsewhere)
    unreviewed = sorted(r for r in ranges if r not in RANGE_OK)
    skip = sorted(a for a in hook if a not in literal and not any(a0 <= a <= a1 for a0, a1 in unreviewed))
    out = ['/* GENERATED by tools/gen_fast_chain.py - do not edit. See that script. */',
           '#ifndef FAST_CHAIN_H', '#define FAST_CHAIN_H', '',
           '#define FAST_CHAIN_LO 0x%08Xu' % lo, '#define FAST_CHAIN_HI 0x%08Xu' % hi, '',
           '/* address ranges hook sources test, so their addresses always take the full chain: */']
    out += ['/*   0x%08X-0x%08X */' % r for r in unreviewed]
    out += ['', '/* %d of %d hooked addresses are port-only: no hook can match them (%d sources scanned) */' % (len(skip), len(hook), len(srcs)),
            'static const u32 fast_chain_skip_addr[] = {']
    for i in range(0, len(skip), 8):
        out.append('    ' + ' '.join('0x%08Xu,' % v for v in skip[i:i + 8]))
    out += ['};', '', '#endif', '']
    text = '\n'.join(out)
    old = open(OUT, encoding='utf-8').read() if os.path.exists(OUT) else None
    if text != old:                    # unchanged output keeps its timestamp: no needless host.c rebuild
        open(OUT, 'w', encoding='utf-8', newline='\n').write(text)
    print('%s: %d port-only of %d hooked addresses; ranges always chained: %s' %
          (OUT, len(skip), len(hook), ', '.join('%08X-%08X' % r for r in unreviewed)))


if __name__ == '__main__':
    main()
