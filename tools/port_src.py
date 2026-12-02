"""port_src.py - read readable-port sources the way the address-scanning tools expect them (2026-12-01).

The readability cleanup (pso_ep3_port_readability_plan.md) replaced raw guest addresses in caelum/port with names:
`guest_call(ctx, PSO3_Heap_Alloc, ...)`, `ctx->lr = PSO3_Foo + 0x34;`, `VTABLE_TWindowBase`. Tools that collect the
addresses the ports use by scanning for 0x80xxxxxx literals (gen_fast_dispatch.py, strip_ported.py, ...) must see
those addresses still: read the sources through expand(), which writes every such name (outside comments and
strings) back as the literal it stands for - exactly the text the tools saw before the cleanup.

    from port_src import read_expanded
    text = read_expanded(path)
"""
import functools, pathlib, re

R = pathlib.Path(__file__).resolve().parents[1]
GEN = R / 'caelum' / 'port' / 'generated'
_TOKEN = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|'
                    r'\b([A-Za-z_]\w*)\b(?:(\s*\+\s*)0x([0-9A-Fa-f]+)u?\b)?', re.S)


@functools.lru_cache(maxsize=None)
def names():
    """name -> guest address, from the generated name headers (guest_names.h, guest_data_names.h)"""
    out = {}
    for h in ('guest_names.h', 'guest_data_names.h'):
        p = GEN / h
        if p.is_file():
            for n, a in re.findall(r'#define (\w+) 0x([0-9A-Fa-f]{8})u', p.read_text(encoding='utf-8')):
                out[n] = int(a, 16)
    return out


def expand(text):
    table = names()
    if not table:
        return text

    def sub(m):
        n = m.group(1)
        if n is None or n not in table:
            return m.group(0)       # a comment, a string, or an ordinary identifier
        a = table[n] + (int(m.group(3), 16) if m.group(3) else 0)
        return '0x%08Xu' % a
    return _TOKEN.sub(sub, text)


def read_expanded(path, encoding='utf-8', errors='replace'):
    """the file's text with guest-address names written back as literals (headers of the name tables unchanged)"""
    p = pathlib.Path(path)
    text = p.read_text(encoding=encoding, errors=errors)
    if p.parent == GEN and p.name in ('guest_names.h', 'guest_data_names.h'):
        return ''   # the tables themselves are not "addresses the ports use"
    return expand(text)
