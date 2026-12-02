"""porttable.py - the port table's source text: port.c plus the generated rows (leaves_table.inc)."""
import os
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def source():
    d = os.path.join(ROOT, 'caelum', 'port')
    return ''.join(open(os.path.join(d, n), encoding='utf-8').read() for n in ('port.c', 'generated/leaves_table.inc', 'generated/ports_table.inc')
                   if os.path.exists(os.path.join(d, n)))
