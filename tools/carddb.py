"""Load and validate the PSO Episode III card definition table.

    python tools/carddb.py [--bin|--prs] [--dump N] [--csv out.csv]

Reads pso_ep3_extracted/PsoCardDataTbl_Base.bin (the decompressed table) or
decompresses PsoCardDataTbl_Base.prs, parses the 0x128-byte records per
pso_ep3_card_record_map.txt, validates them, and prints a summary.

This is a Phase-2 port artifact: it proves the record map against the real data
and gives the port/modding a working loader.
"""
import sys, os
sys.path.insert(0, os.path.dirname(__file__))
try:
    from prs import decompress
except Exception:
    decompress = None

ROOT = os.path.join(os.path.dirname(__file__), '..')
BIN = os.path.join(ROOT, 'pso_ep3_extracted', 'PsoCardDataTbl_Base.bin')
PRS = os.path.join(ROOT, 'pso_ep3_extracted', 'PsoCardDataTbl_Base.prs')

STRIDE = 0x128
N = 700

def u8(b, o): return b[o]
def u16(b, o): return (b[o] << 8) | b[o+1]
def u32(b, o): return (b[o] << 24) | (b[o+1] << 16) | (b[o+2] << 8) | b[o+3]
def cstr(b, o, n):
    end = b.find(0, o)
    if end < 0 or end > o + n:
        end = o + n
    return b[o:end]

def sjis(raw):
    try:
        return raw.decode('shift_jis', 'replace').strip()
    except Exception:
        return raw.decode('latin-1', 'replace').strip()

def load(use_prs=False):
    if use_prs:
        src = open(PRS, 'rb').read()
        return decompress(src, 0)[0]
    return open(BIN, 'rb').read()

def parse(data):
    cards = []
    for i in range(N):
        o = i * STRIDE
        if o + STRIDE > len(data):
            break
        hp = u16(data, o+0x48); ap = u16(data, o+0x4C)
        tp = u16(data, o+0x50); mv = u16(data, o+0x54)
        slots = []
        for n in range(3):
            so = o + 0xC7 + n * 0x20
            if data[so] == 0 or data[so+1] == 0:
                continue
            slots.append({
                'eff': data[so+1],
                'mag': cstr(data, so+2, 0x0F).decode('latin-1', 'replace'),
                'trig': data[so+0x11],
                'dur': chr(data[so+0x12]) if 32 <= data[so+0x12] < 127 else '',
                'cond': cstr(data, so+0x16, 4).decode('latin-1', 'replace'),
                'tgt': cstr(data, so+0x1A, 4).decode('latin-1', 'replace'),
            })
        cards.append({
            'id': u32(data, o),
            'jp': sjis(cstr(data, o+0x04, 0x40)),
            'type': u8(data, o+0x44), 'cost': u8(data, o+0x45),
            'hp': hp, 'ap': ap, 'tp': tp, 'mv': mv,
            'rarity': u8(data, o+0x93), 'species': u16(data, o+0x96),
            'class': u8(data, o+0x92), 'scl_en': sjis(cstr(data, o+0x0BF, 0x0A)),
            'slots': slots,
        })
    return cards

def main():
    try:
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    except Exception:
        pass
    data = load('--prs' in sys.argv)
    cards = parse(data)
    print('file bytes: %d   parsed: %d records   stride 0x%X   tail bytes: %d' %
          (len(data), len(cards), STRIDE, len(data) - len(cards) * STRIDE))
    ids = [c['id'] for c in cards]
    print('id range: %d..%d   distinct: %d' % (min(ids), max(ids), len(set(ids))))
    # validation
    bad_id = [c['id'] for c in cards if not (1 <= c['id'] <= 800)]
    bad_type = [c['id'] for c in cards if c['type'] > 5]
    bad_cost = [c['id'] for c in cards if c['cost'] > 7]
    print('validation: bad_id=%d bad_type=%d bad_cost=%d' % (len(bad_id), len(bad_type), len(bad_cost)))
    from collections import Counter
    print('type histogram:', dict(sorted(Counter(c['type'] for c in cards).items())))
    print('cost histogram:', dict(sorted(Counter(c['cost'] for c in cards).items())))
    print('rarity histogram:', dict(sorted(Counter(c['rarity'] for c in cards).items())))
    nslots = sum(len(c['slots']) for c in cards)
    print('ability slots present: %d (%.2f per card)' % (nslots, nslots / max(1, len(cards))))
    # unpack stats: packed = mode*1000 + value
    def unpack(v): return (v // 1000, v % 1000)
    print('\nstat decode sample (mode,value):')
    for c in cards[:4]:
        print('  id=%-4d hp=%s ap=%s tp=%s mv=%s' %
              (c['id'], unpack(c['hp']), unpack(c['ap']), unpack(c['tp']), unpack(c['mv'])))
    ndump = 8
    out = None
    for a in sys.argv:
        if a.startswith('--dump='):
            ndump = int(a.split('=', 1)[1])
        if a.startswith('--out='):
            out = a.split('=', 1)[1]
    if out:
        with open(out, 'w', encoding='utf-8') as f:
            f.write('# PSO Episode III card catalogue (parsed from PsoCardDataTbl_Base)\n')
            f.write('# id\ttype\tcost\trarity\thp\tap\ttp\tmv\tjp\tshort_en\n')
            for c in cards:
                f.write('%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n' %
                        (c['id'], c['type'], c['cost'], c['rarity'], c['hp'], c['ap'], c['tp'], c['mv'],
                         c['jp'], c['scl_en']))
                for s in c['slots']:
                    f.write('\t\t\tslot\teff=0x%02x\tmag=%s\ttrig=0x%02x\tdur=%s\tcond=%s\ttgt=%s\n' %
                            (s['eff'], s['mag'], s['trig'], s['dur'], s['cond'], s['tgt']))
        print('wrote %s (%d cards)' % (out, len(cards)))
    print('\nfirst %d cards:' % ndump)
    for c in cards[:ndump]:
        print('  id=%-4d type=%-2d cost=%d rar=%-2d hp=%-5d ap=%-5d tp=%-5d mv=%-5d  %-16s %s' %
              (c['id'], c['type'], c['cost'], c['rarity'], c['hp'], c['ap'], c['tp'], c['mv'],
               c['jp'], c['scl_en']))
        for s in c['slots']:
            print('        slot eff=0x%02x mag=%-8r trig=0x%02x dur=%-2r cond=%-4r tgt=%r' %
                  (s['eff'], s['mag'], s['trig'], s['dur'], s['cond'], s['tgt']))

if __name__ == '__main__':
    main()
