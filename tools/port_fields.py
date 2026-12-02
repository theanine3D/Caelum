"""port_fields.py - the field / constant names the readable ports already use, searchable (cleanup Phase 3 round 2,
pso_ep3_port_readability_plan.md): when a port file still has `obj + 0x30`, find what other files call offset 0x30 of
that same kind of object, and reuse the name.

    python tools/port_fields.py 0x30                  every name defined with the value 0x30 (enum / #define)
    python tools/port_fields.py 0x30 window           ... whose name, comment or enum-block comment mentions "window"
    python tools/port_fields.py --name FOLLOWCAM      every name starting with / containing FOLLOWCAM
    python tools/port_fields.py --class TWindowBase   names from enum blocks / comments that mention a class

Each hit: NAME = value, the file, the name's own comment, and the comment just above its enum block (which usually
says which class / object the block is about). Values are matched exactly (field offsets, stack slots, small
constants); negative values (r13 offsets) are included.
"""
import pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[1]
P = R / 'caelum' / 'port'
ENUM = re.compile(r'((?:/\*(?:[^*]|\*(?!/))*\*/\s*|//[^\n]*\n\s*)*)\benum\s*\w*\s*\{(.*?)\}\s*;', re.S)
ITEM = re.compile(r'\b([A-Z][A-Z0-9_]*)\s*=\s*(-?\s*(?:0x[0-9A-Fa-f]+|\d+))[^,\n]*,?[ \t]*(/\*(?:[^*]|\*(?!/))*\*/|//[^\n]*)?')
DEFINE = re.compile(r'^\s*#define\s+([A-Z][A-Z0-9_]*)\s+\(?\s*(-?\s*(?:0x[0-9A-Fa-f]+|\d+))u?\s*\)?[ \t]*(/\*.*?\*/|//[^\n]*)?\s*$', re.M)


def index():
    out = []
    for f in sorted(P.rglob('*.c')):
        if set(f.parts) & {'draft', '_split_done', 'generated'}:
            continue
        s = f.read_text(encoding='utf-8', errors='replace')
        rel = f.relative_to(P).as_posix()
        for m in ENUM.finditer(s):
            head = re.sub(r'\s+', ' ', re.sub(r'/\*|\*/|//', ' ', m.group(1))).strip()[-160:]
            for it in ITEM.finditer(m.group(2)):
                try:
                    v = int(it.group(2).replace(' ', ''), 0)
                except ValueError:
                    continue
                note = re.sub(r'/\*|\*/|//', '', it.group(3) or '').strip()
                out.append((it.group(1), v, rel, note, head))
        for m in DEFINE.finditer(s):
            try:
                v = int(m.group(2).replace(' ', ''), 0)
            except ValueError:
                continue
            if abs(v) < 0x10000:
                out.append((m.group(1), v, rel, re.sub(r'/\*|\*/|//', '', m.group(3) or '').strip(), ''))
    return out


def show(hits, limit=60):
    for name, v, rel, note, head in hits[:limit]:
        print(f'{name} = {"-" if v < 0 else ""}0x{abs(v):X}   [{rel}]  {note}' + (f'   (block: {head})' if head else ''))
    if len(hits) > limit:
        print(f'... {len(hits) - limit} more (narrow it with a keyword)')


def main():
    a = sys.argv[1:]
    idx = index()
    if not a:
        print(__doc__)
        return
    if a[0] == '--name':
        key = a[1].upper()
        show([h for h in idx if key in h[0]])
    elif a[0] == '--class':
        key = a[1].lower()
        show([h for h in idx if key in (h[3] + ' ' + h[4] + ' ' + h[0]).lower()])
    else:
        v = int(a[0], 0)
        hits = [h for h in idx if h[1] == v]
        if len(a) > 1:
            key = a[1].lower()
            hits = [h for h in hits if key in (h[0] + ' ' + h[3] + ' ' + h[4]).lower()]
        show(hits)


if __name__ == '__main__':
    main()
