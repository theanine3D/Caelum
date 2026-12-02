"""generated_checksum.py - checksum of DolRecomp's generated C, to confirm a fresh translation matches the project's.

    python tools/generated_checksum.py [<generated dir>]     default: DolRecomp/pso_output/generated

Line endings and the port hook lines of tools/port_entries.py are ignored, so the result is the same before and
after that script and does not change when a port is added. It changes only with the DOL or the recompiler.
"""
import glob, hashlib, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
top = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'DolRecomp', 'pso_output', 'generated')
MARK = b'/* PORT ENTRY (tools/port_entries.py) */'
h = hashlib.sha256()
for path in sorted(glob.glob(os.path.join(top, '**'), recursive=True)):
    if os.path.isfile(path):
        h.update(os.path.relpath(path, top).replace(os.sep, '/').encode())
        for line in open(path, 'rb').read().replace(b'\r\n', b'\n').split(b'\n'):
            if MARK not in line:
                h.update(line + b'\n')
print(h.hexdigest())
