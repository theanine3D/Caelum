"""leafgen.py - generate readable, register-exact C ports for the call-free leaf functions.

    python tools/leafgen.py [--max-ins N] [--stats] [--only ADDR,ADDR]    writes caelum/port/leaves_*
    python tools/leafgen.py --only-file LIST [--dol PAL_LAYOUT.dol] [--out DIR]    the builder (step 3): exactly that set

Candidates come from tools/port_plan.py: game-region functions that are not ported, make no call
(no bl, no bctrl, no tail call), contain no loop and no unsupported instruction. Each becomes
`port_leaf_<ADDR>(CPUState* ctx)`: one C statement per instruction (see port/leafops.h), so the
result registers, CR and XER match the original exactly. Outputs:

    port/leaves_gen.c      the functions (grouped by name cluster)
    port/leaves_gen.h      their prototypes
    port/leaves_table.inc  the `{ addr, fn, "name", 0 },` rows spliced into the table of port.c

Functions whose address is also referenced by a host hook (runtime/*.c literals) are left out.
The generated ports are gated by tools/port_fuzz.py (cold + in-situ differential fuzzing) and the
A/B gates; this file only decides what is liftable.
"""
import os, re, struct, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import port_plan

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'caelum', 'port', 'generated')

try:
    import capstone
    _md = capstone.Cs(capstone.CS_ARCH_PPC, capstone.CS_MODE_32 | capstone.CS_MODE_BIG_ENDIAN)
except Exception:
    _md = None


def asm(addr, w):
    if _md:
        for i in _md.disasm(struct.pack('>I', w), addr):
            return ('%s %s' % (i.mnemonic, i.op_str)).strip()
    return '0x%08X' % w


def s16(v):
    return v - 0x10000 if v & 0x8000 else v


def hexs(v):
    return '-0x%X' % -v if v < 0 else '0x%X' % v


def mask(mb, me):
    a = 0xFFFFFFFF >> mb
    b = (0xFFFFFFFF << (31 - me)) & 0xFFFFFFFF
    return (a & b) if mb <= me else (a | b)


class Reject(Exception):
    pass


def lift(addr, words):
    """-> list of C lines for the body, or raises Reject"""
    n = len(words)
    end = addr + 4 * n
    targets = set()
    # first pass: branch targets
    for i, w in enumerate(words):
        pc = addr + 4 * i
        op = w >> 26
        if op == 18:
            if w & 3:
                raise Reject('b abs/link')
            off = w & 0x3FFFFFC
            if off & 0x2000000:
                off -= 0x4000000
            t = pc + off
            if not (addr <= t < end) or t <= pc:
                raise Reject('b out/back')
            targets.add(t)
        elif op == 16:
            if w & 3:
                raise Reject('bc abs/link')
            off = w & 0xFFFC
            if off & 0x8000:
                off -= 0x10000
            t = pc + off
            if not (addr <= t < end) or t <= pc:
                raise Reject('bc out/back')
            targets.add(t)
    out = []
    last_terminal = False
    for i, w in enumerate(words):
        pc = addr + 4 * i
        op = w >> 26
        d = (w >> 21) & 31
        a = (w >> 16) & 31
        b = (w >> 11) & 31
        rc = w & 1
        simm = s16(w & 0xFFFF)
        uimm = w & 0xFFFF
        xo = (w >> 1) & 0x3FF
        stmts = []
        terminal = False

        def ea_d(upd=False):
            if a == 0:
                return hexs(simm & 0xFFFFFFFF) if simm < 0 else hexs(simm)
            return 'r[%d] + %s' % (a, hexs(simm)) if simm >= 0 else 'r[%d] - %s' % (a, hexs(-simm))

        def ea_x():
            return 'r[%d]' % b if a == 0 else 'r[%d] + r[%d]' % (a, b)

        def rec(x):
            return ['lf_rec(ctx, r[%d]);' % x] if rc else []
        if op == 14:
            stmts = ['r[%d] = %s;' % (d, ('(u32)%s' % hexs(simm)) if a == 0 else 'r[%d] + %s' % (a, hexs(simm)) if simm >= 0 else 'r[%d] - %s' % (a, hexs(-simm)))]
        elif op == 15:
            v = (simm << 16) & 0xFFFFFFFF
            stmts = ['r[%d] = 0x%08X;' % (d, v) if a == 0 else 'r[%d] = r[%d] + 0x%08X;' % (d, a, v)]
        elif op == 7:
            stmts = ['r[%d] = (u32)((s32)r[%d] * %d);' % (d, a, simm)]
        elif op == 24:
            stmts = ['r[%d] = r[%d] | 0x%X;' % (a, d, uimm)]
        elif op == 25:
            stmts = ['r[%d] = r[%d] | 0x%X;' % (a, d, uimm << 16)]
        elif op == 26:
            stmts = ['r[%d] = r[%d] ^ 0x%X;' % (a, d, uimm)]
        elif op == 27:
            stmts = ['r[%d] = r[%d] ^ 0x%X;' % (a, d, uimm << 16)]
        elif op == 28:
            stmts = ['r[%d] = r[%d] & 0x%X;' % (a, d, uimm), 'lf_rec(ctx, r[%d]);' % a]
        elif op == 29:
            stmts = ['r[%d] = r[%d] & 0x%X;' % (a, d, uimm << 16), 'lf_rec(ctx, r[%d]);' % a]
        elif op == 8:                                    # subfic
            stmts = ['lf_subfic(ctx, %d, %d, %d);' % (d, a, simm)]
        elif op in (12, 13):                             # addic / addic.
            stmts = ['lf_addic(ctx, %d, %d, %d);' % (d, a, simm)] + (['lf_rec(ctx, r[%d]);' % d] if op == 13 else [])
        elif op == 11:
            stmts = ['lf_cmp_s(ctx, %d, (s32)r[%d], %d);' % ((w >> 23) & 7, a, simm)]
        elif op == 10:
            stmts = ['lf_cmp_u(ctx, %d, r[%d], 0x%X);' % ((w >> 23) & 7, a, uimm)]
        elif op in (32, 34, 40, 42):
            fn = {32: 'mem_read32(ctx, @EA)', 34: 'mem_read8(ctx, @EA)', 40: 'mem_read16(ctx, @EA)',
                  42: '(u32)(s32)(s16)mem_read16(ctx, @EA)'}[op]
            stmts = ['r[%d] = %s;' % (d, fn.replace('@EA', '(%s)' % ea_d()))]
        elif op in (33, 35, 41, 43):
            fn = {33: 'mem_read32(ctx, @EA)', 35: 'mem_read8(ctx, @EA)', 41: 'mem_read16(ctx, @EA)',
                  43: '(u32)(s32)(s16)mem_read16(ctx, @EA)'}[op]
            if a == 0 or a == d:
                raise Reject('update form')
            stmts = ['{ u32 ea = %s; r[%d] = %s; r[%d] = ea; }' % (ea_d(), d, fn.replace('@EA', 'ea'), a)]
        elif op in (36, 38, 44):
            fn = {36: 'mem_write32(ctx, %s, r[%d]);', 38: 'mem_write8(ctx, %s, (u8)r[%d]);', 44: 'mem_write16(ctx, %s, (u16)r[%d]);'}[op]
            stmts = [fn % (ea_d(), d)]
        elif op in (37, 39, 45):
            fn = {37: 'mem_write32(ctx, ea, r[%d]);', 39: 'mem_write8(ctx, ea, (u8)r[%d]);', 45: 'mem_write16(ctx, ea, (u16)r[%d]);'}[op]
            if a == 0:
                raise Reject('update form')
            stmts = ['{ u32 ea = %s; %s r[%d] = ea; }' % (ea_d(), fn % d, a)]
        elif op == 48:
            stmts = ['{ f[%d] = (f64)lf_f32(mem_read32(ctx, %s)); ctx->ps1[%d] = f[%d]; }' % (d, ea_d(), d, d)]
        elif op == 50:
            stmts = ['f[%d] = lf_f64(mem_read64(ctx, %s));' % (d, ea_d())]
        elif op == 52:
            stmts = ['mem_write32(ctx, %s, lf_f32bits((f32)f[%d]));' % (ea_d(), d)]
        elif op == 54:
            stmts = ['mem_write64(ctx, %s, lf_f64bits(f[%d]));' % (ea_d(), d)]
        elif op == 21:                                   # rlwinm
            sh, mb, me = b, (w >> 6) & 31, (w >> 1) & 31
            m = mask(mb, me)
            stmts = ['r[%d] = %s;' % (a, ('r[%d] & 0x%08X' % (d, m)) if sh == 0 else 'lf_rotl(r[%d], %d) & 0x%08X' % (d, sh, m))] + rec(a)
        elif op == 20:                                   # rlwimi
            sh, mb, me = b, (w >> 6) & 31, (w >> 1) & 31
            m = mask(mb, me)
            stmts = ['r[%d] = (lf_rotl(r[%d], %d) & 0x%08X) | (r[%d] & 0x%08X);' % (a, d, sh, m, a, ~m & 0xFFFFFFFF)] + rec(a)
        elif op == 16:                                   # bc
            bo, bi = d, a
            if not (bo & 4):
                raise Reject('ctr branch')
            off = w & 0xFFFC
            if off & 0x8000:
                off -= 0x10000
            t = pc + off
            if bo & 0x10:
                stmts = ['goto L_%08X;' % t]
                terminal = True
            else:
                stmts = ['if (lf_bit(ctx, %d) == %d) goto L_%08X;' % (bi, (bo >> 3) & 1, t)]
        elif op == 18:
            off = w & 0x3FFFFFC
            if off & 0x2000000:
                off -= 0x4000000
            stmts = ['goto L_%08X;' % (pc + off)]
            terminal = True
        elif op == 19:
            if xo != 16 or (w & 1):
                raise Reject('op19 xo%d' % xo)
            bo, bi = d, a
            if not (bo & 4):
                raise Reject('bdnzlr')
            if bo & 0x10:
                stmts = ['return;']
                terminal = True
            else:
                stmts = ['if (lf_bit(ctx, %d) == %d) return;' % (bi, (bo >> 3) & 1)]
        elif op == 31:
            oe = bool(xo & 0x200)
            x9 = xo & 0x1FF
            arith = {266: 'add', 40: 'subf', 10: 'addc', 138: 'adde', 234: 'addme', 202: 'addze', 8: 'subfc',
                     136: 'subfe', 232: 'subfme', 200: 'subfze', 104: 'neg', 235: 'mullw', 491: 'divw', 459: 'divwu',
                     75: 'mulhw', 11: 'mulhwu'}
            if x9 in arith and not (oe and x9 in (75, 11)):
                stmts = ['lf_%s(ctx, %d, %d, %d, %d);' % (arith[x9], d, a, b, 1 if oe else 0)] + rec(d)
                sel = None
            elif oe and xo not in (535, 599, 663, 727, 536, 792, 824, 922, 954):   # xo values that carry bit 9 themselves
                raise Reject('OE')
            else:
                sel = xo & 0x3FF
            if sel is None:
                pass
            elif sel == 0:
                stmts = ['lf_cmp_s(ctx, %d, (s32)r[%d], (s32)r[%d]);' % ((w >> 23) & 7, a, b)]
            elif sel == 32:
                stmts = ['lf_cmp_u(ctx, %d, r[%d], r[%d]);' % ((w >> 23) & 7, a, b)]
            elif sel == 28:
                stmts = ['r[%d] = r[%d] & r[%d];' % (a, d, b)] + rec(a)
            elif sel == 444:
                stmts = ['r[%d] = r[%d];' % (a, d)] if d == b and not rc else ['r[%d] = r[%d] | r[%d];' % (a, d, b)] + rec(a)
            elif sel == 316:
                stmts = ['r[%d] = r[%d] ^ r[%d];' % (a, d, b)] + rec(a)
            elif sel == 124:
                stmts = ['r[%d] = ~(r[%d] | r[%d]);' % (a, d, b)] + rec(a)
            elif sel == 60:
                stmts = ['r[%d] = r[%d] & ~r[%d];' % (a, d, b)] + rec(a)
            elif sel == 412:
                stmts = ['r[%d] = r[%d] | ~r[%d];' % (a, d, b)] + rec(a)
            elif sel == 476:
                stmts = ['r[%d] = ~(r[%d] & r[%d]);' % (a, d, b)] + rec(a)
            elif sel == 284:
                stmts = ['r[%d] = ~(r[%d] ^ r[%d]);' % (a, d, b)] + rec(a)
            elif sel == 24:
                stmts = ['r[%d] = (r[%d] & 0x20) ? 0 : r[%d] << (r[%d] & 0x1F);' % (a, b, d, b)] + rec(a)
            elif sel == 536:
                stmts = ['r[%d] = (r[%d] & 0x20) ? 0 : r[%d] >> (r[%d] & 0x1F);' % (a, b, d, b)] + rec(a)
            elif sel == 792:
                stmts = ['lf_sraw(ctx, %d, r[%d], r[%d] & 0x3F);' % (a, d, b)] + rec(a)
            elif sel == 824:
                stmts = ['lf_sraw(ctx, %d, r[%d], %d);' % (a, d, b)] + rec(a)
            elif sel == 954:
                stmts = ['r[%d] = (u32)(s32)(s8)r[%d];' % (a, d)] + rec(a)
            elif sel == 922:
                stmts = ['r[%d] = (u32)(s32)(s16)r[%d];' % (a, d)] + rec(a)
            elif sel == 26:
                stmts = ['r[%d] = lf_cntlzw(r[%d]);' % (a, d)] + rec(a)
            elif sel == 23:
                stmts = ['r[%d] = mem_read32(ctx, %s);' % (d, ea_x())]
            elif sel == 87:
                stmts = ['r[%d] = mem_read8(ctx, %s);' % (d, ea_x())]
            elif sel == 279:
                stmts = ['r[%d] = mem_read16(ctx, %s);' % (d, ea_x())]
            elif sel == 343:
                stmts = ['r[%d] = (u32)(s32)(s16)mem_read16(ctx, %s);' % (d, ea_x())]
            elif sel == 151:
                stmts = ['mem_write32(ctx, %s, r[%d]);' % (ea_x(), d)]
            elif sel == 215:
                stmts = ['mem_write8(ctx, %s, (u8)r[%d]);' % (ea_x(), d)]
            elif sel == 407:
                stmts = ['mem_write16(ctx, %s, (u16)r[%d]);' % (ea_x(), d)]
            elif sel == 535:
                stmts = ['{ f[%d] = (f64)lf_f32(mem_read32(ctx, %s)); ctx->ps1[%d] = f[%d]; }' % (d, ea_x(), d, d)]
            elif sel == 599:
                stmts = ['f[%d] = lf_f64(mem_read64(ctx, %s));' % (d, ea_x())]
            elif sel == 663:
                stmts = ['mem_write32(ctx, %s, lf_f32bits((f32)f[%d]));' % (ea_x(), d)]
            elif sel == 727:
                stmts = ['mem_write64(ctx, %s, lf_f64bits(f[%d]));' % (ea_x(), d)]
            else:
                raise Reject('op31 xo%d' % sel)
        elif op == 59:
            x5 = (w >> 1) & 31
            c = (w >> 6) & 31
            if rc:
                raise Reject('fp Rc')
            if x5 in (28, 29, 30, 31):
                stmts = ['lf_fma(ctx, %d, %d, %d, %d, 1, %d, %d);' % (d, a, c, b, 1 if x5 in (28, 30) else 0, 1 if x5 in (30, 31) else 0)]
            elif x5 == 24:
                stmts = ['lf_fres(ctx, %d, %d);' % (d, b)]
            elif x5 == 21:
                stmts = ['f[%d] = (f64)(f32)DR_FADD(f[%d], f[%d]); ctx->ps1[%d] = f[%d];' % (d, a, b, d, d)]
            elif x5 == 20:
                stmts = ['f[%d] = (f64)(f32)DR_FSUB(f[%d], f[%d]); ctx->ps1[%d] = f[%d];' % (d, a, b, d, d)]
            elif x5 == 25:
                stmts = ['f[%d] = (f64)(f32)DR_FMUL(f[%d], f[%d]); ctx->ps1[%d] = f[%d];' % (d, a, c, d, d)]
            elif x5 == 18:
                stmts = ['f[%d] = (f64)(f32)DR_FDIV(f[%d], f[%d]); ctx->ps1[%d] = f[%d];' % (d, a, b, d, d)]
            else:
                raise Reject('op59')
        elif op == 63:
            x5 = (w >> 1) & 31
            c = (w >> 6) & 31
            if rc:
                raise Reject('fp Rc')
            if xo in (0, 32):                            # fcmpu / fcmpo
                stmts = ['lf_fcmp(ctx, %d, f[%d], f[%d]);' % ((w >> 23) & 7, a, b)]
            elif xo in (14, 15):                         # fctiw / fctiwz
                stmts = ['lf_fctiw(ctx, %d, %d, %d);' % (d, b, 1 if xo == 15 else 0)]
            elif xo == 136:                              # fnabs
                stmts = ['f[%d] = lf_f64(lf_f64bits(f[%d]) | 0x8000000000000000ull);' % (d, b)]
            elif x5 in (28, 29, 30, 31):
                stmts = ['lf_fma(ctx, %d, %d, %d, %d, 0, %d, %d);' % (d, a, c, b, 1 if x5 in (28, 30) else 0, 1 if x5 in (30, 31) else 0)]
            elif x5 == 23:                               # fsel
                stmts = ['f[%d] = (f[%d] >= 0.0) ? f[%d] : f[%d];' % (d, a, c, b)]
            elif x5 == 26:                               # frsqrte
                stmts = ['lf_frsqrte(ctx, %d, %d);' % (d, b)]
            elif xo == 72:
                stmts = ['f[%d] = f[%d];' % (d, b)]
            elif xo == 40:
                stmts = ['f[%d] = lf_f64(lf_f64bits(f[%d]) ^ 0x8000000000000000ull);' % (d, b)]
            elif xo == 264:
                stmts = ['f[%d] = lf_f64(lf_f64bits(f[%d]) & 0x7FFFFFFFFFFFFFFFull);' % (d, b)]
            elif xo == 12:
                stmts = ['f[%d] = (f64)(f32)f[%d]; ctx->ps1[%d] = f[%d];' % (d, b, d, d)]
            elif x5 == 21:
                stmts = ['f[%d] = DR_FADD(f[%d], f[%d]);' % (d, a, b)]
            elif x5 == 20:
                stmts = ['f[%d] = DR_FSUB(f[%d], f[%d]);' % (d, a, b)]
            elif x5 == 25:
                stmts = ['f[%d] = DR_FMUL(f[%d], f[%d]);' % (d, a, c)]
            elif x5 == 18:
                stmts = ['f[%d] = DR_FDIV(f[%d], f[%d]);' % (d, a, b)]
            else:
                raise Reject('op63 xo%d' % xo)
        else:
            raise Reject('op%d' % op)
        if pc in targets:
            out.append('L_%08X:;' % pc)
        text = asm(pc, w)
        for k, s in enumerate(stmts):
            out.append('    %s%s' % (s, ('  /* %08X %s */' % (pc, text)) if k == 0 else ''))
        last_terminal = terminal
    if not last_terminal:
        raise Reject('falls off the end')
    return out


def host_literals():
    s = set()
    for fn in os.listdir(os.path.join(ROOT, 'caelum', 'runtime')):
        if fn.endswith('.c') or fn.endswith('.h'):
            if fn.startswith('game_symbols') or fn.startswith('fast_dispatch'):
                continue
            t = open(os.path.join(ROOT, 'caelum', 'runtime', fn), encoding='utf-8', errors='replace').read()
            s.update(int(m, 16) for m in re.findall(r'0x(80[0-9A-Fa-f]{6})', t))
    return s


def main():
    a = sys.argv[1:]
    mx = int(a[a.index('--max-ins') + 1]) if '--max-ins' in a else 48
    only = set(int(x, 16) for x in a[a.index('--only') + 1].split(',')) if '--only' in a else None
    if '--only-file' in a:      # one hex address per line (# comments): the builder regenerates exactly the shipped set
        only = set(int(l.split('#')[0].split()[0], 16) for l in open(a[a.index('--only-file') + 1], encoding='utf-8')
                   if l.split('#')[0].strip())
    if '--dol' in a:            # a PAL-layout PsoV3.dol other than pso_ep3_extracted's (builder step 3)
        port_plan.DOL_PATH = a[a.index('--dol') + 1]
    out = a[a.index('--out') + 1] if '--out' in a else OUT
    os.makedirs(out, exist_ok=True)
    port_plan.INCLUDE_LEAVES = False
    d, ent, names, ported, info = port_plan.analyse()
    host = set() if '--only-file' in a else host_literals()   # a shipped list is already the decided set
    lifted, rejects = [], collections.Counter()
    for f in sorted(info):
        r = info[f]
        if f in ported or r['calls'] or r['ind'] or r['loops'] or r['n'] > mx or r['n'] == 0:
            continue
        if only is not None and f not in only:
            continue
        if f in host:
            rejects['host hook'] += 1
            continue
        words = []
        for i in range(r['n']):
            fo = d.a2f(f + 4 * i)
            words.append(struct.unpack_from('>I', d.B, fo)[0])
        # a function ends at its first unconditional blr (the entry extent may include padding)
        cut = None
        for i, w in enumerate(words):
            if w == 0x4E800020:
                # the last blr: every later forward target must stay inside, so cut after the LAST blr
                cut = i
        if cut is None:
            rejects['no blr'] += 1
            continue
        words = words[:cut + 1]
        try:
            body = lift(f, words)
        except Reject as e:
            rejects[str(e)] += 1
            continue
        lifted.append((f, names.get(f) or ('leaf_%08X' % f), body, len(words)))
    if '--stats' in a:
        print('liftable %d' % len(lifted))
        for k, v in rejects.most_common(30):
            print('  reject %-20s %d' % (k, v))
        return
    lifted.sort(key=lambda x: (port_plan.cluster_of(x[1]), x[0]))
    c = ['/* leaves_gen.c - GENERATED by tools/leafgen.py (do not edit): register-exact ports of call-free leaf',
         ' * functions, one C statement per PowerPC instruction (see leafops.h). Gated by tools/port_fuzz.py. */',
         '#include "leafops.h"', '#include "leaves_gen.h"', '']
    h = ['/* leaves_gen.h - GENERATED by tools/leafgen.py */', '#ifndef PSO_LEAVES_GEN_H', '#define PSO_LEAVES_GEN_H',
         '#include "port.h"', '']
    t = ['/* leaves_table.inc - GENERATED by tools/leafgen.py: rows of the port table (included by port.c) */']
    cur = None
    for f, nm, body, n in lifted:
        cl = port_plan.cluster_of(nm)
        if cl != cur:
            c.append('/* ---- %s ---- */\n' % cl)
            cur = cl
        c.append('/* %s (original: 0x%08X, %d instructions) */' % (nm, f, n))
        c.append('void port_leaf_%08X(CPUState* ctx) {' % f)
        c.append('    u32* r = ctx->gpr;')
        c.append('    f64* f = ctx->fpr;')
        c.append('    (void)r; (void)f;')
        c.extend(body)
        c.append('}\n')
        h.append('void port_leaf_%08X(CPUState* ctx);' % f)
        t.append('    { 0x%08Xu, port_leaf_%08X, "%s", 0 },' % (f, f, nm))
    h.append('\n#endif')
    open(os.path.join(out, 'leaves_gen.c'), 'w', encoding='utf-8', newline='\n').write('\n'.join(c) + '\n')
    open(os.path.join(out, 'leaves_gen.h'), 'w', encoding='utf-8', newline='\n').write('\n'.join(h) + '\n')
    open(os.path.join(out, 'leaves_table.inc'), 'w', encoding='utf-8', newline='\n').write('\n'.join(t) + '\n')
    print('leafgen: %d leaf ports written (rejected: %s)' % (len(lifted), dict(rejects.most_common(6))))


if __name__ == '__main__':
    main()
