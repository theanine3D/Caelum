"""Disassemble whole functions (by start address) with callee names and r13/r2 annotations.
    python tools/fd.py 80386f90 8038d528 ...   [-s]  (-s: short, drop prologue/epilogue)"""
import sys, os, re
sys.path.insert(0, os.path.dirname(__file__))
from dol import Dol
import ppcdis
ROOT = os.path.join(os.path.dirname(__file__), '..')
d = Dol(os.path.join(ROOT, 'pso_ep3_extracted', 'PsoV3.dol'))
nm = {}
for l in open(os.path.join(ROOT, 'ghidra_scripts', 'ApplyPsoNames.txt')):
    m = re.match(r'([0-9A-F]{8}) (\w+)$', l.strip())
    if m: nm[int(m.group(1), 16)] = m.group(2)
short = '-s' in sys.argv
SKIP = re.compile(r'stwu +r1|mflr|mtlr|addi +r1, r1|(lwz|stw) +r0, 0x[0-9a-f]+\(r1\)|stmw|lmw|(lwz|stw) +r(2[6-9]|3[01]), 0x[0-9a-f]+\(r1\)|(lfd|stfd) +f(2[6-9]|3[01])')
for s in [x for x in sys.argv[1:] if not x.startswith('-')]:
    f = int(s, 16); e = d.func_end(f)
    print('##### %08x %s (%d)' % (f, nm.get(f, ''), (e - f) // 4))
    for i in ppcdis.dis(f, e):
        t = '%-9s %s' % (i.mnemonic, i.op_str)
        if short and SKIP.search(t): continue
        m = re.match(r'bl? +0x([0-9a-f]+)', t)
        if m and int(m.group(1), 16) in nm: t += '   <' + nm[int(m.group(1), 16)] + '>'
        if i.mnemonic == '.long' and (int(i.op_str, 16) >> 26) == 63 and (int(i.op_str,16)>>1)&0x3ff == 0: t = 'fcmpu'
        print('  %08x  %s' % (i.address, t))
