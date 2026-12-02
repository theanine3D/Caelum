"""port_peek.py - read the game's initial data from the PAL DOL, to name constants in port sources (cleanup Phase 3).

    python tools/port_peek.py 0x803E71D4 [count]      u32 words, each also as f32, starting at an address
    python tools/port_peek.py r2-0x7D70 [count]        an offset from the constant pool (CONST_POOL_BELOW(0x7D70))
    python tools/port_peek.py r13-0x5E2C [count]       an offset from the small-data area (SMALL_DATA(-0x5E2C))
    python tools/port_peek.py --f64 r2-0x7D60          f64 values
    python tools/port_peek.py --str 0x803EB65C         a zero-terminated string (Shift-JIS shown as latin-1 escapes)

Only data that the DOL initialises has a value here; .bss (zeroed at start) reads as 0 or "not in the DOL".
"""
import pathlib, struct, sys

R = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / 'tools'))
from dol import Dol   # noqa: E402

R13, R2 = 0x80581F20, 0x80587340


def addr(text):
    t = text.lower().replace(' ', '')
    for base, name in ((R2, 'r2'), (R13, 'r13')):
        if t.startswith(name + '-'):
            return base - int(t[len(name) + 1:], 0)
        if t.startswith(name + '+'):
            return base + int(t[len(name) + 1:], 0)
    return int(t, 0)


def main():
    a = sys.argv[1:]
    mode = 'u32'
    if a and a[0] in ('--f64', '--str'):
        mode = a.pop(0)[2:]
    start = addr(a[0])
    count = int(a[1], 0) if len(a) > 1 else (1 if mode != 'str' else 0)
    d = Dol(str(R / 'pso_ep3_extracted' / 'PsoV3.dol'))

    def u32(x):
        try:
            return d.u32(x)
        except Exception:
            return None
    if mode == 'str':
        out, x = bytearray(), start
        while len(out) < 256:
            w = u32(x & ~3)
            if w is None:
                break
            byte = (w >> (8 * (3 - (x & 3)))) & 0xFF
            if byte == 0:
                break
            out.append(byte)
            x += 1
        print(f'{start:08X}: "{out.decode("latin-1")}"')
        return
    for i in range(count):
        x = start + i * (8 if mode == 'f64' else 4)
        if mode == 'f64':
            hi, lo = u32(x), u32(x + 4)
            if hi is None:
                print(f'{x:08X}: not in the DOL (zero-initialised data)')
                continue
            print(f'{x:08X}: f64 {struct.unpack(">d", struct.pack(">II", hi, lo))[0]!r}  ({hi:08X}{lo:08X})')
        else:
            w = u32(x)
            if w is None:
                print(f'{x:08X}: not in the DOL (zero-initialised data)')
                continue
            f = struct.unpack('>f', struct.pack('>I', w))[0]
            print(f'{x:08X}: {w:08X}  u32 {w}  s32 {w - (1 << 32) if w >> 31 else w}  f32 {f!r}')


if __name__ == '__main__':
    main()
