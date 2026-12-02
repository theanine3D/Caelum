# prscross.py - cross-check the readable-core PRS decoder against tools/prs.py.
#
# Decompresses a real shipped PRS file (PsoCardDataTbl_Base.prs) with both the
# Python reference (tools/prs.py) and the C decoder (pso_prs_cli) and compares the
# outputs byte-for-byte.
#
#   python tools/prscross.py
#
# SKIPs (exit 0) when the C build or the extracted disc data is absent.
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(__file__))
import prs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PRS_FILE = os.path.join(ROOT, 'pso_ep3_extracted', 'PsoCardDataTbl_Base.prs')


def find_cli():
    for cand in ('pso_prs_cli.exe', 'pso_prs_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def main():
    cli = find_cli()
    if not cli:
        print('prscross: SKIP - build caelum (cmake --build caelum/build --target pso_prs_cli)')
        return 0
    if not os.path.exists(PRS_FILE):
        print('prscross: SKIP - needs pso_ep3_extracted/PsoCardDataTbl_Base.prs')
        return 0

    with open(PRS_FILE, 'rb') as f:
        data = f.read()
    expected, _consumed = prs.decompress(data)

    fd, tmp = tempfile.mkstemp(suffix='.bin')
    os.close(fd)
    try:
        p = subprocess.run([cli, PRS_FILE, tmp], capture_output=True, text=True)
        if p.returncode != 0:
            print('prscross: FAIL - prs_cli error: %s' % (p.stderr.strip() or p.stdout.strip()))
            return 1
        with open(tmp, 'rb') as f:
            got = f.read()
    finally:
        try:
            os.remove(tmp)
        except OSError:
            pass

    if got != expected:
        print('prscross: FAIL - %d bytes vs %d expected' % (len(got), len(expected)))
        return 1
    print('prscross: PASS - PsoCardDataTbl_Base.prs -> %d bytes match tools/prs.py' % len(expected))
    return 0


if __name__ == '__main__':
    sys.exit(main())
