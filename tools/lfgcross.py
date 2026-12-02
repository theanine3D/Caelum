# lfgcross.py - cross-check pso_lfg.h (the LFG save cipher) against tools/lfg.py.
#
# Encrypts the same fixed 0x194B0-byte buffer, checksums the ciphertext, decrypts
# it back and checksums the S/INV permutation, comparing pso_lfg_cli's output with
# tools/lfg.py's save_crypt_encrypt / save_crypt_decrypt / lfg_init.
#
#   python tools/lfgcross.py
#
# SKIPs (exit 0) when the C build is absent (e.g. a backup recipient).
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import lfg  # noqa: E402
from psocrypt import V2  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_cli():
    for cand in ('pso_lfg_cli.exe', 'pso_lfg_cli'):
        p = os.path.join(ROOT, 'caelum', 'build', cand)
        if os.path.exists(p):
            return p
    return None


def fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def expected_lines():
    N = 0x194B0
    # the block's last u32 holds the tail key (PSO3_EncryptBlock stores it)
    orig = bytes((i * 7 + 3) & 0xFF for i in range(N - 4)) + bytes.fromhex('0F1E2D3C')
    enc = lfg.save_crypt_encrypt(orig, 0x12345678, 0x9ABCDEF0, 0x0F1E2D3C)
    lines = ['enc %d %d %d %d %d' % (fnv(enc), enc[0], enc[1], enc[2], enc[3])]
    dec = lfg.save_crypt_decrypt(enc, 0x12345678, 0x9ABCDEF0, 0x0F1E2D3C)
    lines.append('dec %d roundtrip %d' % (fnv(dec), 1 if dec == orig else 0))
    S, INV = lfg.lfg_init(V2(0x9ABCDEF0))
    lines.append('sbox %d %d' % (fnv(bytes(S)), fnv(bytes(INV))))
    return lines


def main():
    cli = find_cli()
    if not cli:
        print('lfgcross: SKIP - build caelum '
              '(cmake --build caelum/build --target pso_lfg_cli)')
        return 0
    proc = subprocess.run([cli], capture_output=True, text=True,
                          encoding='utf-8', errors='replace')
    got = [l.strip() for l in proc.stdout.strip().splitlines() if l.strip()]
    exp = expected_lines()
    if got == exp:
        print('lfgcross: PASS - LFG save cipher (encrypt/decrypt/S-box) agrees with tools/lfg.py')
        return 0
    for i in range(max(len(got), len(exp))):
        g = got[i] if i < len(got) else '<missing>'
        e = exp[i] if i < len(exp) else '<missing>'
        if g != e:
            print('  mismatch line %d:\n    C  =%s\n    py =%s' % (i, g, e))
    print('lfgcross: FAIL - LFG cipher differs')
    return 1


if __name__ == '__main__':
    sys.exit(main())
