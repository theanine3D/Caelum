/* pso_lfg.h - readable core: the "LFG" save cipher (V2 permutation + stream).
 *
 * Ported from tools/lfg.py, which mirrors PSO3_LFG_Init (0x8002A584),
 * PSO3_LFG_EncryptBuffer/DecryptBuffer (byte permutation via S/INV) and
 * PSO3_LFG_DecryptInPlace/EncryptInPlace (word-wise V2 stream). The save block is
 * three passes: permutation (token B), V2 stream (token A), V2 stream (tail).
 *
 * Buffers are processed in BIG-ENDIAN words / 256-byte blocks. The functions are
 * exact inverses, so an encrypt/decrypt round-trip with the same tokens is the
 * correctness check.
 */
#ifndef PSO_LFG_H
#define PSO_LFG_H

#include <stdint.h>
#include <string.h>

#include "pso_v2.h"

/* Fisher-Yates shuffle of S[0..255] from the running V2 stream, then INV[S[i]]=i */
static inline void pso_lfg_init(PsoV2* v2, uint8_t S[256], uint8_t INV[256]) {
    int i;
    for (i = 0; i < 256; i++) S[i] = (uint8_t)i;
    for (i = 255; i >= 0; i--) {
        uint32_t w = pso_v2_next(v2);
        uint32_t j = (uint32_t)((((uint32_t)(i + 1) & 0xFFFFu) * (w >> 16)) >> 16);
        uint8_t t = S[i]; S[i] = S[(int)j]; S[(int)j] = t;
    }
    for (i = 0; i < 256; i++) INV[S[i]] = (uint8_t)i;
}

/* forward permutation: out[S[i]] = in[i], per 256-byte block */
static inline void pso_lfg_permute_encrypt(uint8_t* buf, uint32_t len, const uint8_t S[256]) {
    uint32_t base;
    for (base = 0; base + 256u <= len; base += 256u) {
        uint8_t tmp[256];
        int i;
        for (i = 0; i < 256; i++) tmp[S[i]] = buf[base + i];
        memcpy(buf + base, tmp, 256);
    }
}

/* inverse permutation: out[INV[i]] = in[i], per 256-byte block */
static inline void pso_lfg_permute_decrypt(uint8_t* buf, uint32_t len, const uint8_t INV[256]) {
    uint32_t base;
    for (base = 0; base + 256u <= len; base += 256u) {
        uint8_t tmp[256];
        int i;
        for (i = 0; i < 256; i++) tmp[INV[i]] = buf[base + i];
        memcpy(buf + base, tmp, 256);
    }
}

/* PSO3_LFG_DecryptInPlace 0x8002A3EC: word = stream - word (big-endian). It is
 * its own inverse and the game uses it in both directions. (Corrected
 * against a real game-written PSO3_CHARACTER; the earlier
 * `-=`/`+=` pair only round-tripped with itself.) */
static inline void pso_lfg_stream_crypt(uint8_t* buf, uint32_t len, PsoV2* v2) {
    uint32_t o;
    for (o = 0; o + 4u <= len; o += 4u) {
        uint32_t w = ((uint32_t)buf[o] << 24) | ((uint32_t)buf[o + 1] << 16) |
                     ((uint32_t)buf[o + 2] << 8) | buf[o + 3];
        w = pso_v2_next(v2) - w;
        buf[o] = (uint8_t)(w >> 24); buf[o + 1] = (uint8_t)(w >> 16);
        buf[o + 2] = (uint8_t)(w >> 8); buf[o + 3] = (uint8_t)w;
    }
}
#define pso_lfg_stream_decrypt pso_lfg_stream_crypt
#define pso_lfg_stream_encrypt pso_lfg_stream_crypt

/* PSO3_DecryptBlock order: permute (token B), stream (token A), then the V2
 * cipher over len-4 keyed by the tail u32 READ from the block's last word after
 * pass 2 (`tail` is ignored; kept for API symmetry). The first u32 of the
 * decrypted block is a CRC-32 over the whole block with +0 zeroed. */
static inline void pso_save_decrypt(uint8_t* buf, uint32_t len,
                                    uint32_t token_a, uint32_t token_b, uint32_t tail) {
    uint8_t S[256], INV[256];
    PsoV2 vb, va, vt;
    uint32_t n = len - 4u, key;
    (void)tail;
    pso_v2_init(&vb, token_b); pso_lfg_init(&vb, S, INV);
    pso_lfg_permute_decrypt(buf, len, INV);
    pso_v2_init(&va, token_a); pso_lfg_stream_crypt(buf, len, &va);
    key = ((uint32_t)buf[n] << 24) | ((uint32_t)buf[n + 1] << 16) |
          ((uint32_t)buf[n + 2] << 8) | buf[n + 3];
    pso_v2_init(&vt, key);     pso_v2_crypt_inplace(&vt, buf, n);
}

/* PSO3_EncryptBlock passes (the caller sets the +0 CRC first): store `tail` in
 * the last u32, V2(tail) over len-4, stream (token A), permute (token B) */
static inline void pso_save_encrypt(uint8_t* buf, uint32_t len,
                                    uint32_t token_a, uint32_t token_b, uint32_t tail) {
    uint8_t S[256], INV[256];
    PsoV2 vb, va, vt;
    uint32_t n = len - 4u;
    pso_v2_init(&vt, tail);    pso_v2_crypt_inplace(&vt, buf, n);
    buf[n] = (uint8_t)(tail >> 24); buf[n + 1] = (uint8_t)(tail >> 16);
    buf[n + 2] = (uint8_t)(tail >> 8); buf[n + 3] = (uint8_t)tail;
    pso_v2_init(&va, token_a); pso_lfg_stream_crypt(buf, len, &va);
    pso_v2_init(&vb, token_b); pso_lfg_init(&vb, S, INV);
    pso_lfg_permute_encrypt(buf, len, S);
}

#endif /* PSO_LFG_H */
