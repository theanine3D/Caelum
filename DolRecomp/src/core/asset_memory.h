/* PC asset arena, separate from the original 24 MiB and its SDK heaps.
 * All allocator state is big-endian guest data, so save/restore needs no host
 * pointer registry. Blocks are 32-byte aligned, split and coalesce on free.
 * The 512 MiB ceiling matches the GX texture address field (24 bits * 32).
 * Never advertise this arena to OSInit: the original heaps/stack stay intact. */
#ifndef CAELUM_ASSET_MEMORY_H
#define CAELUM_ASSET_MEMORY_H
#include "cpu.h"
#define CAELUM_RAM_SIZE 0x20000000u
#define CAELUM_ASSET_BASE 0x82000000u
#define CAELUM_ASSET_MAGIC 0x43414D31u
#define CAELUM_ASSET_LIVE 0x414C4C43u
#define CAELUM_ASSET_FREE 0x46524545u
#define CAELUM_ASSET_SYSTEM 0xFFFFFFFFu

static inline int asset_memory_available(const CPUState* c) {
    return c->ram_size > CAELUM_ASSET_BASE - GC_RAM_BASE + 96 && c->ram_size <= CAELUM_RAM_SIZE;
}
static inline u32 asset_memory_top(const CPUState* c) {
    const u32 off = CAELUM_ASSET_BASE - GC_RAM_BASE;
    if (!asset_memory_available(c) || read_be32(c->ram + off) != CAELUM_ASSET_MAGIC) return 0;
    const u32 top = read_be32(c->ram + off + 4);
    return top >= CAELUM_ASSET_BASE + 32 && top <= GC_RAM_BASE + c->ram_size && !(top & 31) ? top : 0;
}
/* Bytes the renderer must synchronize. Unallocated address space stays zero and
 * is never copied every frame, including on Linux without write-watch support. */
static inline u32 asset_memory_copy_size(const void* ram, u32 size) {
    const u32 off = CAELUM_ASSET_BASE - GC_RAM_BASE;
    if (size <= off + 32) return size;
    const u8* p = (const u8*)ram + off;
    if (read_be32(p) != CAELUM_ASSET_MAGIC) return GC_MAIN_RAM_SIZE;
    const u32 top = read_be32(p + 4);
    return top >= CAELUM_ASSET_BASE + 32 && top <= GC_RAM_BASE + size && !(top & 31) ? top - GC_RAM_BASE : size;
}
static inline void asset_memory_header(CPUState* c, u32 at, u32 bytes, u32 previous, u32 state, u32 owner) {
    mem_write32(c, at, bytes); mem_write32(c, at + 4, previous);
    mem_write32(c, at + 8, state); mem_write32(c, at + 12, owner);
}
static inline u32 asset_memory_alloc(CPUState* c, u32 bytes, u32 owner) {
    if (!asset_memory_available(c) || !bytes || bytes > c->ram_size - (CAELUM_ASSET_BASE - GC_RAM_BASE) - 64) return 0;
    const u32 need = (bytes + 63u) & ~31u; /* header + rounded payload */
    u32 top = asset_memory_top(c);
    if (!top) {
        /* Only a fresh/legacy state may initialize; never erase corrupt metadata. */
        if (mem_read32(c, CAELUM_ASSET_BASE)) return 0;
        top = CAELUM_ASSET_BASE + 32;
        mem_write32(c, CAELUM_ASSET_BASE, CAELUM_ASSET_MAGIC);
        mem_write32(c, CAELUM_ASSET_BASE + 4, top);
    }
    u32 previous = 0;
    for (u32 at = CAELUM_ASSET_BASE + 32; at < top;) {
        const u32 n = mem_read32(c, at), state = mem_read32(c, at + 8);
        if (n < 64 || (n & 31) || n > top - at || mem_read32(c, at + 4) != previous ||
            (state != CAELUM_ASSET_FREE && state != CAELUM_ASSET_LIVE)) return 0;
        if (state == CAELUM_ASSET_FREE &&
            (n >= need || (at + n == top && need <= GC_RAM_BASE + c->ram_size - at))) {
            u32 space = n;
            if (space < need) {
                space = need; top = at + need;
                mem_write32(c, CAELUM_ASSET_BASE + 4, top);
            }
            if (space - need >= 64) {
                asset_memory_header(c, at + need, space - need, need, CAELUM_ASSET_FREE, 0);
                if (at + space < top) mem_write32(c, at + space + 4, space - need);
                asset_memory_header(c, at, need, previous, CAELUM_ASSET_LIVE, owner);
            } else asset_memory_header(c, at, space, previous, CAELUM_ASSET_LIVE, owner);
            return at + 32;
        }
        previous = n; at += n;
    }
    if (need > GC_RAM_BASE + c->ram_size - top) return 0;
    asset_memory_header(c, top, need, previous, CAELUM_ASSET_LIVE, owner);
    mem_write32(c, CAELUM_ASSET_BASE + 4, top + need);
    return top + 32;
}
static inline int asset_memory_contains(const CPUState* c, u32 ptr) {
    return asset_memory_available(c) && ptr >= CAELUM_ASSET_BASE && ptr < GC_RAM_BASE + c->ram_size;
}
/* Payload capacity only at a live block boundary, including after restoration. */
static inline u32 asset_memory_capacity(CPUState* c, u32 ptr) {
    const u32 top = asset_memory_top(c);
    if (!top || ptr < CAELUM_ASSET_BASE + 64 || ptr >= top || (ptr & 31)) return 0;
    for (u32 at = CAELUM_ASSET_BASE + 32; at < top;) {
        const u32 n = mem_read32(c, at);
        if (n < 64 || (n & 31) || n > top - at) return 0;
        if (at + 32 == ptr) return mem_read32(c, at + 8) == CAELUM_ASSET_LIVE ? n - 32 : 0;
        at += n;
    }
    return 0;
}
static inline int asset_memory_free(CPUState* c, u32 ptr, u32 owner) {
    const u32 top = asset_memory_top(c);
    if (!top || ptr < CAELUM_ASSET_BASE + 64 || ptr >= top || (ptr & 31)) return 0;
    u32 at = ptr - 32, n = mem_read32(c, at), previous = mem_read32(c, at + 4);
    /* A stale header inside a coalesced block must never become an allocation
     * again merely because its bytes still resemble a live header. */
    for (u32 walk = CAELUM_ASSET_BASE + 32; walk != at;) {
        if (walk > at) return 0;
        const u32 span = mem_read32(c, walk);
        if (span < 64 || (span & 31) || span > at - walk) return 0;
        walk += span;
    }
    if (n < 64 || (n & 31) || n > top - at || mem_read32(c, at + 8) != CAELUM_ASSET_LIVE ||
        mem_read32(c, at + 12) != owner || (previous & 31) || previous > at - CAELUM_ASSET_BASE - 32) return 0;
    if (previous && (mem_read32(c, at - previous) != previous ||
        (mem_read32(c, at - previous + 8) != CAELUM_ASSET_LIVE && mem_read32(c, at - previous + 8) != CAELUM_ASSET_FREE))) return 0;
    if (at + n < top) {
        const u32 next = at + n, nn = mem_read32(c, next);
        if (nn < 64 || (nn & 31) || nn > top - next || mem_read32(c, next + 4) != n) return 0;
        if (mem_read32(c, next + 8) == CAELUM_ASSET_FREE) n += nn;
    }
    if (previous && mem_read32(c, at - previous + 8) == CAELUM_ASSET_FREE) {
        at -= previous; n += previous; previous = mem_read32(c, at + 4);
    }
    asset_memory_header(c, at, n, previous, CAELUM_ASSET_FREE, 0);
    if (at + n < top) mem_write32(c, at + n + 4, n);
    /* Keep high-water monotonic. Previously referenced pages must remain part of
     * render synchronization even after a free or after alternating frame buffers. */
    return 1;
}
#endif
