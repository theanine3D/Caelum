"""Generic GameCube DOL helper: address mapping, function starts, string/code references.

    from dol import Dol
    d = Dol('iwanagaD.dol')
    d.funcs            # sorted function start addresses (bl targets + prologues after blr)
    d.func_of(addr)    # containing function start
    d.refs_to(addr)    # code addresses that build `addr` via lis/addi|ori, or load it via r13/r2
"""
import struct, bisect, re

class Dol:
    def __init__(self, path, r13=None, r2=None):
        self.B = open(path, 'rb').read()
        B = self.B
        self.O = struct.unpack_from('>18I', B, 0)
        self.A = struct.unpack_from('>18I', B, 0x48)
        self.S = struct.unpack_from('>18I', B, 0x90)
        self.text = [(self.A[k], self.O[k], self.S[k]) for k in range(7) if self.O[k]]
        self.r13, self.r2 = r13, r2
        self._funcs = None

    def a2f(self, a):
        for k in range(18):
            if self.O[k] and self.A[k] <= a < self.A[k] + self.S[k]:
                return self.O[k] + a - self.A[k]
        return None

    def f2a(self, f):
        for k in range(18):
            if self.O[k] and self.O[k] <= f < self.O[k] + self.S[k]:
                return self.A[k] + f - self.O[k]
        return None

    def u32(self, a):
        return struct.unpack_from('>I', self.B, self.a2f(a))[0]

    def cstr(self, a):
        f = self.a2f(a)
        return self.B[f:self.B.index(b'\0', f)]

    def words(self):
        for a, o, s in self.text:
            for i in range(0, s, 4):
                yield a + i, struct.unpack_from('>I', self.B, o + i)[0]

    @property
    def funcs(self):
        if self._funcs is None:
            st = set()
            prev = None
            for a, w in self.words():
                if w >> 26 == 18 and (w & 3) == 1:            # bl
                    off = w & 0x3FFFFFC
                    if off & 0x2000000: off -= 0x4000000
                    st.add((a + off) & 0xFFFFFFFF)
                ends = prev is not None and (prev == 0x4E800020 or prev == 0x4E800420 or
                                             (prev >> 26 == 18 and (prev & 3) == 0))   # blr / bctr / b
                if ends and (w >> 16 == 0x9421 or w == 0x7C0802A6):   # then stwu / mflr: a new function
                    st.add(a)
                prev = w
            lo = min(a for a, _, _ in self.text); hi = max(a + s for a, _, s in self.text)
            self._funcs = sorted(x for x in st if lo <= x < hi)
        return self._funcs

    def func_of(self, a):
        i = bisect.bisect_right(self.funcs, a) - 1
        return self.funcs[i] if i >= 0 else None

    def func_end(self, f):
        i = bisect.bisect_right(self.funcs, f)
        return self.funcs[i] if i < len(self.funcs) else f + 4

    def detect_sda(self):
        """r13/r2 from the __init_registers pattern: lis r13,hi / ori|addi r13,r13,lo."""
        found = {}
        for a, w in self.words():
            if w >> 26 == 15 and (w >> 16) & 31 == 0 and (w >> 21) & 31 in (2, 13):
                r = (w >> 21) & 31
                n = self.u32(a + 4)
                if (n >> 26) in (24, 14) and (n >> 21) & 31 == r and (n >> 16) & 31 == r:
                    lo = n & 0xFFFF
                    v = ((w & 0xFFFF) << 16) + (lo - 0x10000 if (n >> 26 == 14 and lo & 0x8000) else lo)
                    found.setdefault(r, v & 0xFFFFFFFF)
        self.r13, self.r2 = found.get(13), found.get(2)
        return self.r13, self.r2

    def build_refs(self):
        """Map target address -> list of code addresses referencing it."""
        refs = {}
        ws = list(self.words())
        for i, (a, w) in enumerate(ws):
            op = w >> 26
            if op == 15 and (w >> 16) & 31 == 0:
                r = (w >> 21) & 31; hi = (w & 0xFFFF) << 16
                for a2, x in ws[i + 1:i + 16]:
                    if (x >> 26) in (14, 24) and (x >> 16) & 31 == r:
                        lo = x & 0xFFFF
                        v = (hi + (lo - 0x10000 if (x >> 26 == 14 and lo & 0x8000) else lo)) & 0xFFFFFFFF
                        refs.setdefault(v, []).append(a)
                        break
                    if (x >> 26) in (32, 34, 40, 42, 36, 38, 44, 48, 52) and (x >> 16) & 31 == r:
                        lo = x & 0xFFFF
                        v = (hi + (lo - 0x10000 if lo & 0x8000 else lo)) & 0xFFFFFFFF
                        refs.setdefault(v, []).append(a)
                        break
            elif op in (14, 32, 34, 40, 42, 36, 38, 44, 48, 52) and (w >> 16) & 31 in (2, 13):
                base = self.r13 if (w >> 16) & 31 == 13 else self.r2
                if base is None: continue
                lo = w & 0xFFFF
                v = (base + (lo - 0x10000 if lo & 0x8000 else lo)) & 0xFFFFFFFF
                refs.setdefault(v, []).append(a)
        self.refs = refs
        return refs

    def build_refs_flow(self):
        """Like build_refs, but tracks constants through registers within each function, so
        `lis rB,pool@ha / addi rB,rB,pool@l ... addi r5,rB,off` yields a ref to pool+off."""
        refs = {}
        fs = self.funcs
        fset = set(fs)
        reg = {}
        for a, w in self.words():
            if a in fset:
                reg = {13: self.r13, 2: self.r2}
            op = w >> 26
            rd = (w >> 21) & 31; ra = (w >> 16) & 31; imm = w & 0xFFFF
            simm = imm - 0x10000 if imm & 0x8000 else imm
            if op == 15:                                   # lis / addis
                if ra == 0:
                    reg[rd] = (imm << 16) & 0xFFFFFFFF
                elif reg.get(ra) is not None:
                    reg[rd] = (reg[ra] + (imm << 16)) & 0xFFFFFFFF
                else:
                    reg.pop(rd, None)
            elif op == 14:                                 # addi / li
                if ra == 0:
                    reg[rd] = simm & 0xFFFFFFFF
                elif reg.get(ra) is not None:
                    v = (reg[ra] + simm) & 0xFFFFFFFF
                    if v >= 0x80000000: refs.setdefault(v, []).append(a)
                    reg[rd] = v
                else:
                    reg.pop(rd, None)
            elif op == 24:                                 # ori
                src = rd; dst = ra
                if reg.get(src) is not None:
                    v = reg[src] | imm
                    if v >= 0x80000000: refs.setdefault(v, []).append(a)
                    reg[dst] = v
                else:
                    reg.pop(dst, None)
            elif op in (32, 34, 40, 42, 48, 50):           # loads: note address, clobber rd
                if reg.get(ra) is not None:
                    refs.setdefault((reg[ra] + simm) & 0xFFFFFFFF, []).append(a)
                reg.pop(rd, None)
            elif op in (36, 38, 44, 52, 54):               # stores
                if reg.get(ra) is not None:
                    refs.setdefault((reg[ra] + simm) & 0xFFFFFFFF, []).append(a)
            elif op == 31:                                 # mr (or rA,rS,rS) keeps constants
                xo = (w >> 1) & 0x3FF
                rb = (w >> 11) & 31
                if xo == 444 and rd == rb:
                    if reg.get(rd) is not None: reg[ra] = reg[rd]
                    else: reg.pop(ra, None)
                else:
                    reg.pop(rd, None); reg.pop(ra, None)
            elif op == 18 and (w & 1):                     # bl clobbers volatiles
                for r in (0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12): reg.pop(r, None)
            elif op in (7, 21, 20, 28, 29, 23):
                reg.pop(ra if op in (21, 20, 28, 29, 23) else rd, None)
        self.refs = refs
        return refs

    def strings(self, minlen=4):
        for m in re.finditer(rb'[\x20-\x7e\t\n]{%d,}\x00' % minlen, self.B):
            a = self.f2a(m.start())
            if a is not None:
                yield a, m.group()[:-1].decode('latin1')
