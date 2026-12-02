"""Given the function alignment (tools/dol_align.py json) derive the PAL->NTSC *data* address map from absolute
addresses built by aligned code (lis/addi, lis+load/store, r13/r2 relative), and report inconsistencies."""
import sys, struct, json, collections, bisect
sys.path.insert(0, __file__.rsplit("tools", 1)[0] + "tools")
from dol import Dol

def consts(d, f, e, r13, r2):
    """yield (index, absolute-address) for each instruction in [f,e) that forms/uses an absolute address"""
    reg = {13: r13, 2: r2}; out = []
    o = d.a2f(f)
    for i in range((e - f) // 4):
        w = struct.unpack_from('>I', d.B, o + i * 4)[0]
        op = w >> 26; rd = (w >> 21) & 31; ra = (w >> 16) & 31; imm = w & 0xFFFF
        simm = imm - 0x10000 if imm & 0x8000 else imm
        if op == 15:
            if ra == 0: reg[rd] = (imm << 16) & 0xFFFFFFFF
            elif reg.get(ra) is not None: reg[rd] = (reg[ra] + (imm << 16)) & 0xFFFFFFFF
            else: reg.pop(rd, None)
        elif op == 14:
            if reg.get(ra) is not None:
                v = (reg[ra] + simm) & 0xFFFFFFFF
                out.append((i, v, 'a'))
                if ra not in (13, 2): reg[rd] = v
                else: reg.pop(rd, None)
            elif ra == 0: reg[rd] = simm & 0xFFFFFFFF
            else: reg.pop(rd, None)
        elif op == 24:                                  # ori
            if reg.get(rd if False else (w >> 21) & 31) is not None:
                ra2 = (w >> 21) & 31; rs = ra
                v = reg[ra2] | imm
                out.append((i, v, 'o')); reg[rs] = v
        elif op in (32, 34, 40, 42, 36, 38, 44, 48, 50, 52, 54, 33, 35, 41, 43, 37, 39, 45, 49, 51, 53, 55):
            if reg.get(ra) is not None:
                out.append((i, (reg[ra] + simm) & 0xFFFFFFFF, 'm'))
                if op in (32, 34, 40, 42, 44, 33, 35, 41, 43, 45) and rd != ra: reg.pop(rd, None)
            if op in (32, 34, 40, 42, 33, 35, 41, 43): reg.pop(rd, None)
    return out

if __name__ == "__main__":
    A, B = Dol(sys.argv[1]), Dol(sys.argv[2]); amap = json.load(open(sys.argv[3]))
    ra = A.detect_sda(); rb = B.detect_sda()
    print("PAL r13/r2", [hex(x) for x in ra], " NTSC", [hex(x) for x in rb])
    pairs = collections.defaultdict(collections.Counter)
    for fa, (fb, cls) in amap.items():
        fa = int(fa, 16); fb = int(fb, 16)
        if cls != 'consts': continue
        ea = A.func_end(fa); eb = B.func_end(fb)
        if ea - fa != eb - fb: continue
        ca = consts(A, fa, ea, *ra); cb = consts(B, fb, eb, *rb)
        if len(ca) != len(cb): continue
        for (i1, v1, k1), (i2, v2, k2) in zip(ca, cb):
            if i1 != i2: break
            pairs[v1][v2] += 1
    inc = {k: v for k, v in pairs.items() if len(v) > 1}
    print("distinct PAL absolute addresses seen:", len(pairs), " inconsistent (map to >1 NTSC):", len(inc))
    # shift histogram by region
    shifts = sorted((k, list(v)[0] - k) for k, v in pairs.items() if len(v) == 1 and k >= 0x80000000)
    regs = []; cur = None
    for k, s in shifts:
        if cur and cur[2] == s and k - cur[1] < 0x400000: cur[1] = k
        else:
            if cur: regs.append(cur)
            cur = [k, k, s, 0]
        cur[3] += 1
    regs.append(cur)
    print("piecewise-constant shift segments:", len(regs))
    for r in regs[:80]: print("  %08x-%08x shift %+x (%d addrs)" % tuple(r))
    json.dump({"%08x" % k: ["%08x" % x for x in v] for k, v in inc.items()}, open(sys.argv[4], "w"))
