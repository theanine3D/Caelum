"""PSO Episode III "LFG" cipher - reversed from the DOL and implemented in Python.

Source functions (PsoV3.dol):
  PSO3_LFG_Init           0x8002A584
  PSO3_LFG_DecryptBuffer  0x8002A454   (byte permutation, inverse S-box)
  PSO3_LFG_EncryptBuffer  0x8002A4EC   (byte permutation, forward S-box)
  PSO3_LFG_DecryptInPlace 0x8002A3EC   (word -= V2 stream)
  PSO3_V2Crypt_Next       0x8002A73C   (the V2 32-bit generator)
  PSO3_V2Crypt_Next_Thunk 0x8002A61C   (bounded: (n * high16(word)) >> 16)

The "LFG" is two layers driven by the V2 generator:
  1. `Init` Fisher-Yates-shuffles S[0..255] using the bounded V2 stream, and
     builds the inverse INV (INV[S[i]] = i).
  2. `EncryptBuffer`/`DecryptBuffer` permute each 256-byte block by S / INV.
  3. `DecryptInPlace`/`EncryptInPlace` subtract/add the continued V2 stream,
     one DWORD at a time.

`save_crypt_decrypt`/`save_crypt_encrypt` compose the three passes in the order
`PSO3_DecryptBlock`/`PSO3_EncryptBlock` use (tokens B, A, tail).

This is checked against REAL data: a PSO3_CHARACTER file the
game itself wrote (recompiled boot + host memory card), in
cbm_samples/save/PSO3_CHARACTER.dat. The real file exposed a bug in the earlier
version (pass 2 is `word = stream - word`, not `word -= stream`). See
pso_ep3_save_format.md section 6.
"""
import struct
from psocrypt import V2

def _next(ctx):
    return ctx.next() & 0xFFFFFFFF

def lfg_init(v2):
    """Build S (forward) and INV (inverse) from the running V2 stream."""
    S = list(range(256))
    for i in range(0xFF, -1, -1):
        w = _next(v2)
        j = (((i + 1) & 0xFFFF) * (w >> 16) & 0xFFFFFFFF) >> 16
        S[i], S[j] = S[j], S[i]
    INV = [0] * 256
    for i in range(256):
        INV[S[i]] = i
    return S, INV

def permute_encrypt(buf, S):
    out = bytearray(buf)
    for base in range(0, len(buf) - (len(buf) % 256), 256):
        for i in range(256):
            out[base + S[i]] = buf[base + i]
    return bytes(out)

def permute_decrypt(buf, INV):
    out = bytearray(buf)
    for base in range(0, len(buf) - (len(buf) % 256), 256):
        for i in range(256):
            out[base + INV[i]] = buf[base + i]
    return bytes(out)

def stream_crypt(buf, v2):
    """`PSO3_LFG_DecryptInPlace` 0x8002A3EC: word = stream - word (big-endian).
    It is its own inverse, and the game uses it for BOTH directions.
    (Corrected against a real game-written PSO3_CHARACTER: the old
    `word -= stream` / `word += stream` pair only round-tripped with itself.)"""
    b = bytearray(buf)
    for o in range(0, len(b) - (len(b) % 4), 4):
        w = _next(v2)
        struct.pack_into('>I', b, o, (w - struct.unpack_from('>I', b, o)[0]) & 0xFFFFFFFF)
    return bytes(b)

stream_decrypt = stream_crypt
stream_encrypt = stream_crypt

def save_crypt_decrypt(data, token_a, token_b, tail=None):
    """`PSO3_DecryptBlock`: permute (token B), stream (token A), then the V2
    cipher over len-4 keyed by the tail word, which is READ from the block's
    last u32 after pass 2 (the `tail` argument is ignored; kept for callers).
    The block's first u32 is a CRC-32 (zlib) over the whole block with +0 zeroed."""
    vb = V2(token_b); S, INV = lfg_init(vb)
    out = permute_decrypt(data, INV)                     # pass 1 (token B)
    out = stream_crypt(out, V2(token_a))                 # pass 2 (token A)
    n = len(out) - 4
    key = struct.unpack_from('>I', out, n)[0]
    return V2(key).crypt(out[:n]) + out[n:]              # pass 3 (tail key)

def save_crypt_encrypt(data, token_a, token_b, tail):
    """`PSO3_EncryptBlock` passes (the caller computes the +0 CRC first): store
    `tail` in the last u32, V2(tail) over len-4, stream (token A), permute (B)."""
    n = len(data) - 4
    out = V2(tail).crypt(data[:n]) + struct.pack('>I', tail & 0xFFFFFFFF)
    out = stream_crypt(out, V2(token_a))                 # reverse pass 2
    vb = V2(token_b); S, INV = lfg_init(vb)
    return permute_encrypt(out, S)                       # reverse pass 1

def decrypt_character_file(raw, token):
    """Decrypt a PSO3_CHARACTER card file (0x2048 banner/icon header + 0x194B0
    block; both tokens are the same system value). Returns (block, crc_ok)."""
    import zlib
    blk = save_crypt_decrypt(raw[0x2048:0x2048 + 0x194B0], token, token)
    z = bytearray(blk); z[0:4] = b'\0\0\0\0'
    return blk, (zlib.crc32(bytes(z)) & 0xFFFFFFFF) == struct.unpack_from('>I', blk, 0)[0]

def seed_from_time(timebase):
    """The battle seed helper `FUN_8038D970` (0x8038D970):

        u = OSGetTime();
        return ((u >> 32) << 26) | ((u & 0xFFFFFFFF) >> 6);

    `PSO3_TCardServer_StartBattle` (0x80240614) passes this to
    `PSO3_V2Crypt_Init(battle_ctx + 0xCE0, seed)`, so this single value seeds the
    whole battle randomness sequence. `timebase` is the 64-bit OSGetTime value."""
    u = timebase & 0xFFFFFFFFFFFFFFFF
    return (((u >> 32) << 26) | ((u & 0xFFFFFFFF) >> 6)) & 0xFFFFFFFF


def rand01_stream(seed):
    """A [0,1) generator over the V2 stream, for gameplay randomness:
    `PSO3_RandFloat01_LFG` (0x80010150) = `(PSO3_V2Crypt_Next 0x8002A73C >> 16)
    / 65536`. The dice (`PSO3_Player_RollTurnDice`) draw through this. The real
    match seed is the `OSGetTime` mix written to `battle_ctx + 0xCE0` at battle
    start (`seed_from_time` above); a caller supplies one."""
    v2 = V2(seed)
    def rand01():
        return ((v2.next() & 0xFFFFFFFF) >> 16) / 65536.0
    return rand01


if __name__ == '__main__':
    import os
    data = bytes((i * 7 + 3) & 0xFF for i in range(0x194B0 - 4)) + struct.pack('>I', 0x0F1E2D3C)
    ta, tb, tt = 0x12345678, 0x9ABCDEF0, 0x0F1E2D3C
    enc = save_crypt_encrypt(data, ta, tb, tt)
    dec = save_crypt_decrypt(enc, ta, tb, tt)
    print('LFG save-crypt round-trip over 0x194B0 bytes: %s' % ('PASS' if dec == data else 'FAIL'))
    # real-data vector: the last 16 bytes of a game-written PSO3_CHARACTER block
    # (recomp boot, fresh card, system token 0xFFFEAE81, tail key 0x61E68846) must
    # decrypt so that the tail word is recovered - see pso_ep3_save_format.md 6
    sample = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                          'cbm_samples', 'save', 'PSO3_CHARACTER.dat')
    if os.path.exists(sample):
        blk, ok = decrypt_character_file(open(sample, 'rb').read(), 0xFFFEAE81)
        print('real PSO3_CHARACTER decrypt: %s (tail=%08X, crc %s)'
              % ('PASS' if ok and blk[-4:] == bytes.fromhex('61E68846') else 'FAIL',
                 struct.unpack_from('>I', blk, len(blk) - 4)[0], 'ok' if ok else 'bad'))
    # a created character (session 25: scene-5 pad script, name "111", system
    # token 0xFFFEB085 read from DAT_804A7D28/2C at exit); the name is at block +0x374
    created = os.path.join(os.path.dirname(sample), 'PSO3_CHARACTER_created.dat')
    if os.path.exists(created):
        blk, ok = decrypt_character_file(open(created, 'rb').read(), 0xFFFEB085)
        print('created PSO3_CHARACTER decrypt: %s (crc %s, name %r)'
              % ('PASS' if ok and blk[0x374:0x378] == b'111\0' else 'FAIL',
                 'ok' if ok else 'bad', blk[0x374:0x377]))
    # S-box sanity
    S, INV = lfg_init(V2(tb))
    print('S is a permutation: %s   INV inverse: %s' %
          (sorted(S) == list(range(256)), all(INV[S[i]] == i for i in range(256))))
    # gameplay rand01 stream: deterministic per seed and in [0,1)
    s1, s2 = rand01_stream(12345), rand01_stream(12345)
    seq1 = [s1() for _ in range(8)]
    seq2 = [s2() for _ in range(8)]
    print('LFG rand01 stream deterministic + in [0,1): %s'
          % ('PASS' if seq1 == seq2 and all(0.0 <= x < 1.0 for x in seq1) else 'FAIL'))
    # battle seed helper: FUN_8038D970 = ((u>>32)<<26) | ((u & 0xFFFFFFFF)>>6)
    print('battle seed from timebase: %s'
          % ('PASS' if (seed_from_time(0x0000000100000000) == (1 << 26) and
                        seed_from_time(0x40) == 1) else 'FAIL'))
