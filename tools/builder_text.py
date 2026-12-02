"""builder_text.py - builder step 2a: rebuild the PAL-layout text of PsoV3.dol from a USA or Japan PsoV3.dol
(pso_ep3_builder_step2_plan.md, approved 2026-11-23).

The rebuilt DOL has the PAL section layout; every PAL function that exists unchanged (same / consts, equal length) on
the source disc gets the source's instruction words, relative branches re-encoded through the function map and the
PAL 16-bit immediates from the shipped table; region-differing functions are trap stubs (readable ports replace them).
DolRecomp then runs on it unchanged.

    python tools/builder_text.py --make-map usa|jpn [--out FILE]     our side: write the layout map (needs all DOLs)
    python tools/builder_text.py --rebuild SRC.dol MAP OUT.dol         the builder's side: no PAL DOL needed
    python tools/builder_text.py --check                               make both maps in memory, rebuild, compare

The map (JSON) holds numbers only: section layout, function pairs (PAL start, source start, words), stub ranges, the
immediate table (PAL address -> 16-bit value) and the SHA-256 of the rebuilt text, which --rebuild verifies.
"""
import bisect, hashlib, json, struct, sys
from pathlib import Path

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / 'tools'))
from dol import Dol

REGIONS = {
    'usa': ('pso_ep3_extracted_ntsc/PsoV3.dol', 'region_maps/pal_to_ntsc_funcs.json', 'GPSE8P'),
    'jpn': ('pso_ep3_extracted_jpn/PsoV3.dol', 'region_maps/pal_to_jpn_funcs.json', 'GPSJ8P'),
}
PAL_DOL = 'pso_ep3_extracted/PsoV3.dol'
TRAP = 0x0FE00000                      # twi 31, r0, 0: an unconditional trap - a stub that is reached stops loudly
# data inside the text section: the linker tables _rom_copy_info / _bss_init_info at the end of text0 (section
# addresses and sizes - pso_ep3_p1_region_diff.md "No-counterpart group"). Not code, differ per region: the map carries
# their PAL words. (extab / extabindex at 0x8000E5C0-0x8000E680 are data sections: the runtime imports them.)
TABLES = [(0x8000E51C, 0x8000E5C0)]


def fnv1a64(b):
    h = 0xcbf29ce484222325
    for x in b:
        h = ((h ^ x) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def text_layout(d):
    """[(address, file offset, size)] of the DOL's text sections"""
    return [(d.A[k], d.O[k], d.S[k]) for k in range(7) if d.O[k] and d.S[k]]


def pairs_with_extent(pal, src, fmap):
    """[(pal start, src start, class, pal words, src words)] sorted by PAL start; extents run to the next map key"""
    m = sorted((int(k, 16), int(v[0], 16), v[1]) for k, v in fmap.items())
    ps = [p for p, _, _ in m]
    ss = sorted(s for _, s, _ in m)
    pal_hi = max(a + s for a, _, s in text_layout(pal))
    src_hi = max(a + s for a, _, s in text_layout(src))

    def nxt(lst, a, hi):
        i = bisect.bisect_right(lst, a)
        return min(lst[i], hi) if i < len(lst) else hi
    return [(p, s, c, (nxt(ps, p, pal_hi) - p) // 4, (nxt(ss, s, src_hi) - s) // 4) for p, s, c in m]


class Rebuilder:
    def __init__(self, src_bytes, mp):
        self.B = src_bytes
        self.mp = mp
        hdr = struct.unpack_from('>18I18I18I', src_bytes, 0)
        self.sO, self.sA, self.sS = hdr[0:18], hdr[18:36], hdr[36:54]
        # source address -> PAL address: by containing function (copied ones: any offset; stubs: their start only)
        self.by_src = sorted((s, p, n, stub) for p, s, n, stub in
                             [(f[0], f[1], f[2], False) for f in mp['funcs']] + [(t[0], t[1], 1, True) for t in mp['stubs']
                                                                               if t[1] is not None])
        self.src_keys = [x[0] for x in self.by_src]
        self.targets = {s: p for s, p in mp.get('targets', [])}   # call targets the function map cannot place

    def src_word(self, a):
        for k in range(7):
            if self.sO[k] and self.sA[k] <= a < self.sA[k] + self.sS[k]:
                return struct.unpack_from('>I', self.B, self.sO[k] + a - self.sA[k])[0]
        raise ValueError(f'source address {a:08X} not in text')

    def pal_of_src(self, t):
        if t in self.targets:
            return self.targets[t]
        i = bisect.bisect_right(self.src_keys, t) - 1
        if i < 0:
            return None
        s, p, n, stub = self.by_src[i]
        if t - s >= 4 * n:
            return None
        return p + (t - s)

    def word(self, pal_a, src_a):
        w = self.src_word(src_a)
        op = w >> 26
        if op in (16, 18) and not (w & 2):                   # relative b / bl / bc
            mask = 0x3FFFFFC if op == 18 else 0xFFFC
            d = w & mask
            if d & ((mask + 4) >> 1):
                d -= mask + 4
            pt = self.pal_of_src((src_a + d) & 0xFFFFFFFF)
            if pt is not None:
                w = (w & ~mask & 0xFFFFFFFF) | ((pt - pal_a) & mask)
        return w

    def text(self, apply_imm=True):
        """{section address: bytearray} of the rebuilt PAL text"""
        out = {}
        for a, size in self.mp['pal_text']:
            out[a] = bytearray(struct.pack('>I', TRAP) * (size // 4))

        def put(a, w):
            for base, buf in out.items():
                if base <= a < base + len(buf):
                    struct.pack_into('>I', buf, a - base, w)
                    return
        for p, s, n in self.mp['funcs']:
            for k in range(n):
                put(p + 4 * k, self.word(p + 4 * k, s + 4 * k))
        for a, v in self.mp.get('tables', []):
            put(a, v)
        if apply_imm:
            for a, v in self.mp['imm']:
                for base, buf in out.items():
                    if base <= a < base + len(buf):
                        struct.pack_into('>H', buf, a - base + 2, v)
        return out


def text_digest(t):
    h = hashlib.sha256()
    for a in sorted(t):
        h.update(struct.pack('>I', a) + bytes(t[a]))
    return h.hexdigest()


def make_map(region):
    src_path, fmap_path, gid = REGIONS[region]
    pal, src = Dol(str(R / PAL_DOL)), Dol(str(R / src_path))
    fmap = json.loads((R / fmap_path).read_text())
    funcs, stubs = [], []
    for p, s, c, pn, sn in pairs_with_extent(pal, src, fmap):
        if c in ('same', 'consts') and pn == sn:
            funcs.append([p, s, pn])
        else:
            stubs.append([p, s, pn])
    in_table = lambda a: any(lo <= a < hi for lo, hi in TABLES)
    stubs = [x for x in stubs if not in_table(x[0])]
    tables = [[a, pal.u32(a)] for lo, hi in TABLES for a in range(lo, hi, 4)]
    mp = dict(region=region, source_id=gid, source_dol_size=len(src.B), source_dol_fnv1a64=f'{fnv1a64(src.B):016X}',
              pal_header=list(struct.unpack_from('>18I18I18I', pal.B, 0)) + list(struct.unpack_from('>3I', pal.B, 0xD8)),
              pal_text=[[a, s] for a, _, s in text_layout(pal)],
              funcs=funcs, stubs=stubs, tables=tables, targets=[], imm=[], odd=[], text_sha256='')
    stub_words = set()
    for p, s, n in stubs:
        stub_words.update(range(p, p + 4 * n, 4))
    src_of_pal = {}
    for p, s, n in funcs:
        for k in range(n):
            src_of_pal[p + 4 * k] = s + 4 * k

    def rel_target(w, at):
        op = w >> 26
        if op not in (16, 18) or (w & 2):
            return None
        mask = 0x3FFFFFC if op == 18 else 0xFFFC
        d = w & mask
        if d & ((mask + 4) >> 1):
            d -= mask + 4
        return (at + d) & 0xFFFFFFFF

    for _round in range(2):          # round 2 runs with the explicit call targets found in round 1
        rb = Rebuilder(src.B, mp)
        t = rb.text(apply_imm=False)
        imm, odd, targets = [], [], dict(mp['targets'])
        for a, o, size in text_layout(pal):
            buf = t[a]
            for i in range(0, size, 4):
                w_pal = struct.unpack_from('>I', pal.B, o + i)[0]
                w_new = struct.unpack_from('>I', buf, i)[0]
                if w_pal == w_new or (a + i) in stub_words:
                    continue
                if (w_pal ^ w_new) & 0xFFFF0000 == 0:
                    imm.append([a + i, w_pal & 0xFFFF])
                    continue
                w_src = rb.src_word(src_of_pal[a + i])
                ts, tp = rel_target(w_src, src_of_pal[a + i]), rel_target(w_pal, a + i)
                if ts is not None and tp is not None and w_src >> 26 == w_pal >> 26 and ts not in targets:
                    targets[ts] = tp                      # an address pair: source call target -> PAL call target
                odd.append([a + i, w_new, w_pal])
        mp['targets'] = sorted([s, p] for s, p in targets.items())
        if not odd:
            break
    mp['imm'] = imm
    mp['odd'] = odd
    mp['text_sha256'] = text_digest(rb.text())
    return mp, pal, src


def rebuild(src_bytes, mp):
    rb = Rebuilder(src_bytes, mp)
    t = rb.text()
    dig = text_digest(t)
    hdr = mp['pal_header']
    O, A, S = hdr[0:18], hdr[18:36], hdr[36:54]
    bss_a, bss_s, entry = hdr[54:57]
    size = max(O[k] + S[k] for k in range(18) if O[k])
    out = bytearray(size)
    struct.pack_into('>18I18I18I', out, 0, *O, *A, *S)
    struct.pack_into('>3I', out, 0xD8, bss_a, bss_s, entry)
    for k in range(7):
        if O[k] and S[k]:
            out[O[k]:O[k] + S[k]] = t[A[k]]
    # data sections: left zero - the runtime imports the disc's data into PAL addresses (canonical_data.c)
    return bytes(out), dig


def check():
    bad = 0
    for region in REGIONS:
        mp, pal, src = make_map(region)
        dol, dig = rebuild(src.B, mp)
        stub_words = set()
        for p, s, n in mp['stubs']:
            stub_words.update(range(p, p + 4 * n, 4))
        diff = 0
        for a, o, size in text_layout(pal):
            for i in range(0, size, 4):
                if (a + i) in stub_words:
                    continue
                if pal.B[o + i:o + i + 4] != dol[o + i:o + i + 4]:
                    diff += 1
        n_stub = sum(n for _, _, n in mp['stubs'])
        print(f'{region}: {len(mp["funcs"])} functions copied, {len(mp["stubs"])} stubs ({n_stub} words), '
              f'{len(mp["imm"])} immediates, {len(mp["odd"])} odd words, digest ok {dig == mp["text_sha256"]}, '
              f'words differing from PAL outside stubs: {diff}')
        for a, w_new, w_pal in mp['odd'][:20]:
            print(f'   odd {a:08X}: rebuilt {w_new:08X} PAL {w_pal:08X}')
        bad += diff != 0 or dig != mp['text_sha256']
    return 1 if bad else 0


def main():
    a = sys.argv[1:]
    if a and a[0] == '--check':
        return check()
    if len(a) >= 2 and a[0] == '--make-map':
        mp, _, _ = make_map(a[1])
        out = Path(a[a.index('--out') + 1]) if '--out' in a else R / 'temp' / 'builder2' / f'layout_{a[1]}.json'
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(mp, separators=(',', ':')), encoding='utf-8')
        print('wrote', out, out.stat().st_size, 'bytes;', len(mp['imm']), 'immediates,', len(mp['odd']), 'odd words')
        return 0
    if len(a) == 4 and a[0] == '--rebuild':
        src = Path(a[1]).read_bytes()
        mp = json.loads(Path(a[2]).read_text(encoding='utf-8'))
        if len(src) != mp['source_dol_size'] or f'{fnv1a64(src):016X}' != mp['source_dol_fnv1a64']:
            print('the source DOL is not the one this map was made for')
            return 2
        dol, dig = rebuild(src, mp)
        if dig != mp['text_sha256']:
            print('rebuilt text digest mismatch - the map or the tool is wrong')
            return 3
        Path(a[3]).write_bytes(dol)
        print('wrote', a[3], len(dol), 'bytes; text digest ok')
        return 0
    print(__doc__)
    return 1


if __name__ == '__main__':
    sys.exit(main())
