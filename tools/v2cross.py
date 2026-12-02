# v2cross.py - cross-check pso_v2.h (the V2 stream + battle seed) against psocrypt/lfg.
#
# caelum/core/pso_v2.h ports tools/psocrypt.py's V2 generator and
# tools/lfg.py's seed_from_time / rand01_stream. This tool reproduces pso_v2_cli's
# output with the Python references and compares it line for line.
#
#   python tools/v2cross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import psocrypt  # noqa: E402
import lfg  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_v2_cli.exe', 'pso_v2_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def expected_lines():
    lines = []
    v = psocrypt.V2(0x12345678)
    lines.append('next ' + ' '.join(str(v.next()) for _ in range(16)))
    lines.append('seed %d %d' % (lfg.seed_from_time(0x0000000100000000),
                                 lfg.seed_from_time(0x40)))
    v2 = psocrypt.V2(0xDEADBEEF)
    buf = bytes((i * 7 + 3) & 0xFF for i in range(32))
    enc = v2.crypt(buf)
    lines.append('crypt ' + ' '.join(str(b) for b in enc))
    v3 = psocrypt.V2(12345)
    seq = [((v3.next() & 0xFFFFFFFF) >> 16) / 65536.0 for _ in range(8)]
    lines.append('rand01 ' + ' '.join('%.6f' % x for x in seq))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('v2cross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_v2_cli)')
        return 0
    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_lines()
    if got == exp:
        print('v2cross: PASS - V2 stream, crypt, battle seed and rand01 agree with psocrypt/lfg')
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('v2cross: FAIL - V2 stream differs')
    return 1


if __name__ == '__main__':
    sys.exit(main())
