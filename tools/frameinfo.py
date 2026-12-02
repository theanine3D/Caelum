"""frameinfo.py - the stack frame an original function sets up.

    python tools/frameinfo.py 0x8025AF90 [...]

A port written in C has no stack frame, but the original does: `stwu r1,-N(r1)`, the saved LR, and
the callee-saved registers it spills (`stmw r29,0x14(r1)`, `stw r31,0xc(r1)`, `stfd f31,...`).
Those words stay in memory after the function returns and uninitialised stack reads elsewhere pick
them up - a port that skips them changes what such reads see (found: a halfword 0x5600
that reached the AI context through an uninitialised stack read). port.c's wrapper replays this
prologue for every hand port that has a row in port/generated/ports_frames.inc; tools/portmerge.py writes the
rows with frame_rows() below.

Row: { addr, size, nops, { {kind, reg, off}, ... } }  kinds: 1 stw rN, 2 stmw rN.., 3 stfd fN,
4 psq_st fN (both lanes as singles at off), 5 the LR (stw r0 after mflr r0).
"""
import os, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_DOL = open(os.path.join(ROOT, 'pso_ep3_extracted', 'PsoV3.dol'), 'rb').read()
_O = struct.unpack_from('>18I', _DOL, 0)
_A = struct.unpack_from('>18I', _DOL, 0x48)
_S = struct.unpack_from('>18I', _DOL, 0x90)

K_STW, K_STMW, K_STFD, K_PSQ, K_LR = 1, 2, 3, 4, 5


def word(a):
    for s in range(18):
        if _O[s] and _A[s] <= a < _A[s] + _S[s]:
            return struct.unpack_from('>I', _DOL, _O[s] + a - _A[s])[0]
    return None


def s16(v):
    return v - 0x10000 if v & 0x8000 else v


def frame(addr, limit=40):
    """-> (size, [(kind, reg, off), ...]) or None when the function has no stwu r1 frame"""
    w = word(addr)
    if w is None:
        return None
    # first instruction (possibly after a mflr) must be stwu r1,-N(r1)
    size = None
    ops = []
    r0_is_lr = False
    written = set()
    pc = addr
    for i in range(limit):
        w = word(pc)
        if w is None:
            break
        op = w >> 26
        d = (w >> 21) & 31
        a = (w >> 16) & 31
        b = (w >> 11) & 31
        simm = s16(w & 0xFFFF)
        xo = (w >> 1) & 0x3FF
        if op in (18, 16, 19):                                  # any branch ends the prologue
            break
        if op == 37 and d == 1 and a == 1:                      # stwu r1,-N(r1)
            size = -simm
            ops = [(k, r, o + size) for k, r, o in ops]         # older stores were relative to the caller's r1
        elif op == 31 and xo == 339 and d == 0 and ((w >> 11) & 0x3FF) == 0x100:   # mflr r0 (spr 8: 0x100 swapped)
            r0_is_lr = True
        elif op == 36 and a == 1:                               # stw rS, off(r1)
            if d == 0 and r0_is_lr and 0 not in written:
                ops.append((K_LR, 0, simm))
            elif d >= 14 or (3 <= d <= 12 and d not in written):
                ops.append((K_STW, d, simm))
        elif op == 47 and a == 1:                               # stmw rS, off(r1)
            ops.append((K_STMW, d, simm))
        elif op == 54 and a == 1:                               # stfd fS, off(r1)
            if d >= 14:
                ops.append((K_STFD, d, simm))
        elif op == 60 and a == 1:                               # psq_st fS, off(r1), 0, 0
            if d >= 14:
                ops.append((K_PSQ, d, s16((w & 0xFFF) | (0xF000 if w & 0x800 else 0))))
        else:
            # register writes (coarse): the destination of the common ALU / load forms
            if op in (14, 15, 12, 13, 8, 7, 32, 33, 34, 35, 40, 41, 42, 43, 46):
                written.add(d)
                if op in (33, 35, 41, 43):
                    written.add(a)
            elif op in (24, 25, 26, 27, 28, 29, 20, 21, 23):
                written.add(a)
            elif op == 31:
                if xo in (444, 28, 60, 124, 316, 412, 476, 284, 24, 536, 792, 824, 954, 922, 26):
                    written.add(a)
                else:
                    written.add(d)
        pc += 4
        if size is not None and i > 30:
            break
    if size is None:
        return None
    return size, ops


def frame_rows(addrs):
    out = []
    for a in addrs:
        f = frame(a)
        if f is None:
            continue
        size, ops = f
        out.append('    { 0x%08Xu, %d, %d, { %s } },' % (
            a, size, len(ops), ', '.join('{ %d, %d, %d }' % (k, r, o & 0xFFFF if o >= 0 else o) for k, r, o in ops) or '{ 0, 0, 0 }'))
    return out


if __name__ == '__main__':
    for x in sys.argv[1:]:
        a = int(x, 16)
        print('%08X' % a, frame(a))
